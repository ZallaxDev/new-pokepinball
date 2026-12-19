// Desktop Ruby cabinet. All distances are in board pixels, so the lights
// remain attached to the rails while tilting or shaking the table.
vec3 RubyLight(vec2 board, vec3 n, vec3 view, vec3 paint, vec3 colour, float shadow, float polish) {
    bool arcade = uEnv == 1 || uEnv == 4;
    vec3 left = arcade ? vec3(0.10, 0.72, 1.0) : vec3(0.52, 0.76, 1.0);
    vec3 right = arcade ? vec3(1.0, 0.12, 0.44) : vec3(1.0, 0.62, 0.34);
    float side = abs(board.x - 120.0);
    float rail = abs(board.x - 128.0);
    float edge = smoothstep(60.0, 153.0, rail);
    vec3 fill = mix(left, right, smoothstep(36.0, 204.0, board.x));

    // Warm central pool and cool bounce in the key light's shadow.
    vec2 d = (board - vec2(120.0, 295.0)) / vec2(158.0, 256.0);
    float pool = exp2(-dot(d, d));
    colour *= mix(vec3(0.48, 0.49, 0.67), vec3(1.03, 1.00, 0.985), pool);
    colour *= mix(vec3(0.82, 0.88, 1.04), vec3(1.0), shadow);
    float facing = max(dot(n, normalize(vec3(sign(board.x - 120.0), -0.3, 0.22))), 0.0);
    colour += fill * (0.06 * edge + 0.18 * facing) * (0.32 + paint);

    // Keep the ball legible in the shade of the upper ramps.
    if (TABLE_MODE == 3)
        colour = max(colour, paint * vec3(0.69, 0.68, 0.74) * (0.8 + 0.2 * n.z));

    if (uRubyLight.w > 0.0) {
        // Broad softboxes across the enamel and a tighter strip along bevels.
        vec3 r = reflect(-view, n);
        float rim = pow(1.0 - clamp(dot(view, n), 0.0, 1.0), 3.0);
        float stripe = abs(r.x) - 0.24;
        float strip = exp2(-180.0 * stripe * stripe);
        float coat = TABLE_MODE == 3 ? 0.42 : (TABLE_MODE == 1 ? 0.024 : 0.085);
        if (uEye.w > .5 && (TABLE_MODE == 5 || TABLE_MODE == 0)) {
            // Two crisp edges on the reflection of the overhead softbox.
            float bar = dot(r, vec3(.58, 1.0, .0)) + .66;
            float band = abs(fract(bar * 2.2) - .5);
            float highlight = .12 * (1.0 - smoothstep(.09, .11, band))
                            + .17 * (1.0 - smoothstep(.012, .023, abs(band - .15)));
            colour += vec3(1.0, .94, .79) * highlight * shadow * max(n.z, .0)
                    * (TABLE_MODE == 5 ? 1.0 : .46);
        } else if (TABLE_MODE == 5) {
            // Reflections of the overhead bars across the lacquered ramp.
            float bar = dot(r, vec3(0.34, 1.0, 0.0)) + 0.72;
            float band = abs(fract(bar * 3.2) - 0.5);
            colour += vec3(1.0, 0.94, 0.72) * shadow * (0.17 * exp2(-95.0 * band * band)
                     + 0.075 * exp2(-15.0 * band * band));
        }
        colour += polish * coat * (strip * shadow * (0.42 + 0.58 * paint) + rim * fill);
    }

    // Light guides recessed in the two rolled rails of machine.rails.
    // Bounce fades towards the playfield, leaving the central artwork clear.
    float dist = rail - 135.5;
    float run = smoothstep(65.0, 95.0, board.y) * (1.0 - smoothstep(440.0, 466.0, board.y));
    float led = exp2(-0.56 * dist * dist) * smoothstep(24.0, 28.0, vWorld.z);
    colour += run * (mix(fill, vec3(1.0), 0.34) * led * 1.65 + fill * 0.24 * exp2(-abs(dist) / 9.0));

    // Rolled metal on the front catches small reflections of the light guides.
    if (uRubyLight.w > 0.0 && board.y > 457.0 && board.y < 478.0 && vWorld.z > 14.0) {
        float glint = exp2(-abs(rail - 96.0) * 0.12);
        colour = colour * (0.66 + 0.3 * glint) + fill * (0.6 * glint + 0.2 * edge);
    }

    // Ground the rolling ball even when the directional shadow falls away
    // from it on a ramp. Skip the shell and the hidden ball.
    if (TABLE_MODE != 3 && uAo != 0 && uContact.w > 0.0) {
        vec3 offset = (vWorld - uContact.xyz) / uContact.w;
        offset.z += 1.0;
        colour *= 1.0 - 0.62 * exp2(-1.85 * dot(offset, offset));
    }

    // Coloured light bouncing off the struck rubber and surrounding paint.
    float flash = board.x < 120.0 ? uRubyLight.y : uRubyLight.z;
    vec3 delta = vec3(side - 44.0, board.y - 359.0, vWorld.z - 8.0);
    float intensity = flash * exp2(-dot(delta, delta) / 320.0);
    colour += vec3(1.0, 0.49, 0.08) * intensity * (0.33 + 0.44 * paint);

    // Compress only the highlights before bloom so the illuminated lettering
    // keeps its hue and texture instead of clipping to white.
    return Highlights(colour);
}
