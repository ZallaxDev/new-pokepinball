// The village's depth alone, so that village.frag runs once a pixel.
layout(binding = 0) uniform MED sampler2D uAtlas;
layout(location = 0) in vec2 vUv;
layout(location = 2) in vec4 vMap;
void main() {
    vec2 uv = vMap.w > 3.5 ? vec2(.3125, 0.) + fract(vMap.xy * .5) * .0625 : vUv;
    if (texture(uAtlas, uv).a < .5) discard;
}
