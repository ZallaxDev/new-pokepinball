MED vec3 FieldSand(float side) {
    return vec3(255,222,173)/255. + mix(vec3(.01,.025,.04),vec3(.0,-.12,-.12),smoothstep(15.,100.,side));
}

MED float FieldRays(vec2 d, float r, float aa) {
    MED float ring = 1. - smoothstep(.26-aa, .26+aa, abs(r-35.));
    MED float spoke = 0.;
    if (r > 32.) {
        // cos(16 * atan(d.y, d.x)) via 4 Chebyshev double-angle steps (even in y).
        float c = d.x / r;
        c = 2.0 * c * c - 1.0;
        c = 2.0 * c * c - 1.0;
        c = 2.0 * c * c - 1.0;
        c = 2.0 * c * c - 1.0;
        spoke = smoothstep(.93, .96, c);
    }
    return .042 * spoke + .20 * ring;
}

// Both playfields use the same enamel shell and backlit insert sheet.
vec3 FieldBall(vec2 d, float r, float aa, vec3 paint, vec3 ground) {
    // The two enamel shutters slide under the stationary metal collar.
    // Bits 5–6 carry the opening shown on the live playfield.
    if (r < 9.) {
        float stage = float((int(uDisplay.y) >> 5) & 3);
        float gap = stage < 2. ? .62 + 2.55*stage : 8.;
        float edge = abs(d.y) - gap;
        vec3 ink = vec3(.095,.16,.32);
        vec3 well = mix(vec3(.032,.052,.15),ink,smoothstep(-5.,6.,d.y));
        vec3 enamel = mix(vec3(1.),vec3(.62,.71,.93),smoothstep(3.9,5.9,length(d+vec2(1.,1.))));
        enamel = mix(vec3(.39,.50,.76),enamel,smoothstep(.35-aa,.85+aa,edge));
        // The bright arrows travel with the shutters. Their bevels disappear
        // under the collar as the two halves slide apart.
        float side = (abs(d.x) + edge - 4.65) * .7071;
        float mark = smoothstep(1.05-aa,1.05+aa,edge)
                   * (1.-smoothstep(4.35-aa,4.35+aa,edge));
        float groove = 1.-smoothstep(.38-aa,.38+aa,abs(side));
        vec3 arrow = mix(vec3(1.),enamel*.89,smoothstep(-aa,aa,side));
        arrow = mix(arrow,vec3(.27,.37,.60),groove);
        enamel = mix(enamel,arrow,mark);
        vec3 button = mix(well,enamel,smoothstep(-aa,aa,edge));
        float light = clamp(.5-.065*(d.x+d.y),0.,1.);
        vec3 collar = mix(vec3(.38,.48,.73),vec3(.96,.99,1.),light);
        collar += .18*(1.-smoothstep(.2,.8,abs(r-7.5)));
        button = mix(button,collar,smoothstep(6.25-aa,6.25+aa,r));
        return mix(button,ink,smoothstep(8.-aa,8.+aa,r));
    }
    // The destination panel is a separate decal over the lower shell.
    if (r < 33.) {
        vec3 shell = d.y < 0. ? vec3(.96,.14,.27) : vec3(.94,.97,1.);
        shell *= mix(vec3(1.),vec3(.80,.83,.94),smoothstep(25.,26.,length(d+vec2(4.,4.))));
        shell += .45 * (1.-smoothstep(.52-aa,.52+aa,abs(r-26.))) * smoothstep(8.,23.,-d.x-d.y);
        float border = min(min(29.-r,abs(d.y)-2.5),r-11.);
        vec3 logo = mix(vec3(.095,.16,.32),shell,smoothstep(-aa,aa,border));
        paint = mix(logo,ground,smoothstep(32.-aa,32.+aa,r));
    }

    return paint;
}

