vec3 PillarSky(vec3 d) {
    float sun = max(dot(d, normalize(vec3(-.72,-.62,.29))), 0.);
    vec3 sky = mix(vec3(.81,.69,.79), vec3(.12,.34,.64), smoothstep(0., .72, d.z));
    return sky + vec3(1.,.72,.34) * (pow(sun, 16.) * .5 + smoothstep(.996, .999, sun));
}

vec3 PillarGround(vec2 w, vec3 d, float blur) {
    vec2 p = w - vec2(128., 218.);
    float r = length(p);
    float aa = clamp(fwidth(r), 1., 6.);
    // Open sky beyond maximum possible parapet + depth + aa (472 + 73 + 6 = 551).
    if (r > 555.) {
        vec2 cloud = (p + d.xy * (470. / max(.14,-d.z)) + vec2(uTime * 28.,0.)) * (1. / 615.);
        MED float bank = Fbm(cloud);
        MED vec3 air = mix(vec3(.15,.31,.59), vec3(.51,.65,.82), smoothstep(.21,.56,bank));
        air = mix(air, vec3(.86,.82,.87), smoothstep(.45,.53,bank));
        return air + vec3(.13,.095,.044) * smoothstep(.54,.65,bank);
    }
    float patina = Noise(w * (1. / 40.));
    float damage = Noise(p * (1. / 115.));
    float rim = 472. - 39. * smoothstep(.60,.83,damage) - 10. * patina;
    float drop = r - rim;
    float depth = 14. + 59. * max(0., p.y / max(1.,r));
    MED float skyMix = smoothstep(depth-aa,depth+aa,drop);
    MED vec3 air = vec3(0.);
    if (skyMix > 0.) {
        vec2 cloud = (p + d.xy * (470. / max(.14,-d.z)) + vec2(uTime * 28.,0.)) * (1. / 615.);
        MED float bank = Fbm(cloud);
        air = mix(vec3(.15,.31,.59), vec3(.51,.65,.82), smoothstep(.21,.56,bank));
        air = mix(air, vec3(.86,.82,.87), smoothstep(.45,.53,bank));
        air += vec3(.13,.095,.044) * smoothstep(.54,.65,bank);
        if (skyMix >= 1.) return air;
    }
    // Radial blocks with offset courses, weathering and a worn gold inlay.
    float turn = atan(p.y,p.x) * (1. / 6.2831853) + .5;
    float course = floor(r * (1. / 82.));
    float sector = turn * 32. + .5 * mod(course, 2.);
    float joint = min(abs(fract(sector + .5) - .5) * r * .19635, abs(mod(r+41.,82.)-41.));
    MED float stone = Hash(vec2(mod(floor(sector),32.),course));
    MED vec3 top = mix(vec3(.12,.24,.31), vec3(.34,.55,.55), stone*.53 + patina*.47);
    top *= .58 + .42 * smoothstep(0., 2. + aa, joint);
    float ring = min(abs(r-334.),abs(r-407.));
    vec2 q = vec2((fract(turn * 16.)-.5)*145., r-370.);
    float diamond = abs(abs(q.x)*.59 + abs(q.y) - 21.);
    float trim = min(ring, diamond);
    MED vec3 brass = mix(vec3(.47,.32,.19), vec3(.96,.8,.42), patina);
    top = mix(top, brass, 1. - smoothstep(1.7, 2.2 + aa, trim));
    top += vec3(.13,.55,.48) * (1. - smoothstep(6., 10. + aa, length(q))) * (.8+.2*sin(uTime));
    MED vec3 wall = top * (.55 - .25 * smoothstep(0.,depth,drop));
    wall += vec3(.13,.21,.23) * (1. - smoothstep(1.,3.+aa,abs(drop-depth*.27)));
    top = mix(top + .14 * smoothstep(-8.,0.,drop), wall, smoothstep(-aa,aa,drop));
    return mix(top, air, skyMix);
}
