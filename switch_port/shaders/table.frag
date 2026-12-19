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
#endif
#include "env.glsl"
#include "table_inputs.glsl"
vec4 Art(sampler2D t, vec2 uv) {
    if (uArt == 1) return texture(t, uv);
    vec2 size = vec2(textureSize(t, 0));
    vec2 p = uv * size, seam = floor(p + 0.5);
    p = seam + clamp((p - seam) / max(fwidth(p), vec2(1e-5)), -0.5, 0.5);
    // The gradients only pick the mip level: textures without mipmaps take
    // a plain sample, cheaper on the Switch's GPU (the sharp art's floor
    // texture; the HQ art has mipmaps).
#ifndef GL_ES // (GLSL ES has no textureQueryLevels; the gradients alone do there)
    if (textureQueryLevels(t) == 1) return texture(t, p / size);
#endif
    return textureGrad(t, p / size, dFdx(uv), dFdy(uv));
}
float Shadow() {
    vec3 p = vLight.xyz / vLight.w * 0.5 + 0.5;
    if (p.x <= 0.0 || p.x >= 1.0 || p.y <= 0.0 || p.y >= 1.0 || p.z >= 1.0) return 1.0;
    p.z -= 0.0012;
    // Fast shadows (setting 2): one tap, the hardware's 2x2 comparison.
    if (uShadows == 2) return texture(uShadowMap, p);
#ifdef NX_DESKTOP
    if (uRubyLight.x > 0.0) {
        // Fixed disk in light space keeps the penumbra stable as the camera moves.
        vec2 tap = vec2(1.0, 0.0);
        float sum = 0.0;
        for (int i = 0; i < 16; ++i) {
            float radius = uShadowTexel.x * 3.4 * sqrt((float(i) + 0.5) / 16.0); // 3.4 texels: sharper with a bigger map
            sum += texture(uShadowMap, vec3(p.xy + tap * radius, p.z));
            tap = mat2(-0.73737, 0.67549, -0.67549, -0.73737) * tap;
        }
        return sum / 16.0;
    }
#endif
    // Four taps half a texel out, each one the hardware's 2x2 comparison:
    // a 3x3 tent.
    vec2 o = uShadowTexel * 0.5;
    float s = texture(uShadowMap, vec3(p.xy + o, p.z)) + texture(uShadowMap, vec3(p.xy - o, p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(o.x, -o.y), p.z))
            + texture(uShadowMap, vec3(p.xy + vec2(-o.x, o.y), p.z));
    return s * 0.25;
}
// The playfield as the ball sees it, at board position b.
vec3 Playfield(vec2 b) {
    vec2 uv = b / uBoard;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return vec3(0.16, 0.05, 0.08);
    vec4 t = texture(uFloorArt, uv);
    vec3 l = texture(uFloorLive, uv).rgb;
    return (uLive != 0 ? mix(t.rgb, l * t.rgb, t.a) : t.rgb) * 0.9;
}
// What is over 0.92 compressed before the bloom takes it: a lit lamp keeps
// its hue and its lettering instead of clipping to white (the scene's
// target holds no more than 2.0).
vec3 Highlights(vec3 colour) {
    float peak = max(colour.r, max(colour.g, colour.b));
    float over = max(peak - 0.92, 0.0);
    return colour * (1.0 - (over / max(peak, 0.92)) * (over / (0.69 + over)));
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
    vec3 n = normalize(vNormal);
    vec2 board = vWorld.xy - uShake;
    vec3 view = normalize(uEye.xyz - vWorld);
#ifdef NX_DESKTOP
    if (uEye.w == 2.0 && uLit != 0 && TABLE_MODE == 0) n = RubyShopNormal(board, vWorld.z, n);
#endif
    float diffuse = max(dot(uLightDir.xyz, n), 0.0);
    // Where the light does not reach (and nothing shines back) the shadow
    // multiplies nothing: its taps are left out.
#ifdef NX_DESKTOP
    bool shadowed = diffuse > 0.0 || uSpecular > 0.0 || uRubyLight.x > 0.0;
#else
    bool shadowed = diffuse > 0.0 || uSpecular > 0.0;
#endif
    float shadow = uShadows != 0 && uLit != 0 && shadowed ? Shadow() : 1.0;
    float ao = 1.0;
    if (uAo != 0 && uLit != 0) {
        float h = texture(uAoMap, (board - uAoBox.xy) * uAoBox.zw).r;
        ao = 1.0 - 0.32 * smoothstep(0.0, 1.0, (h - vWorld.z) / 36.0);
    }
    vec3 shade = min(uAmbient.rgb * ao + uLightColour.rgb * diffuse * shadow, vec3(1.0));
    vec3 glow = uGlow > 0.0 && uLit != 0 ? texture(uGlowMap, board / uBoard).rgb * uGlow * ao : vec3(0.0);
    vec3 base = uMaterial.rgb * vColour.rgb, emission = vec3(0.0);
    if (TABLE_MODE == 3 && uEmission > .5 && base.r > .8 && base.g < .2)
        base = BallPaint(vUv, uEmission);
    vec4 c;
    if (TABLE_MODE == 7) {
        // Sky Pillar: lateral margins and two independently scrolling maps.
        float x = clamp((board.x + 8.0) / 256.0, 0.002, 0.998);
        vec4 sky = Art(uTex0, vec2(x, fract((board.y + uEmission) / 512.0)));
        vec4 clouds = Art(uTex1, vec2(x, fract(board.y / 512.0 + uMaterial.a)));
        c = vec4(mix(sky.rgb, clouds.rgb, clouds.a), 1.0);
    } else if (TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11) {
        vec4 table = Art(uTex1, vUv);
        vec3 live = Art(uTex0, vUv).rgb;
        vec2 lampUv = vUv;
        // Both tables' lights redrawn as vectors (remastered backgrounds): over
        // their bands the playfield shows the pixel the band names (the
        // original light's edge goes), then the art goes over it.
        vec4 lights = vec4(0.0);
        float lightsLit = 0.0;
        if (TABLE_MODE == 10 || TABLE_MODE == 11) {
            vec2 q = (board - uLightsBox.xy) * uLightsBox.zw;
            vec2 qx = dFdx(q), qy = dFdy(q);
            if (uLightsBox.z > 0.0 && q == clamp(q, vec2(0.0), vec2(1.0))) {
                vec4 ref = texture(uLightsRef, q);
                if (ref.a > 0.5) {
                    vec3 xyz = floor(ref.rgb * 255.0 + 0.5);
                    vec2 uv = vec2(xyz.x + 0.5, xyz.y + 256.0 * xyz.z + 0.5) * uLightsUv.xy + uLightsUv.zw;
                    table = textureLod(uTex1, uv, 0.0);
                    live = textureLod(uTex0, uv, 0.0).rgb;
                    lampUv = uv;
                }
                lights = textureGrad(uLightsArt, q, qx, qy);
                lightsLit = textureGrad(uLightsLit, q, qx, qy).r;
            }
        }
        vec3 rgb = uLive != 0 ? mix(table.rgb, live * table.rgb, table.a) : table.rgb;
        vec3 marks = vec3(0.);
        if (TABLE_MODE == 10 || TABLE_MODE == 11) {
            // Gate the detail against the current palette so inserts stay live.
            vec4 detail = texture(uShape, vUv);
            marks = detail.rgb - detail.a * (128.0 / 255.0);
            vec3 field = TABLE_MODE == 10 ? vec3(140, 222, 148) : vec3(255, 173, 115);
            float sand = distance(rgb, vec3(255, 222, 173) / 255.0);
            float mask = 1.0 - smoothstep(0.02, 0.115, min(distance(rgb, field / 255.0), sand));
            rgb = clamp(rgb + mask * marks, 0.0, 1.0);
        }
        if (uEmission > 0.0 && uLive != 0) {
            // How lit the lamp is comes from the lamps' base (its alpha,
            // texel for texel there): a difference taken here, between the
            // sharp art and the smoothed base, lit every contrasted edge.
            emission = texture(uLampBase, lampUv).a * live * table.rgb * table.a * uEmission;
        }
#ifdef NX_DESKTOP
        if (uEye.w == 2.0 && uLit != 0) rgb = RubyField(board, rgb, emission);
        if (TABLE_MODE == 11 && uLightsBox.z > 0.0 && uLit != 0)
            rgb = SapphireField(board, rgb, marks, emission);
#endif
        if (TABLE_MODE == 10 || TABLE_MODE == 11) {
            // Premultiplied; lit: the share of it that shines, as a lamp.
            rgb = rgb * (1.0 - lights.a) + lights.rgb;
            emission = emission * (1.0 - lights.a) + lightsLit * lights.rgb / max(lights.a, 1e-3) * uEmission;
        }
#ifdef NX_DESKTOP
        if (TABLE_MODE == 10) rgb = RubyPond(board, rgb);
#endif
        c = vec4(rgb * base, uMaterial.a);
    } else if (TABLE_MODE == 2) {
        c = vec4(Art(uTex0, vUv).rgb * base, texture(uTex1, vUv).r);
    } else {
        if (TABLE_MODE == 8 && board.y > 288.0) discard;
        vec4 t = Art(uTex0, vUv);
        c = vec4(t.rgb * base, t.a * uMaterial.a);
#ifdef NX_DESKTOP
        if (uEye.w == 2.0 && uLit != 0 && TABLE_MODE == 0) c.rgb = RubyCabinet(board, c.rgb);
        if (uEye.w == 3.0 && uLit != 0 && TABLE_MODE == 0) c.rgb = SapphireCabinet(board, c.rgb);
#endif
        if (TABLE_MODE == 6) {
            // Groudon: the red fissures cycle more strongly than the basalt.
            float hot = smoothstep(0.32, 0.65, t.r - max(t.g, t.b));
            float pulse = clamp(uEmission, 0.0, 1.0);
            c.rgb *= mix(0.78 + 0.22 * pulse, pulse, hot);
            emission = hot * c.rgb * 0.42 * pulse;
        }
    }
    if (TABLE_CUT != 0) {
        vec2 s = texture(uShape, vUv).rg;
        c.a = TABLE_CUT == 1 ? s.r : s.g;
    }
    if (c.a <= uAlphaRef) discard;
#ifdef NX_DESKTOP
    bool toon = uEye.w > .5 && uLit != 0;
    bool floorArt = TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11;
    if (toon) {
        vec3 key = normalize(uLightDir.xyz + .48 * view);
        vec3 bands = ToonShade(n, key, shadow);
        // Keep the live lettering and the lamp masks clear on the flat artwork.
        float luma = dot(c.rgb, vec3(.30, .59, .11));
        c.rgb = max(vec3(0), mix(vec3(luma), c.rgb, floorArt ? 1.03 : 1.08));
        shade = mix(shade, bands * mix(.57, 1.0, ao), floorArt ? .60 : .90);
        // Indigo bounce in cast shadows, warm paint under the key.
        shade *= mix(vec3(.81, .89, 1.12), vec3(1.05, 1.01, .98), shadow);
        if (floorArt) shade *= vec3(.99, .99, 1.03);
        if (!floorArt) {
            float facing = max(dot(n, view), 0.0);
            float rim = (1.0 - smoothstep(.08, .55, facing)) * smoothstep(.0, .8, n.z);
            emission += vec3(.21, .39, .60) * rim;
            float edge = 1.0 - smoothstep(.08, .28, facing);
            c.rgb = mix(c.rgb, vec3(.035, .066, .235), edge * .66);
        }
    }
#endif
    vec3 colour = c.rgb * shade + c.rgb * glow + emission;
    // The gasket and button groove are matte. Keep their dark edges
    // readable even when the polished shells reflect a bright playfield.
    float polish = TABLE_MODE == 3 ? smoothstep(0.24, 0.72, base.r) : 1.0;
    if (uSpecular > 0.0) {
        vec3 h = normalize(uLightDir.xyz + view);
        colour += vec3(pow(max(dot(n, h), 0.0), TABLE_MODE == 3 ? 72.0 : 40.0) * uSpecular * polish) * shadow;
    }
    if (TABLE_MODE == 3 && TABLE_REFLECT != 0) {
        vec3 r = reflect(-view, n), env;
        if (r.z < -0.02) env = Playfield(board + r.xy * (-vWorld.z / r.z));
        else env = Scene(vWorld, r);
        float f = 0.05 + 0.95 * pow(1.0 - max(dot(n, view), 0.0), 5.0);
        colour = mix(colour, env, polish * (0.075 + f * 0.58));
    }
#ifdef NX_DESKTOP
    if (uRubyLight.x > 0.0 && uLit != 0)
        colour = RubyLight(board, n, view, c.rgb, colour, shadow, polish);
#else
    // Without the desktop's lighting the playfield's lamps still shine over
    // 1.0 (up to 2.8 with the glow): a lamp lit for good, the saver's sign,
    // was a white blot under the bloom.
    if (uEmission > 0.0 && uLive != 0 && (TABLE_MODE == 1 || TABLE_MODE == 10 || TABLE_MODE == 11))
        colour = Highlights(colour);
#endif
    // The switches use the otherwise unused UVs of the solid-colour
    // rings. V falls off towards the bezel, leaving a dark silhouette.
    if (TABLE_MODE == 0 && uLit != 0 && uDisplay.w > 0. && abs(vUv.x-uDisplay.z) < .1) {
        float pulse = smoothstep(.0, .8, uDisplay.w);
        colour += vec3(1.05, .69, .18) * pulse * (1. - vUv.y);
    }
    // Only the inside discs use U in [2,3], from the lip to the core.
    if (TABLE_MODE == 3 && vUv.x > 1.5)
        colour = mix(vec3(.44, .08, .20), vec3(1.48, .98, 1.09), smoothstep(2., 2.64, vUv.x));
    fragColour = vec4(colour * SCENE_SCALE, c.a);
}
