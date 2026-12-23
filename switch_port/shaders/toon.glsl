// Both the board and its actors use the same light bands and blue fill.
MED vec3 ToonShade(MED vec3 n, MED vec3 key, MED float shadow) {
    MED float d = dot(n, key);
    MED float light = smoothstep(-.05, .13, d) * .44 + smoothstep(.58, .75, d) * .22;
    return mix(vec3(.29, .36, .63), vec3(1.04, 1.05, 1.09),
                     .19 + light * (.54 + .46 * shadow));
}
