// The boards' Pokémon (pokemon.frag) as the wild encounters are lit, without
// what only a board has (shadow map, glow, HDR): same bands, paint and ink.
#include "fe_model_block.glsl"
#include "toon.glsl"
layout(binding = 0) uniform sampler2D uTexture;
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec3 vWorld;
layout(location = 0) out vec4 fragColour;
vec3 Shaded() {
    vec3 n = normalize(vNormal);
    vec3 view = normalize(uEye.xyz - vWorld);
    vec3 albedo = texture(uTexture, vUv).rgb;
    float gold = smoothstep(.025, .14, albedo.r - albedo.b);
    float luma = dot(albedo, vec3(.3, .59, .11));
    vec3 paint = max(vec3(0), mix(vec3(luma), albedo, 1.58));
    paint *= mix(vec3(.84, 1.03, 1.09), vec3(1.0), gold);
    vec3 key = normalize(normalize(vec3(-.40, .82, .25)) + .48 * view);
    float rim = (1.0 - smoothstep(.08, .55, max(dot(n, view), 0.0))) * smoothstep(.0, .8, n.y);
    float spec = max(dot(n, normalize(key + view)), 0.0);
    vec3 colour = paint * ToonShade(n, key, 1.0) + vec3(.25, .48, .68) * rim;
    if (spec > 0.65)
        colour += vec3(.86, .95, 1.0) * pow(spec, 38.0) * (.22 + .48 * gold);
    colour = mix(colour, paint * vec3(1.18, 1.03, .76), .48) * uTint.rgb;
    // Over 1.0 towards white, as post_compose.glsl ends the boards' picture.
    float m = max(colour.r, max(colour.g, colour.b));
    if (m > 1.0) colour = colour / m + vec3((m - 1.0) * .35);
    return min(colour, vec3(1.0));
}
void main() {
    vec3 ink = vec3(.035, .066, .235);
    vec3 colour;
    if (uTint.w > 0.0)
        colour = ink;
    else if (uKnown.z > 0.0) // a printed picture, a lit screen: as it is
        colour = texture(uTexture, vUv).rgb;
    else
        colour = Shaded() * uKnown.y;
    fragColour = vec4(mix(colour, vec3(.17, .22, .38), uKnown.x), 1.0);
}
