// Classic mode's picture with one of the player's filters (nx_classic_look.c):
// it is drawn at a whole number of screen pixels per pixel of the game.
//   uColour: x that scale, yz the texture's size
//   uTextured: the filter (NX_FILTER_*): 1 a screen's grid, 2 a television's lines, 3 smooth edges
layout(std140, binding = 0) uniform Block {
    vec4 uRect;
    vec4 uUvRect;
    vec4 uColour;
    int uTextured;
};
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;

ivec2 gLow, gHigh; // the picture's corners in its texture

vec4 At(ivec2 p) {
    return texelFetch(uTex, clamp(p, gLow, gHigh), 0);
}

// Brightness counts most; what is see-through is like nothing else.
vec4 Weighed(vec4 c) {
    float y = dot(c.rgb, vec3(0.299, 0.587, 0.114));
    return vec4(y * 48.0, (c.b - y) * 4.0, (c.r - y) * 4.0, c.a * 64.0);
}

float Apart(vec4 a, vec4 b) {
    return dot(abs(a - b), vec4(1.0));
}

// Edges found as xBR does (Hyllian's rule, written anew): of the two diagonals
// at each corner of the pixel, the one along which the colours change less;
// the corner beyond it takes the neighbour's colour, by a line at 45 degrees,
// or at 27 where the edge goes on flatter or steeper.
vec4 Smooth(ivec2 p, vec2 f, float scale) {
    vec4 E = At(p), e = Weighed(E), result = E;

    for (int i = 0; i < 4; i++) {
        ivec2 s = ivec2((i & 1) == 0 ? 1 : -1, (i & 2) == 0 ? 1 : -1), x = ivec2(s.x, 0), y = ivec2(0, s.y);
        vec4 F = At(p + x), H = At(p + y);
        vec4 wf = Weighed(F), wh = Weighed(H);
        if (Apart(e, wf) < 1.0 || Apart(e, wh) < 1.0)
            continue;
        vec4 wi = Weighed(At(p + s)), wc = Weighed(At(p + x - y)), wg = Weighed(At(p + y - x));
        float along = Apart(e, wc) + Apart(e, wg) + Apart(wi, Weighed(At(p + s + y))) +
                      Apart(wi, Weighed(At(p + s + x))) + 4.0 * Apart(wh, wf);
        float across = Apart(wh, Weighed(At(p - x))) + Apart(wh, Weighed(At(p + y + y))) +
                       Apart(wf, Weighed(At(p + x + x))) + Apart(wf, Weighed(At(p - y))) + 4.0 * Apart(e, wi);
        if (along >= across)
            continue;
        vec2 q = vec2(s.x > 0 ? f.x : 1.0 - f.x, s.y > 0 ? f.y : 1.0 - f.y);
        float flatter = Apart(wf, wg), steeper = Apart(wh, wc);
        float cover = (q.x + q.y - 1.5) * 0.7071;
        if (2.0 * flatter <= steeper && Apart(e, wg) >= 1.0)
            cover = max(cover, (0.5 * q.x + q.y - 1.0) * 0.8944);
        if (2.0 * steeper <= flatter && Apart(e, wc) >= 1.0)
            cover = max(cover, (q.x + 0.5 * q.y - 1.0) * 0.8944);
        result = mix(result, Apart(e, wf) <= Apart(e, wh) ? F : H, clamp(cover * scale + 0.5, 0.0, 1.0));
    }
    return result;
}

void main() {
    vec2 size = uColour.yz, at = (uUvRect.xy + vUv * uUvRect.zw) * size;
    float scale = uColour.x;
    gLow = ivec2(uUvRect.xy * size + 0.5);
    gHigh = ivec2((uUvRect.xy + uUvRect.zw) * size + 0.5) - 1;
    ivec2 p = ivec2(floor(at));
    vec2 f = at - vec2(p);
    vec4 c;

    if (uTextured == 3) {
        c = Smooth(p, f, scale);
    } else if (uTextured == 2) {
        // The colours run a little into each other along a line.
        vec4 l = At(p - ivec2(1, 0)), r = At(p + ivec2(1, 0));
        float beam = scale < 3.0 ? 1.0 - step(0.5, f.y) : 0.5 - 0.5 * cos(6.2831853 * f.y);
        c = At(p);
        c.rgb = mix(c.rgb, f.x < 0.5 ? l.rgb : r.rgb, abs(f.x - 0.5) * 0.5 * (f.x < 0.5 ? l.a : r.a));
        c.rgb *= scale < 2.0 ? 1.0 : mix(0.66, 1.1, beam);
    } else {
        // A line as wide as a quarter of a pixel, at its right and its foot.
        float line = max(1.0, floor(scale * 0.25)) / scale;
        vec2 on = step(vec2(1.0 - line - 0.001), f);
        c = At(p);
        c.rgb *= scale < 2.0 ? 1.0 : 1.0 - (scale < 3.0 ? 0.16 : 0.3) * max(on.x, on.y);
    }
    fragColour = vec4(min(c.rgb, 1.0), c.a);
}
