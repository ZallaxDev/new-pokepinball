// The lit lamps of the playfield (board space), for their light on the
// floor: the same lit amount as the table shader's emission.
layout(binding = 0) uniform MED sampler2D uLive;
layout(binding = 1) uniform MED sampler2D uArt;
layout(binding = 2) uniform MED sampler2D uBase;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
void main() {
    vec2 invSize = 1.0 / vec2(textureSize(uLive, 0));
    MED vec3 sum = vec3(0.0);
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++) {
            vec2 uv = vUv + (vec2(x, y) - 0.5) * invSize;
            MED float baseA = texture(uBase, uv).a;
            if (baseA > 0.0)
                sum += texture(uLive, uv).rgb * (baseA * texture(uArt, uv).a);
        }
    fragColour = vec4(sum * 0.25, 1.0);
}
