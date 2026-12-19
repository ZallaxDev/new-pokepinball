layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uSize;
    vec4 uTop;
    vec4 uBottom;
    vec4 uBorder;
    vec4 uMode;
    vec4 uUv;
    vec4 uExtra;
};
layout(location = 0) in vec2 vLocal;
layout(location = 0) out vec4 fragColour;

float RoundedBox(vec2 p, vec2 halfSize, float r) {
    vec2 q = abs(p) - halfSize + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// The soft shadow of a rounded box (FeDraw_BoxShadow): coverage falls off
// over uMode.x either side of the edge; uTop is the colour.
void main() {
    float d = RoundedBox(vLocal, uSize.xy, uSize.z);
    float t = clamp((d + uMode.x) / (2.0 * uMode.x), 0.0, 1.0);
    float a = 1.0 - t * t * (3.0 - 2.0 * t);
    fragColour = vec4(uTop.rgb, 1.0) * (uTop.a * a * uExtra.x);
}
