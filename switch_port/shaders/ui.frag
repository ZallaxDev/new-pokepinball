layout(std140, binding = 0) uniform Block {
    vec2 uScreen;
};
layout(binding = 0) uniform sampler2D uFont;
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColour;
layout(location = 2) in vec4 vParams;
layout(location = 0) out vec4 fragColour;
void main() {
    float alpha;
    if (vParams.x < 0.5) {
        float d = texture(uFont, vUv).r;
        float w = max(fwidth(d) * 0.75, 0.01);
        alpha = smoothstep(0.5 - w, 0.5 + w, d);
    } else {
        vec2 half_ = vParams.zw * 0.5;
        vec2 q = abs(vUv - half_) - (half_ - vec2(vParams.y));
        float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vParams.y;
        alpha = clamp(0.5 - dist, 0.0, 1.0);
    }
    fragColour = vec4(vColour.rgb, vColour.a * alpha);
}
