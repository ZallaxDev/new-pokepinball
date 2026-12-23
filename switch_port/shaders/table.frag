// The table's surfaces, lit per pixel by one light from the upper left.
// uMode picks the combiner: 0 texture x colour; 1 the playfield (with live
// art: the game's layer shaded by the table texture where its alpha is set,
// the table texture's colour elsewhere); 2 the ramps' live layer cut by
// their mask; 3 the ball (reflecting the playfield and the room). uCut: the
// relief's tops cut along an outline of the shape texture (1 walls,
// 2 cabinet).
//
// The settings' effects: shadows (a shadow map from the light; soft or
// fast), ambient
// occlusion (from a blurred height map of the table seen from above), the
// lamps' light on the floor (a blurred map of the lit lamps) and their own
// glow (over 1.0, for the bloom). uArt 0 and 2 sample the pixel art sharp
// with smoothed pixel edges (2 on redrawn art), 1 plain bilinear.
#include "table_block.glsl"
// A program for one combiner (table_plain.frag) fixes these, and the
// compiler drops the others' code; the general one reads them from the block.
#ifndef TABLE_MODE
#define TABLE_MODE uMode
#define TABLE_CUT uCut
#define TABLE_REFLECT uReflect
#define TABLE_HAS_ENV 1
#endif
#ifdef TABLE_HAS_ENV
#include "env.glsl"
#endif
#include "table_inputs.glsl"
MED vec4 ArtGrad(MED sampler2D t, vec2 uv, vec2 duv_dx, vec2 duv_dy) {
#ifdef TABLE_SMOOTH
    return textureGrad(t, uv, duv_dx, duv_dy);
#else
    if (uArt == 1) return textureGrad(t, uv, duv_dx, duv_dy);
    vec2 size = vec2(textureSize(t, 0));
    vec2 p = uv * size, seam = floor(p + 0.5);
    vec2 fw = (abs(duv_dx) + abs(duv_dy)) * size;
    p = seam + clamp((p - seam) / max(fw, vec2(1e-5)), -0.5, 0.5);
    // The gradients only pick the mip level: textures without mipmaps take
    // a plain sample, cheaper on the Switch's GPU (the sharp art's floor
    // texture; the HQ art has mipmaps).
#ifndef GL_ES // (GLSL ES has no textureQueryLevels; the gradients alone do there)
    if (textureQueryLevels(t) == 1) return texture(t, p / size);
#else
    // Sharp mode (uArt == 0) only binds 1-level textures (no mipmaps).
    if (uArt == 0) return texture(t, p / size);
#endif
    return textureGrad(t, p / size, duv_dx, duv_dy);
#endif
}
MED vec4 Art(MED sampler2D t, vec2 uv) {
#ifdef TABLE_SMOOTH
    return texture(t, uv);
#else
    if (uArt == 1) return texture(t, uv);
    return ArtGrad(t, uv, dFdx(uv), dFdy(uv));
#endif
}
MED float Shadow() {
    vec3 p = vLight;
    if (p.x <= 0.0 || p.x >= 1.0 || p.y <= 0.0 || p.y >= 1.0 || p.z >= 1.0 - 0.0012) return 1.0;
#ifdef TABLE_VOGEL
    // Fixed 16-tap Vogel disk in light space with 9-tap full-perimeter +
    // center early-out (dead-eliminates uShadows==2 and 4-tap tent branches).
    float t = uShadowTexel.x;
    MED float s9 =
          texture(uShadowMap, vec3(p.xy + vec2(+0.601041, +0.000000) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(+3.050289, -0.670557) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(+2.327788, +0.850125) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(+1.167437, -2.494682) * t, p.z));
    s9 += texture(uShadowMap, vec3(p.xy + vec2(-0.430011, -3.318743) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(-2.600138, -1.506874) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(-2.421693, +0.999615) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(-1.861576, +2.647823) * t, p.z))
        + texture(uShadowMap, vec3(p.xy + vec2(+0.862659, +2.750397) * t, p.z));
    if (s9 > 0.0 && s9 < 9.0) {
        MED float sum = s9
            + texture(uShadowMap, vec3(p.xy + vec2(-0.767627, +0.703207) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+0.117500, -1.338823) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+0.967540, +1.261993) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-1.775562, -0.314079) * t, p.z));
        sum += texture(uShadowMap, vec3(p.xy + vec2(+1.681975, -1.069923) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-0.562599, +2.092790) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-1.072900, -2.065837) * t, p.z));
        return sum * 0.0625;
    }
    return s9 > 0.0 ? 1.0 : 0.0;
