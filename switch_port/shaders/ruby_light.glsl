MED vec3 RubyFill(MED float t) {
    bool arcade = uEnv == 1 || uEnv == 4;
    MED vec3 left = arcade ? vec3(0.10, 0.72, 1.0) : vec3(0.52, 0.76, 1.0);
    MED vec3 right = arcade ? vec3(1.0, 0.12, 0.44) : vec3(1.0, 0.62, 0.34);
    return mix(left, right, t);
}

// Desktop Ruby cabinet. All distances are in board pixels, so the lights
// remain attached to the rails while tilting or shaking the table.
MED vec3 RubyLight(vec2 board, MED vec3 n, MED vec3 view, MED vec3 paint, MED vec3 colour, MED float shadow, MED float polish) {
    // Warm central pool and cool bounce in the key light's shadow.
    MED vec2 d = (board - vec2(120.0, 295.0)) * vec2(1.0 / 158.0, 1.0 / 256.0);
    MED float pool = exp2(-dot(d, d));
    colour *= mix(vec3(0.48, 0.49, 0.67), vec3(1.03, 1.00, 0.985), pool);
    colour *= mix(vec3(0.82, 0.88, 1.04), vec3(1.0), shadow);
    // normalize(vec3(±1, -0.3, 0.22)) has constant length 1.06695829.
#ifdef FLOOR_FLAT
    MED float facing = 0.2061936;
#else
    MED float facing = max(dot(n, vec3(sign(board.x - 120.0) * 0.9372438, -0.2811731, 0.2061936)), 0.0);
#endif
    MED float fillT = smoothstep(36.0, 204.0, board.x);
    MED float edge0 = smoothstep(60.0, 153.0, abs(board.x - 128.0));
    colour += RubyFill(fillT) * (0.06 * edge0 + 0.18 * facing) * (0.32 + paint);

    // Keep the ball legible in the shade of the upper ramps.
    if (TABLE_MODE == 3)
        colour = max(colour, paint * vec3(0.69, 0.68, 0.74) * (0.8 + 0.2 * n.z));

    if (uRubyLight.w > 0.0) {
        // Broad softboxes across the enamel and a tighter strip along bevels.
#ifdef FLOOR_FLAT
        MED vec3 r = vec3(-view.xy, view.z);
        MED float rim1 = 1.0 - clamp(view.z, 0.0, 1.0);
#else
        MED vec3 r = reflect(-view, n);
        MED float rim1 = 1.0 - clamp(dot(view, n), 0.0, 1.0);
#endif
        MED float rim = rim1 * rim1 * rim1;
        MED float stripe = abs(r.x) - 0.24;
        MED float strip = abs(stripe) < 0.22 ? exp2(-180.0 * stripe * stripe) : 0.0;
        MED float coat = TABLE_MODE == 3 ? 0.42 : (TABLE_MODE == 1 ? 0.024 : 0.085);
#ifndef FLOOR_FLAT
        if (uEye.w > .5 && (TABLE_MODE == 5 || TABLE_MODE == 0)) {
            if (n.z > 0.0 && shadow > 0.0) {
                // Two crisp edges on the reflection of the overhead softbox.
                MED float bar = dot(r, vec3(.58, 1.0, .0)) + .66;
                MED float band = abs(fract(bar * 2.2) - .5);
                if (band < 0.173) {
                    MED float highlight = .12 * (1.0 - smoothstep(.09, .11, band))
                                    + .17 * (1.0 - smoothstep(.012, .023, abs(band - .15)));
                    colour += vec3(1.0, .94, .79) * highlight * (shadow * n.z
                            * (TABLE_MODE == 5 ? 1.0 : .46));
                }
            }
        } else if (TABLE_MODE == 5 && shadow > 0.0) {
            // Reflections of the overhead bars across the lacquered ramp.
            MED float bar = dot(r, vec3(0.34, 1.0, 0.0)) + 0.72;
            MED float band = abs(fract(bar * 3.2) - 0.5);
            colour += vec3(1.0, 0.94, 0.72) * shadow * (0.17 * exp2(-95.0 * band * band)
                     + 0.075 * exp2(-15.0 * band * band));
        }
#endif
        colour += polish * coat * (strip * shadow * (0.42 + 0.58 * paint) + rim * RubyFill(fillT));
    }

    // Light guides recessed in the two rolled rails of machine.rails.
    // Bounce fades towards the playfield, leaving the central artwork clear.
    float dist = abs(board.x - 128.0) - 135.5;
    if (abs(dist) < 72.0 && board.y > 65.0 && board.y < 466.0) {
        MED float run = smoothstep(65.0, 95.0, board.y) * (1.0 - smoothstep(440.0, 466.0, board.y));
        MED vec3 fill = RubyFill(fillT);
        MED vec3 bounce = fill * (0.24 * exp2(-abs(dist) * (1.0 / 9.0)));
#ifndef FLOOR_FLAT
        if (vWorld.z > 24.0) {
            MED float led = exp2(-0.56 * dist * dist) * smoothstep(24.0, 28.0, vWorld.z);
            bounce += mix(fill, vec3(1.0), 0.34) * (led * 1.65);
        }
#endif
        colour += run * bounce;
    }

#ifndef FLOOR_FLAT
    // Rolled metal on the front catches small reflections of the light guides.
    if (uRubyLight.w > 0.0 && board.y > 457.0 && board.y < 478.0 && vWorld.z > 14.0) {
        float rail = abs(board.x - 128.0);
        MED float glint = exp2(-abs(rail - 96.0) * 0.12);
        colour = colour * (0.66 + 0.3 * glint) + RubyFill(fillT) * (0.6 * glint + 0.2 * smoothstep(60.0, 153.0, rail));
    }
#endif

    // Ground the rolling ball even when the directional shadow falls away
    // from it on a ramp. Skip the shell and the hidden ball.
    // uContact.w holds 1.0 / radius (0 when hidden) to avoid a per-pixel divide.
    if (TABLE_MODE != 3 && uAo != 0 && uContact.w > 0.0) {
        vec3 offset = (vWorld - uContact.xyz) * uContact.w;
        offset.z += 1.0;
        float d2 = dot(offset, offset);
        if (d2 < 8.0)
            colour *= 1.0 - 0.62 * exp2(-1.85 * d2);
    }

    // Coloured light bouncing off the struck rubber and surrounding paint.
    MED float flash = board.x < 120.0 ? uRubyLight.y : uRubyLight.z;
    if (flash > 0.0) {
        vec3 delta = vec3(abs(board.x - 120.0) - 44.0, board.y - 359.0, vWorld.z - 8.0);
        MED float intensity = flash * exp2(-dot(delta, delta) * (1.0 / 320.0));
        colour += vec3(1.0, 0.49, 0.08) * intensity * (0.33 + 0.44 * paint);
    }

    // Compress only the highlights before bloom so the illuminated lettering
    // keeps its hue and texture instead of clipping to white.
    return Highlights(colour);
}