vec3 FieldInsert(int slot, vec2 uv, vec2 dx, vec2 dy, vec3 paint, inout vec3 emission) {
    if (slot >= 0) {
        int bits = int(uDisplay.y);
        int lit = (bits >> slot) & 1;
        int tile = slot < 2 ? slot : (slot == 3 ? 4 : 2 + ((bits >> 4) & 1));
        vec2 cell = vec2((tile%2)*2+lit,tile/2);
        vec2 size = vec2(slot == 2 ? 26. : 32.,32.);
        vec2 grid = vec2(textureSize(uFloorArt,0))/128.;
        vec2 pos = (cell + clamp(uv/size+.5,.01,.99))/grid;
        vec4 decal = textureGrad(uFloorArt,pos,dx/size/grid,dy/size/grid);
        paint = paint*(1.-decal.a) + decal.rgb;
        emission = decal.rgb * (.17 * float(lit) * uEmission);
    }
    return paint;
}

// The ground's fine marks (-.5 to .5 a channel) in one register while the field
// is worked out: three of them put the floor's program over 40 registers,
// where the Switch's GPU runs fewer pixels at once.
// 0, where there is no mark, comes back exactly 0.
uint PackMarks(vec3 c) {
    uvec3 u = uvec3(clamp(c,-.5,.5)*vec3(2046.,2046.,1022.)+vec3(1023.5,1023.5,511.5));
    return u.x | u.y << 11 | u.z << 22;
}
vec3 UnpackMarks(uint u) {
    return (vec3(u & 2047u,(u >> 11) & 2047u,u >> 22)-vec3(1023.,1023.,511.))/vec3(2046.,2046.,1022.);
}
// Board coordinates keep the enamel and the painted graphics locked together.
vec3 RubyField(vec2 p, vec3 paint, uint detail, inout vec3 emission) {
    vec2 d = p - vec2(120., 280.);
    float r = length(d);
    float aa = max(.16, .6 * fwidth(r));
    vec3 grass = vec3(140,222,148) / 255.;
    vec3 sand = vec3(255,222,173) / 255.;
    vec2 dx = dFdx(p), dy = dFdy(p);
    int slot = -1;
    vec2 uv = vec2(0.);
    // The four printed inserts occupy separate streamed tile regions.
    if (p.y > 201. && p.y < 292. && p.x > 86. && p.x < 185.) {
        if (p.y > 206. && p.y < 240. && abs(p.x-103.) < 16.4)
            { slot = 0; uv = p - vec2(103.,222.); }
        else if (p.y > 201. && p.y < 235. && abs(p.x-136.) < 16.4)
            { slot = 1; uv = p - vec2(136.,218.); }
        else if (p.y > 229. && p.y < 263. && abs(p.x-156.) < 13. && r > 33.)
            { slot = 2; uv = p - vec2(156.,246.); }
        else if (p.y > 256. && p.y < 292. && p.x > 153. && p.x < min(184.5, 465.-p.y))
            { slot = 3; uv = p - vec2(168.,273.); }
    }

    MED float green = 1. - smoothstep(.015, .105, distance(paint, grass));
    MED float warm = 1. - smoothstep(.015, .115, distance(paint, sand));
    bool vectors = TABLE_MODE == 10 && uLightsBox.z > 0.;
    bool inBand = slot >= 0 || (vectors && p.y > 158. && p.y < 334.);
    bool needApron = p.y > 326. && p.y < 424. && (green + warm > .0 || vectors);
    MED vec3 jade = vec3(0.);
    if (green > 0. || inBand || r < 33. || needApron) {
        jade = mix(vec3(.47,.90,.63), vec3(.19,.69,.58), smoothstep(36.,114.,r));
        jade += FieldRays(d, r, aa);
        paint += green * (jade-grass);
    }
    MED vec3 clay = vec3(0.);
    if (warm > 0. || inBand || needApron) {
        clay = FieldSand(abs(d.x));
        paint += warm * (clay-sand);
    }

    // Erase the original print under each insert. With vector lights the
    // adjacent arrows are separate layers too, so both sides of each sand
    // stripe can run uninterrupted through their footprints.
    if (inBand) {
        float x = 120. - abs(d.x);
        float y = p.y;
        vec2 pixel = abs(dx) + abs(dy);
        float width = max(.16,.55*max(pixel.x,pixel.y));
        float coverage = slot >= 0 ? 1. : 0.;
        float stripe = -100.;
        // Mirror the outer returns. Their inner and outer edges meet at
        // (90,330) and (150,330), just above the saver.
        if (y > 172.) {
            float t = y - 240.;
            float inner = 44. + t*(.126 + (t < 0. ? -.005 : .00428)*t);
            float outer = 90. + 1.32*(y-330.);
            stripe = min(inner-x,x-outer);
            float margin = min(inner+10.-x,x-max(6.,outer-12.));
            coverage = max(coverage,smoothstep(0.,6.,min(margin,y-172.)));
        }
        // Follow the curved coin lane and the narrower ray from the cave.
        if (p.x < 114. && y < 273.) {
            float t = y-155.;
            float coin = min(p.x-56.-.00285*t*t,68.+.00225*(t-10.)*(t-10.)-p.x);
            float hatch = min(p.x-76.-t*(.18+.00185*t),102.+.025*t-p.x);
            stripe = max(stripe,max(coin,hatch));
            float margin = min(min(p.x-52.,114.-p.x),min(y-158.,273.-y));
            coverage = max(coverage,smoothstep(0.,6.,margin));
        }
        // The CATCH ray tapers separately from the orange MART runway.
        float runway = -100.;
        if (p.x > 146. && y > 208. && y < 300.) {
            float t = 292.-y;
            float ray = min(p.x-154.-t*(.46+.00065*t),154.+.79*t-p.x);
            stripe = max(stripe,ray);
            runway = min(p.x-157.-.23*(243.-y),157.+1.26*(243.-y)-p.x);
            float margin = min(min(p.x-146.,208.-p.x),min(y-208.,300.-y));
            coverage = max(coverage,smoothstep(0.,7.,margin));
        }
        vec3 ground = mix(jade,clay,smoothstep(-width,width,stripe));
        ground = mix(ground,vec3(1.,.64,.03),smoothstep(-width,width,runway));
        paint = mix(paint,ground+UnpackMarks(detail),coverage);
    }

    // Join the two wedges with a single antialiased arc.
    if (needApron) {
        vec2 ad = p - vec2(120.,396.);
        float ar = length(ad);
        float apron = ar - 65.;
        // The vector pass replaces the lights and saver. Fill through the
        // old baked guide shadows, continuing the sand to the drain.
        if (vectors && p.y >= 331. && abs(d.x) < 98.) {
            float edge = max(.16,.55*length(abs(dx)+abs(dy)));
            vec3 bed = mix(clay,jade,smoothstep(-edge,edge,apron));
            float cover = smoothstep(331.,336.,p.y)*(1.-smoothstep(417.,424.,p.y));
            paint = mix(paint,bed+UnpackMarks(detail),cover);
        } else if (abs(apron) < 3.) {
            vec2 grad = ad / max(ar, 1e-4);
            float edge = max(.15, .55 * (abs(dot(grad, dx)) + abs(dot(grad, dy))));
            paint = mix(clay, jade, smoothstep(-edge,edge,apron));
        }
    }

    if (r < 33.) paint = FieldBall(d, r, aa, paint, jade);
    return FieldInsert(slot, uv, dx, dy, paint, emission);
}