#elif defined(TABLE_FAST_SHADOW)
    return texture(uShadowMap, p);
#else
    // Fast shadows (setting 2): one tap, the hardware's 2x2 comparison.
    if (uShadows == 2) return texture(uShadowMap, p);
#ifdef NX_DESKTOP
    if (uRubyLight.x > 0.0) {
        // Fixed 16-tap Vogel disk in light space with 9-tap full-perimeter +
        // center early-out: skips 7 inner shadow fetches on flat warps while
        // keeping the full 16-tap penumbra on every shadow edge.
        // Split into 4+5 / 4+3 accumulations to keep in-flight TEX GPRs <= 32.
        float t = uShadowTexel.x;
        MED float s9 =
              texture(uShadowMap, vec3(p.xy + vec2(+0.601041, +0.000000) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+3.050289, -0.670557) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+2.327788, +0.850125) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+1.167437, -2.494682) * t, p.z));
        s9 += texture(uShadowMap, vec3(p.xy + vec2(-0.430011, -3.318743) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-2.600138, -1.506874) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-2.421693, +0.999615) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-1.861576, +2.647823) * t, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(+0.862659, +2.750397) * t, p.z));
        if (s9 > 0.0 && s9 < 9.0) {
            MED float sum = s9
                + texture(uShadowMap, vec3(p.xy + vec2(-0.767627, +0.703207) * t, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(+0.117500, -1.338823) * t, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(+0.967540, +1.261993) * t, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(-1.775562, -0.314079) * t, p.z));
            sum += texture(uShadowMap, vec3(p.xy + vec2(+1.681975, -1.069923) * t, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(-0.562599, +2.092790) * t, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(-1.072900, -2.065837) * t, p.z));
            return sum * 0.0625;
        }
        return s9 > 0.0 ? 1.0 : 0.0;
    }
#endif
    // Four taps half a texel out, each one the hardware's 2x2 comparison:
    // a 3x3 tent.
    vec2 o = uShadowTexel * 0.5;
    MED float s = texture(uShadowMap, vec3(p.xy + o, p.z)) + texture(uShadowMap, vec3(p.xy - o, p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(o.x, -o.y), p.z))
                + texture(uShadowMap, vec3(p.xy + vec2(-o.x, o.y), p.z));
    return s * 0.25;
#endif
}
#ifdef TABLE_HAS_ENV
// The playfield as the ball sees it, at board position b.
MED vec3 Playfield(vec2 b) {
    vec2 uv = b / uBoard;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return vec3(0.16, 0.05, 0.08);
    MED vec4 t = texture(uFloorArt, uv);
    MED vec3 l = texture(uFloorLive, uv).rgb;
    return (uLive != 0 ? mix(t.rgb, l * t.rgb, t.a) : t.rgb) * 0.9;
}
#endif
// What is over 0.92 compressed before the bloom takes it: a lit lamp keeps
// its hue and its lettering instead of clipping to white (the scene's
// target holds no more than 2.0).
MED vec3 Highlights(MED vec3 colour) {
    MED float peak = max(colour.r, max(colour.g, colour.b));
    if (peak <= 0.92) return colour;
    MED float over = peak - 0.92;
    return colour * (1.0 - (over * over) / (peak * (0.69 + over)));
}
#ifdef NX_DESKTOP
#include "ruby_light.glsl"
#include "toon.glsl"
#include "ruby_finish.glsl"
#include "sapphire_finish.glsl"
#include "ruby_pond.glsl"
#endif
// Mode 3 carries the upgrade in uEmission. Coordinates on the upper
// shell turn with the latch, even as the ball spins on a steep ramp.
vec3 BallPaint(vec2 p, float level) {
    float x = abs(p.x);
    if (level < 1.5) {
        float rib = max(abs(x - .59 + .13 * p.y) - .16, .33 - p.y);
        return mix(vec3(.035, .33, .99), vec3(1., .07, .065), 1. - smoothstep(-.04, .04, rib));
    }
    if (level < 2.5) {
        float stripe = min(abs(x - .55) - .15, .66 - p.y);
        return mix(vec3(.075, .093, .16), vec3(1., .82, .045), 1. - smoothstep(-.04, .04, stripe));
    }
    float panel = length((p - vec2(sign(p.x)*.76, .52)) * vec2(1., .76));
    vec3 purple = mix(vec3(1., .18, .58), vec3(.51, .12, .87), smoothstep(.22, .30, panel));
    float mark = min(abs(x - .26), abs(p.y - .49 - .85*x));
    float letter = max(max(x - .32, abs(p.y - .56) - .17), mark - .063);
    return mix(purple, vec3(1.), 1. - smoothstep(-.03, .03, letter));
}

