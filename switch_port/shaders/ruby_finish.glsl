vec3 FieldSand(float side) {
    return vec3(255,222,173)/255. + mix(vec3(.01,.025,.04),vec3(.0,-.12,-.12),smoothstep(15.,100.,side));
}

float FieldRays(vec2 d, float r, float aa) {
    float ring = 1. - smoothstep(.26-aa, .26+aa, abs(r-35.));
    float spoke = r > 32. ? smoothstep(.93, .96, cos(16.*atan(d.y, d.x))) : 0.;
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
        vec2 grid = vec2(4.,3.);
        vec2 pos = (cell + clamp(uv/size+.5,.01,.99))/grid;
        vec4 decal = textureGrad(uFloorArt,pos,dx/size/grid,dy/size/grid);
        paint = paint*(1.-decal.a) + decal.rgb;
        emission = decal.rgb * (.17 * float(lit) * uEmission);
    }
    return paint;
}

// Board coordinates keep the enamel and the painted graphics locked together.
vec3 RubyField(vec2 p, vec3 paint, inout vec3 emission) {
    vec2 d = p - vec2(120., 280.);
    float r = length(d);
    float aa = max(.16, .6 * fwidth(r));
    vec3 grass = vec3(140,222,148) / 255.;
    vec3 sand = vec3(255,222,173) / 255.;
    vec2 dx = dFdx(p), dy = dFdy(p);
    int slot = -1;
    vec2 uv = vec2(0.);
    // The four printed inserts occupy separate streamed tile regions.
    if (p.y > 206. && p.y < 240. && abs(p.x-103.) < 16.4)
        { slot = 0; uv = p - vec2(103.,222.); }
    else if (p.y > 201. && p.y < 235. && abs(p.x-136.) < 16.4)
        { slot = 1; uv = p - vec2(136.,218.); }
    else if (p.y > 229. && p.y < 263. && abs(p.x-156.) < 13. && r > 33.)
        { slot = 2; uv = p - vec2(156.,246.); }
    else if (p.y > 256. && p.y < 292. && p.x > 153. && p.x < min(184.5, 465.-p.y))
        { slot = 3; uv = p - vec2(168.,273.); }

    float green = 1. - smoothstep(.015, .105, distance(paint, grass));
    float warm = 1. - smoothstep(.015, .115, distance(paint, sand));
    vec3 jade = mix(vec3(.47,.90,.63), vec3(.19,.69,.58), smoothstep(36.,114.,r));
    jade += FieldRays(d, r, aa);
    paint += green * (jade-grass);
    vec3 clay = FieldSand(abs(d.x));
    paint += warm * (clay-sand);

    // Erase the original print under each insert. With vector lights the
    // adjacent arrows are separate layers too, so both sides of each sand
    // stripe can run uninterrupted through their footprints.
    bool vectors = TABLE_MODE == 10 && uLightsBox.z > 0.;
    if (slot >= 0 || (vectors && p.y > 158. && p.y < 334.)) {
        float x = 120. - abs(d.x);
        float y = p.y;
        vec2 pixel = abs(dx) + abs(dy);
        float width = max(.16,.55*max(pixel.x,pixel.y));
        float coverage = slot >= 0 ? 1. : 0.;
        float stripe = -100.;
        // Mirror the outer returns. Their inner and outer edges meet at
        // (90,330) and (150,330), just above the saver.
        if (y > 234.) {
            float t = y - 240.;
            float inner = 44. + t*(.126 + .00428*t);
            float outer = 90. + 1.32*(y-330.);
            stripe = min(inner-x,x-outer);
            float margin = min(inner+12.-x,x-max(23.,outer-12.));
            coverage = max(coverage,smoothstep(0.,6.,min(margin,y-234.)));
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
        paint = mix(paint,ground,coverage);
    }

    // A single antialiased arc joins the two wedges. Leave the lamps,
    // rollover counters and saver lettering on their live textures.
    float apron = length(p - vec2(120.,396.)) - 65.;
    float edge = max(.15, .55*fwidth(apron));
    if (p.y > 326. && p.y < 377. && abs(apron) < 3. && green+warm > .0) {
        paint = mix(clay, jade, smoothstep(-edge,edge,apron));
    }

    paint = FieldBall(d, r, aa, paint, jade);
    return FieldInsert(slot, uv, dx, dy, paint, emission);
}

// The original export bakes flat light into the shop's vertical walls.
vec3 RubyShopNormal(vec2 xy, float height, vec3 n) {
    vec2 delta = xy - vec2(234.38,84.86);
    if (height < 25. || length(delta) > 37.) return n;
    return normalize(vec3(delta, max(0.,height-83.)*1.54 + 5.));
}

vec3 RubyCabinet(vec2 p, vec3 paint) {
    if (vWorld.z > 25. && distance(p,vec2(234.38,84.86)) < 37.) {
        return paint*vec3(1.38,1.37,1.21);
    }
    float red = smoothstep(.22,.47,paint.r-max(paint.g,paint.b));
    float streak = abs(fract((p.x+.54*p.y)/83.)-.5);
    float sheen = .09*(1.-smoothstep(.08,.09,streak)) + .07*(1.-smoothstep(.01,.02,abs(streak-.12)));
    return paint + red * (vec3(.02,-.065,-.028) + sheen);
}
