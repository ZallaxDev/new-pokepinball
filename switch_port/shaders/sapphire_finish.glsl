// The three bumpers share one recessed oval. A pair of enamel contacts
// marks the charger. The tide rings end at the foot of Pelipper's rock.
vec3 SapphireUpper(vec2 p, vec3 paint, float aa) {
    vec2 pool = (p-vec2(114.,148.))*vec2(.70,1.);
    float radius = length(pool);
    if (radius < 26.) {
        vec3 turf = mix(vec3(.12,.83,.41),vec3(.01,.61,.29),smoothstep(8.,23.,radius));
        turf = mix(turf,vec3(.42,1.,.61),1.-smoothstep(8.7-aa,8.7+aa,radius));
        turf += .19*(1.-smoothstep(.15,.15+aa,abs(radius-21.)));
        turf = mix(turf,vec3(.025,.25,.23),smoothstep(22.-aa,22.+aa,radius));
        paint = mix(turf,paint,smoothstep(24.-aa,24.+aa,radius));
    }
    vec2 water = (p-vec2(188.,184.))*vec2(.86,1.);
    float tide = length(water);
    if (tide < 28. && water.y > 0.) {
        float arc = abs(tide-21.);
        float foam = 1.-smoothstep(.4,.4+aa,min(arc,abs(tide-24.)));
        vec3 sea = mix(vec3(.08,.47,.94),vec3(.26,.86,1.),smoothstep(11.,25.,tide));
        sea += vec3(.54,.27,.12)*foam;
        paint = mix(paint,sea,smoothstep(0.,8.,water.y)*(1.-smoothstep(25.,27.,tide)));
    }
    // Parallel strokes outside the red and blue poles, below the live arc.
    vec2 pole = p.x < 73. ? vec2(59.,213.) : vec2(88.,195.);
    float contact = length(p-pole);
    if (contact < 14. && p.y > pole.y) {
        float line = min(abs(contact-9.),abs(contact-12.)+.3);
        vec3 ink = p.x < 73. ? vec3(.91,.13,.22) : vec3(.09,.34,.86);
        float stroke = 1.-smoothstep(.75-aa,.75+aa,line);
        paint = mix(paint,ink,stroke*smoothstep(0.,5.,p.y-pole.y));
    }
    return paint;
}

// A tapered stripe, measured perpendicular to its centre line.
float SandRay(vec2 p, vec2 tip, vec2 end, float halfWidth) {
    vec2 axis = end-tip;
    float t = dot(p-tip, axis) / dot(axis, axis);
    return min(t*halfWidth - length(p-tip-t*axis), (1.-t)*length(axis));
}

