// A Pokémon turning in the Pokédex (fe_dex_model.c).
layout(std140, binding = 0) uniform Block {
    mat4 uMvp;
    mat4 uModel;
    vec4 uTint;  // rgb multiplied, w: how far the outline stands out (0: the body)
    vec4 uEye;   // xyz
    vec4 uKnown; // x: this far to a silhouette, y: brightness, z: 1: the picture as it is, unlit
};