// The original export bakes flat light into the shop's vertical walls.
MED vec3 RubyShopNormal(vec2 xy, float height, MED vec3 n) {
    if (height < 25.) return n;
    vec2 delta = xy - vec2(234.38,84.86);
    if (dot(delta, delta) > 1369.) return n;
    return normalize(vec3(delta, max(0.,height-83.)*1.54 + 5.));
}

MED vec3 RubyCabinet(vec2 p, MED vec3 paint) {
#ifndef TABLE_SOLID // (the plain white of unprinted hardware)
    // The title and the launch stripe are printed on the cabinet top.
    // Derivatives out here, where every pixel of a quad takes them; what is
    // made from them, within: most of the cabinet has no print.
    vec2 dx = dFdx(p), dy = dFdy(p);
    if (abs(vWorld.z-13.) < 1.6 && textureSize(uTex0,0).x > 2) {
        vec2 lip = p-vec2(0.,.4375*13.);
        float aa = max(.16,.55*length(abs(dx)+abs(dy)));
        vec3 white = vec3(.97,.99,1.);
        // The crown now lies entirely on the flat cap below the fold.
        float crown = abs(p.x-121.);
        if (crown < 50. && lip.y > 67. && lip.y < 86. && abs(vWorld.z-13.) < .05) {
            float gap = abs(lip.y-70.5-.0047*crown*crown);
            float mask = (1.-smoothstep(32.,50.,crown))*(1.-smoothstep(2.,3.,gap));
            vec3 line = mix(white,vec3(.97,.32,.45),smoothstep(1.15-aa,1.15+aa,gap));
            paint = mix(paint,line,mask);
        }
        // End both drain strokes on the same row before the apron seam.
        float drain = abs(p.x-120.);
        if (lip.y > 432. && lip.y < 448. && abs(drain-25.) < 5.) {
            float gap = max(abs(drain-25.)-1.15,lip.y-440.);
            vec3 line = mix(white,vec3(.97,.32,.45),smoothstep(-aa,aa,gap));
            paint = mix(paint,line,smoothstep(432.,436.,lip.y)*(1.-smoothstep(2.5,5.,abs(drain-25.))));
        }
        if (p.x < 16. && lip.y > 300. && lip.y < 431.) {
            vec2 title = vec2((lip.y-362.)/100.+.5, (420.+(8.35-p.x)*4.5)/448.);
            vec2 scale = vec2(1./100.,-4.5/448.);
            float ink = abs(lip.y-362.) < 50. ? textureGrad(uFloorArt,title,dx.yx*scale,dy.yx*scale).a : 0.;
            float mask = smoothstep(300.,314.,lip.y)*(1.-smoothstep(426.,431.,lip.y));
            mask *= 1.-smoothstep(14.,16.,p.x);
            paint = mix(paint,mix(vec3(.97,.32,.45),white,ink),mask);
        }
        if (p.x > 206. && lip.y > 108. && lip.y < 433.) {
            float t = max(198.-lip.y,0.);
            float edge = 253.4-t*t*(.0028+.000017*t);
            float slope = t*(.0056+.000051*t);
            float dist = abs(p.x-edge)*inversesqrt(1.+slope*slope);
            float mask = smoothstep(edge-10.,edge-5.,p.x)*smoothstep(108.,124.,lip.y);
            if (lip.y > 390.) {
                vec2 corner = vec2(p.x-241.2,lip.y-419.);
                vec2 q = vec2(abs(corner.x)-8.7,corner.y);
                float well = abs(length(max(q,0.))+min(max(q.x,q.y),0.)-3.5);
                float end = smoothstep(390.,401.,lip.y);
                dist = mix(dist,well,end);
                mask = mix(mask,smoothstep(223.,228.,p.x),end)*(1.-smoothstep(427.,433.,lip.y));
                if (p.x < 241.2 && lip.y < 416.)
                    dist = length(lip-vec2(229.,416.));
            }
            vec3 stripe = mix(white,vec3(.97,.32,.45),smoothstep(1.25-aa,1.25+aa,dist));
            paint = mix(paint,stripe,mask);
        }
    }
#endif
    if (vWorld.z > 25.) {
        vec2 delta = p - vec2(234.38,84.86);
        if (dot(delta, delta) < 1369.)
            return paint*vec3(1.38,1.37,1.21);
    }
    MED float red = smoothstep(.22,.47,paint.r-max(paint.g,paint.b));
    if (red > 0.0) {
        MED float streak = abs(fract((p.x+.54*p.y)*(1./83.))-.5);
        MED float sheen = .09*(1.-smoothstep(.08,.09,streak)) + .07*(1.-smoothstep(.01,.02,abs(streak-.12)));
        return paint + red * (vec3(.02,-.065,-.028) + sheen);
    }
    return paint;
}