void main() {
    vec2 board = vWorld.xy - uShake;
    MED vec3 base = uMaterial.rgb * vColour.rgb, emission = vec3(0.0);
    // The machine's backglass (led.py's panel: rows 900 to 1020 of a sheet,
    // high on the backbox; a main board's on sheet one, a bonus board's on
    // sheet two) is a dot-matrix LED panel, drawn as the score display's.
#ifdef TABLE_SOLID
    const bool backglass = false;
#else
    bool backglass = (TABLE_MODE == 0 || TABLE_MODE == 5) && vWorld.z > 80.0 && vUv.x < 200.0 / 512.0
                  && vUv.y > 900.0 / 1024.0 && vUv.y < 1020.0 / 1024.0;
#endif
    if (backglass) {
        // Evaluate the backlit LED matrix here so vUv dies before lighting and
        // backglass fragments skip Shadow(), AO, Glow, ToonShade and RubyLight.
        vec2 g = (vUv * vec2(512.0, 1024.0) - vec2(0.625, 900.0)) * (1.0 / 1.875), d = floor(g);
        MED vec3 t = d.x < 0.0 || d.x > 105.0 ? vec3(0.0)
                   : textureLod(uTex0, (d + vec2(0.5, 900.5)) * vec2(1.0 / 512.0, 1.0 / 1024.0), 0.0).rgb;
        MED float r = length(fract(g) - 0.5), fine = smoothstep(0.35, 0.8, length(fwidth(g)));
        MED float core = mix(smoothstep(0.46, 0.34, r), 0.45, fine);
        MED float halo = mix(smoothstep(0.72, 0.4, r), 0.6, fine);
        MED vec3 ink = vec3(0.02, 0.025, 0.05);
        MED vec3 led = max(ink + vec3(0.03, 0.02, 0.0) * core, t * (1.12 * core + 0.12 * halo));
        fragColour = vec4(led * SCENE_SCALE, uMaterial.a);
    } else {
    if (TABLE_MODE == 3 && uEmission > .5 && base.r > .8 && base.g < .2)
        base = BallPaint(vUv, uEmission) * uMaterial.rgb;
    MED vec4 c;
    if (TABLE_MODE == 7) {
        // Sky Pillar: lateral margins and two independently scrolling maps.
        float x = clamp((board.x + 8.0) / 256.0, 0.002, 0.998);
        MED vec4 sky = Art(uTex0, vec2(x, fract((board.y + uEmission) / 512.0)));
        MED vec4 clouds = Art(uTex1, vec2(x, fract(board.y / 512.0 + uMaterial.a)));
        c = vec4(mix(sky.rgb, clouds.rgb, clouds.a), 1.0);
    } else if (TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11) {
#ifdef TABLE_SMOOTH
        // Sample uTex1 unconditionally in uniform control flow so Maxwell uses
        // full-rate TEX instead of half-rate TXD and drops dFdx/dFdy GPRs.
        MED vec4 table = texture(uTex1, vUv);
#else
        vec2 duv_dx = dFdx(vUv), duv_dy = dFdy(vUv);
        MED vec4 table;
#endif
        MED vec3 live;
        vec2 lampUv = vUv;
        // Both tables' lights redrawn as vectors (remastered backgrounds): over
        // their bands the playfield shows the pixel the band names (the
        // original light's edge goes), then the art goes over it.
        bool replaced = false;
        if (TABLE_MODE == 10 || TABLE_MODE == 11) {
            vec2 q = (board - uLightsBox.xy) * uLightsBox.zw;
            if (uLightsBox.z > 0.0 && q == clamp(q, vec2(0.0), vec2(1.0))) {
                vec4 ref = texture(uLightsRef, q);
                if (ref.a > 0.5) {
                    vec3 xyz = floor(ref.rgb * 255.0 + 0.5);
                    vec2 uv = vec2(xyz.x + 0.5, xyz.y + 256.0 * xyz.z + 0.5) * uLightsUv.xy + uLightsUv.zw;
                    table = textureLod(uTex1, uv, 0.0);
                    live = textureLod(uTex0, uv, 0.0).rgb;
                    lampUv = uv;
                    replaced = true;
                }
            }
        }
        if (!replaced) {
#ifdef TABLE_SMOOTH
            // uTex0 on the floor (sFloorLayer / sLayerTex[0]) has 1 mip level.
            live = textureLod(uTex0, vUv, 0.0).rgb;
#else
            table = ArtGrad(uTex1, vUv, duv_dx, duv_dy);
            live = (uArt == 1 ? textureLod(uTex0, vUv, 0.0) : ArtGrad(uTex0, vUv, duv_dx, duv_dy)).rgb;
#endif
        }
        MED vec3 rgb = uLive != 0 ? mix(table.rgb, live * table.rgb, table.a) : table.rgb;
        MED vec3 marks = vec3(0.);
        if (TABLE_MODE == 10 || TABLE_MODE == 11) {
            // Gate the detail against the current palette so inserts stay live.
            MED vec4 detail = texture(uShape, vUv);
            marks = detail.rgb - detail.a * (128.0 / 255.0);
            MED vec3 field = TABLE_MODE == 10 ? vec3(140, 222, 148) : vec3(255, 173, 115);
            MED float sand = distance(rgb, vec3(255, 222, 173) / 255.0);
            MED float mask = 1.0 - smoothstep(0.02, 0.115, min(distance(rgb, field / 255.0), sand));
            rgb = clamp(rgb + mask * marks, 0.0, 1.0);
        }
        if (uEmission > 0.0 && uLive != 0 && table.a > 0.0) {
            // How lit the lamp is comes from the lamps' base (its alpha,
            // texel for texel there): a difference taken here, between the
            // sharp art and the smoothed base, lit every contrasted edge.
            emission = texture(uLampBase, lampUv).a * live * table.rgb * (table.a * uEmission);
        }
#ifdef NX_DESKTOP
        if (TABLE_MODE != 11 && uEye.w == 2.0 && uLit != 0) rgb = RubyField(board, rgb, PackMarks(marks), emission);
        if (TABLE_MODE == 11 && uLightsBox.z > 0.0 && uLit != 0)
            rgb = SapphireField(board, rgb, marks, emission);
#endif
        // Fetch vector light overlays here (after RubyField/SapphireField) so
        // lights + lightsLit do not sit in 5 live GPRs across the field math.
        if ((TABLE_MODE == 10 || TABLE_MODE == 11) && uLightsBox.z > 0.0) {
            vec2 q = (board - uLightsBox.xy) * uLightsBox.zw;
            vec2 qx = dFdx(q), qy = dFdy(q);
            // uLightsBox.z > 0 is uniform across the draw: full-rate TEX beats
            // half-rate TXD on Maxwell for every floor fragment.
            MED vec4 lights = texture(uLightsArt, q);
            if (lights.a > 0.0 && q == clamp(q, vec2(0.0), vec2(1.0))) {
                MED float lightsLit = textureGrad(uLightsLit, q, qx, qy).r;
                // Premultiplied; lit: the share of it that shines, as a lamp.
                rgb = rgb * (1.0 - lights.a) + lights.rgb;
                emission = emission * (1.0 - lights.a) + lightsLit * lights.rgb / max(lights.a, 1e-3) * uEmission;
            }
        }
#ifdef NX_DESKTOP
        if (TABLE_MODE == 10) rgb = RubyPond(board, rgb);
#endif
        c = vec4(rgb * base, uMaterial.a);
    } else if (TABLE_MODE == 2) {
        c = vec4(Art(uTex0, vUv).rgb * base, texture(uTex1, vUv).r);
    } else {
        if (TABLE_MODE == 8 && board.y > 288.0) discard;
#ifdef TABLE_SOLID
        c = vec4(base, uMaterial.a);
#else
        MED vec4 t = Art(uTex0, vUv);
        c = vec4(t.rgb * base, t.a * uMaterial.a);
#endif
#ifdef NX_DESKTOP
#if !defined(TABLE_CABINET) || TABLE_CABINET == 1
        if (uEye.w == 2.0 && uLit != 0 && TABLE_MODE == 0) c.rgb = RubyCabinet(board, c.rgb);
#endif
#if !defined(TABLE_SOLID) && (!defined(TABLE_CABINET) || TABLE_CABINET == 2)
        // The plain white texture belongs to unprinted hardware, including
        // launch wires which cross the height of the painted cabinet.
        if (uEye.w == 3.0 && uLit != 0 && TABLE_MODE == 0 && textureSize(uTex0,0).x > 2)
            c.rgb = SapphireCabinet(board, c.rgb);
#endif
#endif
#ifndef TABLE_SOLID
        if (TABLE_MODE == 6) {
            // Groudon: the red fissures cycle more strongly than the basalt.
            MED float hot = smoothstep(0.32, 0.65, t.r - max(t.g, t.b));
            MED float pulse = clamp(uEmission, 0.0, 1.0);
            c.rgb *= mix(0.78 + 0.22 * pulse, pulse, hot);
            emission = hot * c.rgb * (0.42 * pulse);
        }
#endif
    }
    // Precompute the guide-switch UV pulse and ball-disc UV tag here so vUv
    // does not stay live in 2 GPRs across Shadow(), AO, ToonShade and RubyLight.
#if !defined(TABLE_CABINET) || TABLE_CABINET == 1
    MED float switchPulse = 0.0;
    if (TABLE_MODE == 0 && uLit != 0 && uDisplay.w > 0. && abs(vUv.x - uDisplay.z) < .1)
        switchPulse = smoothstep(.0, .8, uDisplay.w) * (1. - vUv.y);
#endif
#ifdef TABLE_HAS_ENV
    float discU = vUv.x;
#endif
    if (TABLE_CUT != 0) {
        MED vec2 s = texture(uShape, vUv).rg;
        c.a = TABLE_CUT == 1 ? s.r : s.g;
    }
#ifndef TABLE_OPAQUE
    if (c.a <= uAlphaRef) discard;
#endif
    // Compute lighting after surface/field temporaries are dead (and cutouts
    // discarded) to minimize Maxwell GPR pressure and skip shadow fetches on
    // discarded fragments.
#ifdef FLOOR_FLAT
    MED vec3 n = vec3(0.0, 0.0, 1.0);
    MED float diffuse = max(uLightDir.z, 0.0);
#else
    MED vec3 n = normalize(vNormal);
#if defined(NX_DESKTOP) && (!defined(TABLE_CABINET) || TABLE_CABINET == 1)
    if (uEye.w == 2.0 && uLit != 0 && TABLE_MODE == 0) n = RubyShopNormal(board, vWorld.z, n);
#endif
    MED float diffuse = max(dot(uLightDir.xyz, n), 0.0);
#endif
#ifdef TABLE_LIT
    MED float shadow = Shadow();
#else
#ifdef NX_DESKTOP
    bool shadowed = diffuse > 0.0 || uSpecular > 0.0 || uRubyLight.x > 0.0;
#else
    bool shadowed = diffuse > 0.0 || uSpecular > 0.0;
#endif
    MED float shadow = uShadows != 0 && uLit != 0 && shadowed ? Shadow() : 1.0;
#endif
    MED float ao = 1.0;
    if (uAo != 0
#ifndef TABLE_LIT
        && uLit != 0
#endif
       ) {
        float h = texture(uAoMap, (board - uAoBox.xy) * uAoBox.zw).r;
        ao = 1.0 - 0.32 * smoothstep(0.0, 1.0, (h - vWorld.z) * (1.0 / 36.0));
    }
    MED vec3 shade = min(uAmbient.rgb * ao + uLightColour.rgb * (diffuse * shadow), vec3(1.0));
    MED vec3 view = normalize(uEye.xyz - vWorld);
#ifdef NX_DESKTOP
#ifdef TABLE_LIT
    const bool toon = true;
#else
    bool toon = uEye.w > .5 && uLit != 0;
#endif
    bool floorArt = TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11;
    if (toon) {
        MED vec3 key = normalize(uLightDir.xyz + .48 * view);
        MED vec3 bands = ToonShade(n, key, shadow);
        // Keep the live lettering and the lamp masks clear on the flat artwork.
        MED float luma = dot(c.rgb, vec3(.30, .59, .11));
        c.rgb = max(vec3(0), mix(vec3(luma), c.rgb, floorArt ? 1.03 : 1.08));
        shade = mix(shade, bands * mix(.57, 1.0, ao), floorArt ? .60 : .90);
        // Indigo bounce in cast shadows, warm paint under the key.
        shade *= mix(vec3(.81, .89, 1.12), vec3(1.05, 1.01, .98), shadow);
        if (floorArt) shade *= vec3(.99, .99, 1.03);
        if (!floorArt) {
            MED float facing = max(dot(n, view), 0.0);
            if (facing < 0.55) {
                if (n.z > 0.0) {
                    MED float rim = (1.0 - smoothstep(.08, .55, facing)) * smoothstep(.0, .8, n.z);
                    emission += vec3(.21, .39, .60) * rim;
                }
                if (facing < 0.28) {
                    MED float edge = 1.0 - smoothstep(.08, .28, facing);
                    c.rgb = mix(c.rgb, vec3(.035, .066, .235), edge * .66);
                }
            }
        }
    }
#endif
    if (uGlow > 0.0
#ifndef TABLE_LIT
        && uLit != 0
#endif
        && board.x >= 0.0 && board.x <= uBoard.x && board.y >= 0.0 && board.y <= uBoard.y)
        shade += texture(uGlowMap, board / uBoard).rgb * (uGlow * ao);
    MED vec3 colour = c.rgb * shade + emission;
    // The gasket and button groove are matte. Keep their dark edges
    // readable even when the polished shells reflect a bright playfield.
    MED float polish = TABLE_MODE == 3 ? smoothstep(0.24, 0.72, base.r) : 1.0;
#if !defined(FLOOR_FLAT) && !defined(TABLE_NO_SPEC)
    if (uSpecular > 0.0) {
        MED vec3 h = normalize(uLightDir.xyz + view);
        colour += vec3(pow(max(dot(n, h), 0.0), TABLE_MODE == 3 ? 72.0 : 40.0) * uSpecular * polish * shadow);
    }
#endif
#ifdef TABLE_HAS_ENV
    if (TABLE_MODE == 3 && TABLE_REFLECT != 0) {
        vec3 r = reflect(-view, n);
        MED vec3 env;
        if (r.z < -0.02) env = Playfield(board + r.xy * (-vWorld.z / r.z));
        else env = Scene(vWorld, r);
        MED float f1 = 1.0 - max(dot(n, view), 0.0), f2 = f1 * f1;
        MED float f = 0.05 + 0.95 * (f2 * f2 * f1);
        colour = mix(colour, env, polish * (0.075 + f * 0.58));
    }
#endif
#ifdef NX_DESKTOP
#ifdef TABLE_LIT
    colour = RubyLight(board, n, view, c.rgb, colour, shadow, polish);
#else
    if (uRubyLight.x > 0.0 && uLit != 0)
        colour = RubyLight(board, n, view, c.rgb, colour, shadow, polish);
#endif
#else
    // Without the desktop's lighting the playfield's lamps still shine over
    // 1.0 (up to 2.8 with the glow): a lamp lit for good, the saver's sign,
    // was a white blot under the bloom.
    if (uEmission > 0.0 && uLive != 0 && (TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11))
        colour = Highlights(colour);
#endif
    // The switches use the otherwise unused UVs of the solid-colour
    // rings. V falls off towards the bezel, leaving a dark silhouette.
#if !defined(TABLE_CABINET) || TABLE_CABINET == 1
    if (TABLE_MODE == 0 && switchPulse > 0.0)
        colour += vec3(1.05, .69, .18) * switchPulse;
#endif
    // Only the inside discs use U in [2,3], from the lip to the core.
#ifdef TABLE_HAS_ENV
    if (TABLE_MODE == 3 && discU > 1.5)
        colour = mix(vec3(.44, .08, .20), vec3(1.48, .98, 1.09), smoothstep(2., 2.64, discU));
#endif
    fragColour = vec4(colour * SCENE_SCALE, c.a);
    }
}
