// What is around classic mode's picture (nx_classic_look.c), over the table's
// own colour there.
//   uTextured 1: Poke Balls in the game's own pixels, and darker to the edges.
//     uColour: xy the screen's size, z its pixels per pixel of the game
//   uTextured 2: the picture (uUvRect of the texture) blurred over a small
//     target. uColour: xy the texture's size, w how much of it is this frame's
//   uTextured 3: that target, darkened, over the screen.
layout(std140, binding = 0) uniform Block {
    vec4 uRect;
    vec4 uUvRect;
    vec4 uColour;
    int uTextured;
};
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;

float Ball(vec2 p, float turn) {
    float c = cos(turn), s = sin(turn);
    p = vec2(c * p.x + s * p.y, c * p.y - s * p.x);
    float r = length(p);
    if (r > 17.0)
        return 0.0;
    if (r > 14.5)
        return 1.0;
    if (r < 3.0)
        return 1.0;
    if (r < 5.5)
        return 0.0;
    if (abs(p.y) < 1.3)
        return 1.0;
    return p.y < 0.0 ? 0.45 : 0.0;
}

void main() {
    if (uTextured == 1) {
        vec2 fromCentre = (vUv - 0.5) * uColour.xy;
        vec2 p = floor(fromCentre / uColour.z) + 0.5;
        // (two lattices, one between the other's balls)
        vec2 a = mod(p, 52.0) - 26.0, b = mod(p + 26.0, 52.0) - 26.0;
        float ball = max(Ball(a, 0.35), Ball(b, -0.35));
        vec2 e = abs(vUv - 0.5) * 2.0;
        float dark = 0.12 + 0.42 * smoothstep(0.25, 1.15, length(e * vec2(1.0, 0.8)));
        float light = 0.13 * ball * (1.0 - 0.5 * dark);
        float alpha = 1.0 - (1.0 - dark) * (1.0 - light);
        fragColour = vec4(vec3(light / alpha), alpha);
    } else if (uTextured == 2) {
        vec3 sum = vec3(0.0);
        float total = 0.0;
        for (int y = -16; y <= 16; y++)
            for (int x = -16; x <= 16; x++) {
                vec2 d = vec2(float(x), float(y));
                float w = exp(-dot(d, d) * 0.0075);
                vec2 at = uUvRect.xy + clamp(vUv + d * vec2(0.0155, 0.0115), 0.004, 0.996) * uUvRect.zw;
                sum += w * texelFetch(uTex, ivec2(at * uColour.xy), 0).rgb;
                total += w;
            }
        fragColour = vec4(sum / total, uColour.w);
    } else {
        // (a target's rows go from the foot up; blurred once more, over what the few pixels taken left uneven)
        vec3 c = vec3(0.0);
        for (int y = -1; y <= 1; y++)
            for (int x = -1; x <= 1; x++)
                c += texture(uTex, vec2(vUv.x, 1.0 - vUv.y) + vec2(float(x), float(y)) * 0.03).rgb * float((2 - abs(x)) * (2 - abs(y))) / 16.0;
        // (not y: some phones' compilers do not let a loop's name go with the loop, and refuse a second one)
        float grey = dot(c, vec3(0.299, 0.587, 0.114));
        // (a grain finer than a step of colour: no bands)
        float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
        fragColour = vec4(max(mix(vec3(grey), c, 1.25), 0.0) * 0.5 + grain / 255.0, 1.0);
    }
}
