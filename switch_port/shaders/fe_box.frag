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
layout(binding = 0) uniform sampler2D uImage;
layout(location = 0) in vec2 vLocal;
layout(location = 0) out vec4 fragColour;

float RoundedBox(vec2 p, vec2 halfSize, float r) {
    vec2 q = abs(p) - halfSize + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    float d = RoundedBox(vLocal, uSize.xy, uSize.z);
    float aa = max(fwidth(d), 1e-4);
    float cover = clamp(0.5 - d / aa, 0.0, 1.0);
    vec4 fill = mix(uTop, uBottom, clamp(vLocal.y / (2.0 * uSize.y) + 0.5, 0.0, 1.0));
    if (uMode.w > 0.5) {
        vec2 k = vLocal / (2.0 * uSize.xy) + 0.5;
        vec4 t = texture(uImage, mix(uUv.xy, uUv.zw, k));
        fill = vec4(mix(t.rgb, fill.rgb, uMode.z * fill.a), 1.0);
    }
    vec4 c = fill;
    if (uSize.w > 0.0) {
        float inner = clamp(0.5 - (d + uSize.w) / aa, 0.0, 1.0);
        c = mix(uBorder, fill, inner);
    }
    fragColour = vec4(c.rgb * c.a, c.a) * (cover * uExtra.x);
}
