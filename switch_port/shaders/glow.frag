// The lit lamps of the playfield (board space), for their light on the
// floor: the same lit amount as the table shader's emission.
layout(binding = 0) uniform sampler2D uLive;
layout(binding = 1) uniform sampler2D uArt;
layout(binding = 2) uniform sampler2D uBase;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++) {
            vec2 uv = vUv + (vec2(x, y) - 0.5) / vec2(textureSize(uLive, 0));
            // The lamp's own colour, as lit as its base says (lamp_base.frag).
            sum += texture(uLive, uv).rgb * texture(uBase, uv).a * texture(uArt, uv).a;
        }
    fragColour = vec4(sum * 0.25, 1.0);
}
