layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
    vec4 uSheen;
};
layout(location = 0) in vec4 vColour;
layout(location = 1) in vec2 vArt;
layout(location = 0) out vec4 fragColour;
void main() {
    vec3 c = mix(vColour.rgb * uTint.rgb, vec3(1.0), uTint.w);
    float u = dot(uSheen.xy, vArt) + uSheen.z;
    float band = max(1.0 - u * u, 0.0);
    c = mix(c, vec3(1.0), uSheen.w * band * band);
    fragColour = vec4(c, vColour.a * uExtra.x);
}
