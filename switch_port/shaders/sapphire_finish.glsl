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

// A tapered stripe, measured perpendicular to its centre line (exact, zero sqrt/div).
float SandRayFast(vec2 p, vec2 tip, vec2 axisOverLen2, vec2 perpUnit, float axisLen, float halfWidth) {
    vec2 rel = p - tip;
    float t = dot(rel, axisOverLen2);
    return min(t * halfWidth - abs(dot(rel, perpUnit)), (1. - t) * axisLen);
}

// The multiplier is printed directly on the sand, beside BUMPER.
// Its background and digits share the inserts' premultiplied atlas.
vec3 SapphireMultiplier(vec2 p, vec2 dx, vec2 dy, vec3 paint) {
    vec2 grid = vec2(textureSize(uFloorArt,0));
    vec2 local = p-vec2(142.25,200.);
    if (abs(local.x) < 7.5 && abs(local.y) < 8.) {
        vec2 wedgeScale = vec2(8.5,8.);
        vec4 wedge = textureGrad(uFloorArt,(vec2(320.)+local*wedgeScale)/grid,
                                 dx*wedgeScale/grid,dy*wedgeScale/grid);
        paint = paint*(1.-wedge.a)+wedge.rgb;
        bool ones = local.x >= 1.8;
        int value = int(uDisplay.y) >> 7;
        int digit = ones ? value%10 : value/10;
        vec2 centre = vec2(400+24*(digit%5),288+64*(digit/5));
        vec2 delta = local-vec2(ones ? 3.65 : -.05,0.);
        vec2 scale = vec2(6.5,7.);
        vec2 pos = centre + delta*scale;
        vec4 number = textureGrad(uFloorArt,pos/grid,dx*scale/grid,dy*scale/grid);
        if (abs(delta.x) < 1.84 && abs(delta.y) < 3.5)
            paint = paint*(1.-number.a)+number.rgb;
    }
    return paint;
}

vec3 SapphireField(vec2 p, vec3 paint, vec3 detail, inout vec3 emission) {
    vec2 d = p - vec2(120.,280.);
    float r = length(d);
    vec2 dx = dFdx(p), dy = dFdy(p);
    float aa = max(.16, .6*fwidth(r));
    float side = abs(d.x);
    vec2 q = vec2(120.-side,p.y);

    // Carry the sand beneath the wire runs and both flipper guides.
    // The light overlay supplies the arrows, rollovers and saver afterwards.
    float top = 178. - 8.*smoothstep(72.,103.,p.x)
                + 32.*smoothstep(141.,167.,p.x)*(1.-smoothstep(193.,210.,p.x));
    // Continue the sand up the left return. The old horizontal blend
    // exposed the flat wire drawing underneath the raised tracks.
    top -= 74.*(1.-smoothstep(44.,87.,p.x));
    float edge = q.x - 6.;
    if (p.y > 283.) {
        // Leave the two live gate contacts just above the wells.
        float gate = smoothstep(293.,306.,p.y)*(1.-smoothstep(316.,331.,p.y));
        edge = q.x - mix(17.,51.,gate);
    }
    MED float cover = smoothstep(0.,6.,min(min(edge,p.y-top),424.-p.y));
    // Keep the channel floor separate from the sand and its rays.
    if (p.x > 229. && p.y > 151. && p.y < 426.) {
        float sideWall = smoothstep(4.,11.,abs(p.x-242.));
        return mix(vec3(1.,.68,.46),vec3(.85,.43,.22),sideWall);
    }
    MED vec3 ground = vec3(0.);
    if (cover > 0. || r < 33.) {
        MED vec3 clay = FieldSand(side);
        MED vec3 amber = mix(vec3(1.,.72,.44),vec3(.98,.48,.21),smoothstep(32.,134.,r));
        amber += FieldRays(d, r, aa);
        // Mirror the outer returns and the two narrow beams above the flippers.
        float ray = SandRayFast(q, vec2(72.,315.), vec2(-0.00398729,-0.00647212), vec2(0.85139721,-0.52452149), 131.548470, 14.);
        ray = max(ray, SandRayFast(q, vec2(73.,335.), vec2(-0.01224018,0.00900693), vec2(-0.59268053,-0.80543764), 65.802736, 9.));
        ray = max(ray, SandRayFast(p, vec2(75.,285.), vec2(-0.00616836,-0.01197388), vec2(0.88897456,-0.45795659), 74.242845, 6.));
        ray = max(ray, SandRayFast(p, vec2(99.,247.), vec2(-0.00701286,-0.01085323), vec2(0.83991667,-0.54271539), 77.388630, 8.));
        ray = max(ray, SandRayFast(p, vec2(132.,234.), vec2(0.00709010,-0.01565731), vec2(0.91095418,0.41250755), 58.180753, 9.));
        ray = max(ray, SandRayFast(p, vec2(159.,282.), vec2(0.00584011,-0.00785065), vec2(0.80234219,0.59686431), 102.200783, 12.));
        ray = max(ray, (p.y-311.-side)*.707);
        ground = mix(amber,clay,smoothstep(-aa,aa,ray)) + detail;
        if (r > 8. && cover > 0.) {
            paint = mix(paint,ground,cover);
            emission *= 1.-cover;
        }
    }
    if (p.y < 230.) paint = SapphireUpper(p,paint,aa);
    if (r < 33.) paint = FieldBall(d,r,aa,paint,ground);

    paint = SapphireMultiplier(p,dx,dy,paint);
    int slot = -1;
    vec2 uv = vec2(0.);
    // Split the overlapping CATCH and HATCH cells midway through their
    // transparent margins. HATCH used to erase the lower tip of CATCH.
    if (p.y > 180. && p.y < 281. && p.x > 73. && p.x < 187.) {
        if (abs(p.x-171.) < 16. && p.y >= 251. && p.y < 281.)
            { slot = 0; uv = p-vec2(171.,265.); }
        else if (abs(p.x-120.) < 16. && abs(p.y-196.) < 16.)
            { slot = 1; uv = p-vec2(120.,196.); }
        else if (abs(p.x-86.) < 13. && abs(p.y-229.) < 16.)
            { slot = 2; uv = p-vec2(86.,229.); }
        else if (abs(p.x-159.) < 16. && abs(p.y-237.) < 16.)
            { slot = 3; uv = p-vec2(159.,237.); }
    }
    return FieldInsert(slot,uv,dx,dy,paint,emission);
}

