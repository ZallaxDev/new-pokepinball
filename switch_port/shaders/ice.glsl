// Polar twilight. The glacier has a salmon rim opposite a blue shadow.
vec3 IceSky(vec3 d) {
    float dawn = max(0.,dot(d,vec3(-.6,-.8,.08)));
    vec3 horizon = mix(vec3(.39,.66,.82),vec3(1.,.68,.56),dawn*dawn);
    return mix(horizon,vec3(.11,.18,.44),smoothstep(.0,.68,d.z));
}

// A floe per staggered cell. The gap between the two closest squared
// distances gives straight fractured rims even where three sheets meet.
vec3 IceGround(vec2 w, vec3 d, float blur) {
    vec2 p = vec2(.91*w.x+.41*w.y, -.41*w.x+.91*w.y)/vec2(224.,164.);
    vec2 cell = floor(p);
    float first = 8., second = 8., seed = 0.;
    vec2 centre = vec2(0.);
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 id = cell+vec2(i,j);
            float h = Hash(id);
            vec2 offset = vec2(h,fract(h*37.))-0.5;
            vec2 v = id+.5+.61*offset-p;
            float radius = dot(v,v);
            second = min(second,max(first,radius));
            if (radius < first) {
                first = radius;
                centre = v;
                seed = h;
            }
        }
    }
    float grain = Noise(w/32.);
    float rim = second-first-.065-.26*seed+.026*(grain-.5);
    float aa = .008+.09*blur;
    float wave = Noise(w/vec2(59.,17.)+vec2(.21,-.08)*uTime);
    vec3 sea = mix(vec3(.035,.17,.34),vec3(.07,.53,.69),
                   .45*wave+.55*smoothstep(-.23,-.025,rim));
    float foam = 1.-smoothstep(.008,.015+aa,abs(rim+.068+.039*wave));
    sea += vec3(.33,.56,.58)*foam*smoothstep(.22,.7,wave);
    vec3 snow = mix(vec3(.34,.69,.85),vec3(.87,.93,.97),
                    .45*seed+.35*grain+.2*wave);
    snow += vec3(.09,.08,.04)*(1.-smoothstep(.02,.05+aa,rim));
    vec3 wall = mix(vec3(.09,.37,.62),vec3(.22,.73,.8),smoothstep(-.4,.4,centre.y));
    vec3 floe = mix(wall,snow,smoothstep(.032-aa,.032+aa,rim));
    vec3 colour = mix(sea,floe,smoothstep(-aa,aa,rim));
    return mix(colour,IceSky(d),.37*blur);
}
