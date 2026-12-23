// What surrounds the machine (nx_settings.h backgrounds), drawn without any
// texture: for each pixel, the ray from the eye either meets the floor the
// machine stands on (a carpet, sand and sea, a glossy dark floor) or goes on
// to the room or the sky. Included, after a uniform block that holds
// ENV_UNIFORMS (env_defs.glsl), by the background's program and the table's
// (the ball and the glass reflect it).
//
// World coordinates are the board's: x to the right, y towards the player,
// z up, in board pixels.
float Hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float Noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash(i), Hash(i + vec2(1, 0)), f.x), mix(Hash(i + vec2(0, 1)), Hash(i + vec2(1, 1)), f.x), f.y);
}
float Fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) { v += a * Noise(p); p = p * 2.03 + 17.0; a *= 0.5; }
    return v;
}
#include "ice.glsl"
#include "trench.glsl"
#include "volcano.glsl"
#include "pillar.glsl"
// The sky or the room, for a direction.
vec3 Env(vec3 d) {
    if (uEnv == 8) return IceSky(d);
    if (uEnv == 9) return TrenchSky(d);
    if (uEnv == 10) return VolcanoSky(d);
    if (uEnv == 11) return PillarSky(d);
    if (uEnv == 6) return mix(vec3(.09,.06,.17),vec3(.39,.46,.81),max(0.,d.z));
    if (uEnv == 7) return mix(vec3(.08,.27,.15),vec3(.58,.8,.71),max(0.,d.z));
    if (uEnv == 12) return mix(vec3(.19,.12,.19),vec3(.99,.78,.42),max(0.,d.z));
    if (uEnv == 13) return mix(vec3(.24,.50,.23),vec3(.29,.72,1.),smoothstep(-.25,.25,d.z));
    float up = d.z;
    if (uEnv == 1 || uEnv == 4) { // arcade: dark room, neon on the walls, ceiling panels
        float az = atan(d.x, -d.y);
        MED vec3 c = mix(vec3(0.05, 0.03, 0.09), vec3(0.015, 0.012, 0.03), clamp(up * 1.5, 0.0, 1.0));
        MED float band = abs(up - 0.12);
        c += vec3(1.6, 0.25, 1.1) * smoothstep(0.012, 0.0, band) + vec3(0.4, 0.05, 0.3) * exp(-band * 25.0);
        MED float band2 = abs(up - 0.27);
        c += vec3(0.2, 1.1, 1.6) * smoothstep(0.008, 0.0, band2) + vec3(0.04, 0.2, 0.3) * exp(-band2 * 30.0);
        MED float cab = step(0.5, fract(az * 3.0)) * smoothstep(0.1, 0.0, abs(up - 0.03)) * 0.25;
        if (cab > 0.0)
            c += vec3(0.5, 0.4, 0.9) * cab * (0.5 + 0.5 * sin(az * 37.0 + uTime));
        if (up > 0.55) {
            vec2 q = d.xy / up * 2.0;
            vec2 g = abs(fract(q) - 0.5);
            MED float panel = step(g.x, 0.32) * step(g.y, 0.18);
            c += vec3(1.3, 1.25, 1.15) * panel * smoothstep(0.55, 0.75, up);
        }
        return c;
    }
    if (uEnv == 5) { // warm ceiling, daylight through the bedroom window
        vec2 pane = abs(d.xy - vec2(-0.55, -0.5));
        return vec3(0.29, 0.22, 0.19) + vec3(0.6, 0.8, 1.0) * (1.0 - smoothstep(0.16, 0.23, max(pane.x, pane.y)));
    }
    if (uEnv == 2) { // Hoenn beach: sky, sun and clouds
        const vec3 sunDir = vec3(-0.462849, -0.822843, 0.329137);
        MED float h = clamp(up, 0.0, 1.0);
        MED vec3 c = mix(vec3(0.82, 0.9, 0.97), vec3(0.18, 0.45, 0.88), pow(h, 0.55));
        float s = max(dot(d, sunDir), 0.0);
        c += vec3(1.0, 0.85, 0.6) * pow(s, 12.0) * 0.5 + vec3(6.0, 5.4, 4.2) * smoothstep(0.9993, 0.9997, s);
        if (up > 0.0) {
            vec2 q = d.xy / (up + 0.08) * 1.4 + vec2(uTime * 0.01, 0.0);
            MED float cl = smoothstep(0.5, 0.78, Fbm(q));
            c = mix(c, vec3(1.0, 0.99, 0.97) * (0.85 + 0.25 * s), cl * smoothstep(0.0, 0.08, up));
        }
        return c;
    }
    if (uEnv == 3) { // night: stars, moon, a faint aurora
        float az = atan(d.x, -d.y);
        MED float h = clamp(up, 0.0, 1.0);
        MED vec3 c = mix(vec3(0.03, 0.05, 0.12), vec3(0.004, 0.006, 0.02), pow(h, 0.6));
        if (up > 0.02) {
            vec2 q = vec2(az * 120.0, up * 180.0);
            vec2 cell = floor(q);
            float r = Hash(cell);
            if (r >= 0.985) {
                MED float star = smoothstep(0.35, 0.0, length(fract(q) - 0.5));
                c += vec3(1.4, 1.4, 1.6) * star * (0.6 + 0.4 * sin(uTime * 2.0 + r * 40.0)) * smoothstep(0.02, 0.15, up);
            }
        }
        const vec3 moonDir = vec3(0.502802, -0.754203, 0.422354);
        float m = dot(d, moonDir);
        c += vec3(2.2, 2.2, 2.0) * smoothstep(0.9990, 0.9993, m) + vec3(0.25, 0.27, 0.35) * pow(max(m, 0.0), 40.0);
        MED float auEnv = exp(-abs(up - 0.3 - 0.08 * sin(az * 4.0)) * 14.0);
        if (auEnv > 0.002) {
            MED float au = Fbm(vec2(az * 3.0 + uTime * 0.05, 1.0)) * auEnv;
            c += vec3(0.1, 0.55, 0.3) * au * 0.6 + vec3(0.25, 0.08, 0.35) * au * au * 0.4;
        }
        return c;
    }
    return mix(vec3(0.035, 0.04, 0.06), vec3(0.01, 0.012, 0.02), clamp(up, 0.0, 1.0));
}
// Darker on the floor under and around the machine.
float Contact(vec2 p) {
    vec2 c = (uFootprint.xy + uFootprint.zw) * 0.5, e = (uFootprint.zw - uFootprint.xy) * 0.5;
    vec2 q = abs(p - c) - e;
    float sd = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
    return 1.0 - 0.8 * exp(-max(sd, 0.0) / 90.0) * (sd < 0.0 ? 1.0 : 0.9);
}
// The floor at p (on uFloorZ), seen along d from dist away.
vec3 Ground(vec3 p, vec3 d, float dist) {
    vec2 w = p.xy;
    float blur = clamp(dist / 9000.0, 0.0, 1.0);
    vec3 c;
    if (uEnv == 1) { // arcade carpet: neon confetti on navy, a spotlight on the machine
        vec2 q = w / 34.0;
        vec2 cell = floor(q), f = fract(q) - 0.5;
        float r = Hash(cell), r2 = Hash(cell + 7.0);
        vec2 o = vec2(r, r2) - 0.5;
        float shape = r < 0.33 ? abs(length(f - o * 0.4) - 0.18) - 0.05
                    : r < 0.66 ? length(f - o * 0.4) - 0.1
                    : abs(f.y - o.y * 0.4 - 0.12 * sin(f.x * 12.0 + r2 * 6.0)) - 0.035;
        float aa = fwidth(q.x) * 1.5 + 0.01;
        vec3 ink = r2 < 0.33 ? vec3(0.1, 0.85, 0.95) : r2 < 0.66 ? vec3(0.95, 0.2, 0.75) : vec3(0.98, 0.85, 0.15);
        float k = smoothstep(aa, -aa, shape) * (1.0 - blur);
        c = mix(vec3(0.03, 0.025, 0.07), ink * 0.45, k * 0.7);
        vec2 centre = (uFootprint.xy + uFootprint.zw) * 0.5;
        c *= 0.55 + 0.9 * exp(-length(w - centre) / 700.0);
    } else if (uEnv == 2) { // sand, then foam and the sea far behind the machine
        float shore = -1100.0 + 160.0 * sin(w.x * (1.0 / 900.0) + uTime * 0.2) + 60.0 * sin(w.x * (1.0 / 230.0));
        MED float sea = smoothstep(shore + 30.0, shore - 30.0, w.y);
        c = vec3(0.0);
        if (sea < 1.0) {
            MED float n = Fbm(w * (1.0 / 120.0)) * 0.5 + Noise(w * (1.0 / 9.0)) * (0.12 * (1.0 - blur));
            MED float ripple = sin(w.x * (1.0 / 34.0) + Fbm(w * (1.0 / 300.0)) * 6.0) * (0.04 * (1.0 - blur));
            c = vec3(0.86, 0.76, 0.56) * (0.85 + n * 0.3 + ripple);
            MED float wet = smoothstep(shore + 500.0, shore, w.y);
            c = mix(c, c * vec3(0.72, 0.68, 0.62), wet);
        }
        if (sea > 0.0) {
            MED vec3 water = mix(vec3(0.15, 0.62, 0.68), vec3(0.05, 0.3, 0.55), smoothstep(shore, shore - 6000.0, w.y));
            MED float sparkle = step(0.93, Noise(w * (1.0 / 14.0) + uTime)) * ((1.0 - blur) * 0.6);
            water += vec3(sparkle);
            c = mix(c, water, sea);
        }
        float foamDist = abs(w.y - shore + 40.0 * sin(uTime * 0.8 + w.x * (1.0 / 120.0)));
        if (foamDist < 80.0)
            c = mix(c, vec3(0.95, 0.97, 1.0), smoothstep(80.0, 0.0, foamDist) * 0.8);
    } else if (uEnv == 3) { // glossy dark floor reflecting the night
        vec2 g = abs(fract(w / 160.0) - 0.5);
        float line = smoothstep(0.5 - fwidth(w.x / 160.0) * 1.5, 0.5, max(g.x, g.y)) * (1.0 - blur);
        c = vec3(0.015, 0.018, 0.035) + vec3(0.12, 0.08, 0.3) * line * 0.5;
        c += Env(reflect(d, vec3(0.0, 0.0, 1.0))) * 0.35;
    } else if (uEnv == 8) {
        c = IceGround(w, d, blur);
    } else if (uEnv == 9) {
        c = TrenchGround(w, d, blur);
    } else if (uEnv == 10) {
        c = VolcanoGround(w, d, blur);
    } else if (uEnv == 11) {
        c = PillarGround(w, d, blur);
    } else {
        c = vec3(0.03, 0.032, 0.045);
    }
    c *= Contact(w);
    if (dist > 6000.0) {
        MED vec3 far = Env(normalize(vec3(d.xy, 0.0)));
        c = mix(c, far, smoothstep(6000.0, 20000.0, dist));
    }
    return c;
}
// Radiance along a ray from ro: the floor if it is met, else the sky.
vec3 Scene(vec3 ro, vec3 d) {
    if (d.z < -1e-4) {
        float t = (uFloorZ - ro.z) / d.z;
        if (t > 0.0) return Ground(ro + d * t, d, t);
    }
    return Env(d);
}
