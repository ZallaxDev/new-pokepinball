layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
    vec4 uSheen;
};
layout(binding = 0) uniform sampler2D uImage;
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec2 vArt;
layout(location = 0) out vec4 fragColour;
void main() {
    vec4 t = texture(uImage, vUv); // premultiplied
    vec3 c = mix(t.rgb * uTint.rgb, vec3(t.a), uTint.w);
    float u = dot(uSheen.xy, vArt) + uSheen.z;
    float band = max(1.0 - u * u, 0.0);
    c = mix(c, vec3(t.a), uSheen.w * band * band);
    fragColour = vec4(c, t.a) * uExtra.x;
}
