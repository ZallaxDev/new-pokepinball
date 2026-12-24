// The scene onto the screen: bloom added, what is over 1.0 turned towards
// white (the game's colours, up to 1.0, untouched), grading, vignette and a
// little dither against banding. One program per grading (GRADE, set by the
// file including this): branches and parts the Switch's GPU paid for at
// every pixel (about 0.2 ms each at 720p) are folded or precomputed.
layout(std140, binding = 0) uniform Block {
    float uBloomStrength; // 0 with bloom off
    vec4 uPart; // the part of uScene drawn to: its size, and its last pixels' middle (1: whole)
};
layout(binding = 0) uniform MED sampler2D uScene;
layout(binding = 1) uniform MED sampler2D uBloom;
// The output's size, made by nx_post.c: R the vignette's factor (1 without
// it), G the dither noise.
layout(binding = 2) uniform MED sampler2D uFinish;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
MED vec3 Shoulder(MED vec3 c) {
    MED float m = max(c.r, max(c.g, c.b));
    if (m > 1.0) c = c / m + vec3((m - 1.0) * 0.35);
    return min(c, vec3(1.0));
}
void main() {
    MED vec3 c = texture(uScene, min(vUv * uPart.xy, uPart.zw)).rgb * 2.0; // 2: 1 / NX_SCENE_SCALE
    if (uBloomStrength > 0.0)
        c += texture(uBloom, vUv).rgb * uBloomStrength;
    c = Shoulder(c);
#if GRADE == 1
    MED float l = dot(c, vec3(0.299, 0.587, 0.114));
    c = clamp(mix(vec3(l), c, 1.25), 0.0, 1.0);
    c = c * c * (3.0 - 2.0 * c) * 0.35 + c * 0.65;
#elif GRADE == 2
    c *= vec3(1.06, 1.0, 0.88);
#elif GRADE == 3
    c *= vec3(0.9, 0.98, 1.08);
#endif
    MED vec2 f = texelFetch(uFinish, ivec2(gl_FragCoord.xy), 0).rg;
    fragColour = vec4(c * f.r + (f.g - 0.5) * (1.0 / 255.0), 1.0);
}
