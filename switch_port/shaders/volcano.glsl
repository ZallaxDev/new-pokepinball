// An ash sky lit from below by the caldera.
vec3 VolcanoSky(vec3 d) {
    float plume = Noise(3. * d.xy + vec2(0., d.z * 5. - uTime * .045));
    float glow = exp(-abs(d.z) * 5.);
    return vec3(.072, .045, .11) + vec3(.55, .108, .032) * glow * (.45 + plume);
}

vec3 VolcanoGround(vec2 w, vec3 d, float blur) {
    vec2 p = w - vec2(128., 218.);
    // The channels wind around a broad, solid central shelf.
    float crust = Noise(w / 89.);
    float river = abs(p.x + sin(p.y * .006) * 64.) - 420.
                + 72. * sin(p.y * .011 + p.x * .002) + 115. * (crust - .5);
    float rock = abs(river) - 48.;
    // Staggered basalt columns. The two nearest sublattices give both
    // the centre of each stone and its distance to the six edges.
    vec2 q = w / 103. + .17 * vec2(crust, Noise(w / 71.));
    vec2 cell = vec2(1., 1.73205);
    vec2 a = mod(q, cell) - cell * .5;
    vec2 b = mod(q + cell * .5, cell) - cell * .5;
    vec2 h = dot(a,a) < dot(b,b) ? a : b;
    float seed = Hash(round(2. * (q - h) / cell));
    float edge = .5 - max(abs(h.x), dot(abs(h), vec2(.5,.866025)));
    float aa = clamp(fwidth(q.x), .006, .1);
    float joint = smoothstep(.003, .005 + aa, edge);
    float facet = 1. - smoothstep(.023, .06 + aa, edge);
    vec3 stone = mix(vec3(.065,.049,.103), vec3(.24,.17,.22), seed * .67 + crust * .33);
    stone *= (.65 + .35 * joint) * (1. - facet * h.y);
    float heat = exp(-max(rock, 0.) * .013);
    stone += vec3(.52,.079,.014) * heat * (.32 + .59 * facet + .6 * (1. - joint));

    float flow = Noise(vec2(p.x / 47., p.y / 93. + uTime * .28) + 1.5 * crust);
    float core = smoothstep(.2, .92, flow + .13 * sin(river * .31 + uTime)) * (1. - blur);
    vec3 lava = mix(vec3(.69,.068,.018), vec3(1.34,.66,.085), core);
    // Detached pieces of crust break the current near the banks.
    float shore = rock + 26. * (.5 - seed) + 12. * edge;
    vec3 colour = mix(lava, stone, smoothstep(-1.5, 1.5, shore));
    vec2 ash = vec2(w.x + sin(w.y * .03 + uTime) * 6., w.y + uTime * 49.) / 92.;
    float ember = Hash(floor(ash));
    float spark = length((fract(ash) - vec2(.25 + .5 * ember, .5)) * vec2(1.4,.75));
    return colour + vec3(1.,.51,.1) * (1. - smoothstep(.008,.045,spark)) * ember * heat;
}
