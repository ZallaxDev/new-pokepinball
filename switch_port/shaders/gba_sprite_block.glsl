layout(std140, binding = 0) uniform Block {
    ivec4 uAffine[32];
    vec2 uTarget;
    int uMapping1d;
    int uDepth;
};
