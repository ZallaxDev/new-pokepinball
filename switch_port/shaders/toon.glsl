// Both the board and its actors use the same light bands and blue fill.
vec3 ToonShade(vec3 n, vec3 key, float shadow) {
    float d = dot(n, key);
    float light = smoothstep(-.05, .13, d) * .44 + smoothstep(.58, .75, d) * .22;
    return mix(vec3(.29, .36, .63), vec3(1.04, 1.05, 1.09),
                     .19 + light * (.54 + .46 * shadow));
}