// Squared distance to a segment (avoid 6x sqrt in SapphireCabinet).
float TrimSegment2(vec2 p, vec2 a, vec2 b) {
    vec2 v = b-a;
    vec2 d = p-a-v*clamp(dot(p-a,v)/dot(v,v),0.,1.);
    return dot(d, d);
}

MED vec3 SapphireCabinet(vec2 p, MED vec3 paint) {
    // Match the projected lip in blender/build_model.py (PROJECT * CABINET_HEIGHT).
    p.y -= .4375*13.;
    vec2 fp = fwidth(p);
    vec2 title = vec2((p.y-362.)/100.+.5, (420.+(8.35-p.x)*4.5)/448.);
    vec2 tx = dFdx(title), ty = dFdy(title);
    // Follow the two lower folds of the backboard up to the header.
    float fold = max(0.,74.3125-p.y);
    float height = 13. + .9*min(fold,10.) + (15.49/13.)*max(0.,fold-10.);
    if (abs(vWorld.z-height) > 1.6 || p.y < 51. || p.y > 448. || p.x > 256.) return paint;
    float aa = max(.16,.55*length(fp));
    vec2 q = vec2(120.-abs(p.x-120.),p.y);
    float dist;
    if (p.y < 295.) {
        // The narrow shoulder beside the launch lane opens above the returns.
        // Each side reaches (43,295) from its own straightaway. The
        // right shoulder is narrower because it borders the launch lane.
        float t = p.y-195.;
        float rule = 4.5+t*t*(.00285+.00001*t);
        float slope = t*(.0057+.00003*t);
        if (p.x > 120.) {
            float u = max(0.,p.y-230.)/65.;
            float bend = max(160.-p.y,0.);
            rule = 12.+31.*u*u+.007*bend*bend;
            slope = (62./65.)*u-.014*bend;
        }
        dist = abs(q.x-rule)*inversesqrt(1.+slope*slope);
    } else {
        vec2 elbow = vec2(43.,317.);
        float d2 = min(TrimSegment2(q,vec2(43.,295.),elbow),TrimSegment2(q,elbow,vec2(34.,317.)));
        d2 = min(d2,TrimSegment2(q,vec2(17.,402.),vec2(17.,410.)));
        d2 = min(d2,TrimSegment2(q,vec2(17.,410.),vec2(44.,410.)));
        d2 = min(d2,TrimSegment2(q,vec2(44.,410.),vec2(44.,401.)));
        d2 = min(d2,TrimSegment2(q,vec2(44.,401.),vec2(95.,430.)));
        d2 = min(d2,TrimSegment2(q,vec2(95.,430.),vec2(95.,448.)));
        dist = sqrt(d2);
        if (q.x < 34. && q.y >= 311. && q.y <= 402.) {
            vec2 turn = max(vec2(34.,334.)-q,vec2(0.));
            dist = min(dist,abs(length(turn)-17.));
        }
    }
    dist = max(dist,p.y-440.+1.35);
    MED vec3 blue = mix(vec3(.015,.39,.87),vec3(.04,.57,1.),smoothstep(2.,11.,dist));
    MED vec3 trim = mix(vec3(.97,.99,1.),blue,smoothstep(1.35-aa,1.35+aa,dist));
    // The projected bitmap includes the old rails. Replace the entire
    // shoulder, including the space between the stripe and the lane.
    // Keep the printed badge, but remove the bitmap wires and their
    // stepped shadows from both the bend and the flat apron.
    vec3 fascia = mix(vec3(.015,.22,.74),vec3(.04,.57,1.),smoothstep(54.,152.,p.y));
    trim = mix(fascia,trim,smoothstep(96.,132.,p.y));
    float mask = smoothstep(51.,56.,p.y);
    if (p.x > 230. && p.y > 152. && p.y < 424.) trim = vec3(.04,.51,.97);
    if (p.x >= 0. && p.x < 15. && abs(p.y-362.) < 50.) {
        float ink = textureGrad(uFloorArt,title,tx,ty).a;
        trim = mix(trim,vec3(.97,.99,1.),ink);
    }
    return mix(paint,trim,mask);
}
