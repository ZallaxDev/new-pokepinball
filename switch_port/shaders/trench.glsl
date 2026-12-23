// The surface only reaches the abyss as a soft blue cone.
vec3 TrenchSky(vec3 d) {
    float up = max(0.,dot(d,vec3(-.32,-.4,.858)));
    return vec3(.01,.055,.15)+vec3(.05,.5,.58)*up*up*up;
}

// Three shelves following the same fault. Lighter seams mark their lips.
vec3 TrenchGround(vec2 w, vec3 d, float blur) {
    vec2 p = w-vec2(128.,160.);
    float bend = 112.*sin(p.y*.008)+57.*sin(p.y*.016);
    float rock = Noise(p/68.)+.33*Noise(p/22.);
    float edge = abs(p.x-bend)+111.*rock-358.;
    float depth = clamp(edge/360.,0.,1.);
    float stepUp = smoothstep(-8.,4.,edge)+smoothstep(66.,75.,edge)
                   +smoothstep(174.,181.,edge);
    float lip = min(abs(edge),min(abs(edge-72.),abs(edge-178.)));
    vec3 abyss = mix(vec3(.015,.018,.095),vec3(.015,.16,.28),smoothstep(-230.,45.,edge));
    vec3 c = abyss+vec3(.02,.042,.058)*stepUp*rock;
    c += vec3(.03,.29,.26)*exp(-lip/17.)*rock;

    // Surface caustics disperse along the ledges. Tilting the shafts
    // towards the light keeps their motion separate from the plankton.
    float beam = p.x+.37*p.y;
    float rays = Noise(vec2(beam/94.,.12*uTime))+.45*Noise(vec2(beam/28.,.19*uTime));
    c += vec3(.018,.1,.125)*rays*rays;
    vec2 q = p/42.;
    float crest = sin(q.x+.34*uTime+sin(q.y)) + sin(q.y-.45*uTime+sin(q.x));
    c += vec3(.02,.14,.15)*depth*(1.-smoothstep(.0,.21+blur,abs(crest)));

    // Slow rising points of light, with a bright core inside a soft halo.
    vec2 drift = p/76.+vec2(.055*sin(.7*uTime),.13*uTime);
    float h = Hash(floor(drift));
    vec2 uv = fract(drift)-.25-.5*vec2(h,fract(53.*h));
    float size = dot(uv,uv);
    float glow = .18*exp(-88.*size)+.8*(1.-smoothstep(.0001,.0018+.004*blur,size));
    vec3 plankton = mix(vec3(.19,1.,.84),vec3(.69,.42,1.),step(.72,h));
    c += plankton*glow*(.54+.46*sin(31.*h+uTime))*(1.-blur);
    return mix(c,TrenchSky(d),.6*blur);
}
