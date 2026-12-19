// Run-time text in the frontend (fe_draw.c's FeDraw_Text): a distance field
// atlas (fe_font.h), filled, with an optional outline around it; softened
// for a shadow. Premultiplied out.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;  // fill, straight alpha (named as fe_sprite.vert's block)
    vec4 uExtra; // outline, straight alpha
    vec4 uSheen; // x: outline width (distance units), y: alpha, z: softness
};
layout(binding = 0) uniform sampler2D uFont;
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec2 vArt;
layout(location = 0) out vec4 fragColour;
void main() {
    float d = texture(uFont, vUv).r;
    float w = max(fwidth(d) * 0.75, 0.002) + uSheen.z;
    float fillA = smoothstep(0.5 - w, 0.5 + w, d);
    vec4 c = vec4(uTint.rgb * uTint.a, uTint.a) * fillA;
    if (uSheen.x > 0.0) {
        float e = 0.5 - uSheen.x;
        float outA = smoothstep(e - w, e + w, d);
        c += vec4(uExtra.rgb * uExtra.a, uExtra.a) * outA * (1.0 - c.a);
    }
    fragColour = c * uSheen.y;
}
