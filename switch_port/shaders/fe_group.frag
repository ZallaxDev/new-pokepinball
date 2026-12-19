// A group drawn whole into its own target, laid over the picture at one
// alpha (fe_draw.c's FeDraw_EndGroup): the target holds premultiplied
// colour, sampled where this pixel is (uExtra.yz: one over its size).
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
};
layout(binding = 0) uniform sampler2D uImage;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    fragColour = texture(uImage, gl_FragCoord.xy * uExtra.yz) * uExtra.x;
}