vec3 SapphireField(vec2 p, vec3 paint, vec3 detail, inout vec3 emission) {
    vec2 d = p - vec2(120.,280.);
    float r = length(d);
    vec2 dx = dFdx(p), dy = dFdy(p);
    float aa = max(.16, .6*fwidth(r));
    float side = abs(d.x);
    vec2 q = vec2(120.-side,p.y);
    vec3 clay = FieldSand(side);
    vec3 amber = mix(vec3(1.,.72,.44),vec3(.98,.48,.21),smoothstep(32.,134.,r));
    amber += FieldRays(d, r, aa);
    // Mirror the outer returns and the two narrow beams above the flippers.
    float ray = SandRay(q,vec2(72.,315.),vec2(3.,203.),14.);
    ray = max(ray,SandRay(q,vec2(73.,335.),vec2(20.,374.),9.));
    ray = max(ray,SandRay(p,vec2(75.,285.),vec2(41.,219.),6.));
    ray = max(ray,SandRay(p,vec2(99.,247.),vec2(57.,182.),8.));
    ray = max(ray,SandRay(p,vec2(132.,234.),vec2(156.,181.),9.));
    ray = max(ray,SandRay(p,vec2(159.,282.),vec2(220.,200.),12.));
    ray = max(ray,(p.y-311.-side)*.707);
    vec3 ground = mix(amber,clay,smoothstep(-aa,aa,ray)) + detail;

    // Clear the streamed artwork under the decals, stopping at the guides,
    // the animated centre button and the saver sign.
    float edge = min(q.x-7.,q.x-19.-.55*(q.y-269.));
    // Leave the live side gates exposed below the last progress arrows.
    edge = mix(edge,q.x-51.,smoothstep(300.,309.,q.y));

    float top = 205. - 35.*smoothstep(72.,103.,p.x) + 44.*smoothstep(147.,177.,p.x);
    float cover = smoothstep(0.,9.,min(min(edge,p.y-top),362.-p.y));
    if (r > 8.) {
        paint = mix(paint,ground,cover);
        emission *= 1.-cover;
    }
    if (p.y < 230.) paint = SapphireUpper(p,paint,aa);
    paint = FieldBall(d,r,aa,paint,ground);

    int slot = -1;
    vec2 uv = vec2(0.);
    if (abs(p.x-171.) < 16. && abs(p.y-265.) < 16.)
        { slot = 0; uv = p-vec2(171.,265.); }
    else if (abs(p.x-120.) < 16. && abs(p.y-196.) < 16.)
        { slot = 1; uv = p-vec2(120.,196.); }
    else if (abs(p.x-86.) < 13. && abs(p.y-229.) < 16.)
        { slot = 2; uv = p-vec2(86.,229.); }
    else if (abs(p.x-159.) < 16. && abs(p.y-237.) < 16.)
        { slot = 3; uv = p-vec2(159.,237.); }
    return FieldInsert(slot,uv,dx,dy,paint,emission);
}

// A continuous white pinstripe on the blue lip, in the cabinet's own plane.
float TrimSegment(vec2 p, vec2 a, vec2 b) {
    vec2 v = b-a;
    return length(p-a-v*clamp(dot(p-a,v)/dot(v,v),0.,1.));
}

vec3 SapphireCabinet(vec2 p, vec3 paint) {
    // Match the projected lip in blender/build_model.py (PROJECT * CABINET_HEIGHT).
    p.y -= .4375*13.;
    vec2 q = vec2(120.-abs(p.x-120.),p.y);
    float aa = max(.16,.55*length(fwidth(p)));
    if (abs(vWorld.z-13.) > 1.6 || p.y < 146. || p.y > 448. || p.x > 236.) return paint;
    float dist;
    if (p.y < 295.) {
        // The narrow shoulder beside the launch lane opens above the returns.
        float t = 295.-p.y;
        float slope = .89-.011*t;
        dist = abs(q.x-43.+t*(.89-.0055*t))*inversesqrt(1.+slope*slope);
    } else {
        vec2 elbow = vec2(43.,317.);
        dist = min(TrimSegment(q,vec2(43.,295.),elbow),TrimSegment(q,elbow,vec2(34.,317.)));
        vec2 turn = max(vec2(34.,334.)-q,vec2(0.));
        if (q.x < 34. && q.y >= 311. && q.y <= 402.) dist = min(dist,abs(length(turn)-17.));
        dist = min(dist,TrimSegment(q,vec2(17.,402.),vec2(17.,410.)));
        dist = min(dist,TrimSegment(q,vec2(17.,410.),vec2(40.,410.)));
        dist = min(dist,TrimSegment(q,vec2(40.,410.),vec2(40.,399.)));
        dist = min(dist,TrimSegment(q,vec2(40.,399.),vec2(95.,430.)));
        dist = min(dist,TrimSegment(q,vec2(95.,430.),vec2(95.,448.)));
    }
    vec3 blue = mix(vec3(.015,.39,.87),vec3(.04,.57,1.),smoothstep(2.,11.,dist));
    vec3 trim = mix(vec3(.97,.99,1.),blue,smoothstep(1.35-aa,1.35+aa,dist));
    float mask = smoothstep(146.,180.,p.y)*(1.-smoothstep(234.,236.,p.x));
    return mix(paint,trim,mask*(1.-smoothstep(5.,9.,dist)));
}
