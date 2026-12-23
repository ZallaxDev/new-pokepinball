// The two lobes share one waterline in Ruby board coordinates. A soft
// union rounds the narrow waist without expanding the area under the lamps.
float PondDistance(vec2 p) {
    vec2 a = mat2(.974,-.226,.226,.974) * (p-vec2(148.5,149.5));
    vec2 b = p-vec2(145.,180.);
    float upper = (length(a/vec2(33.8,21.5))-1.)*25.;
    float lower = (length(b/vec2(24.6,19.7))-1.)*21.;
    float h = max(6.-abs(upper-lower),0.);
    return min(upper,lower)-h*h/24.;
}

vec3 RubyPond(vec2 p, vec3 base) {
    // Early-out outside the pond's padded bounding box (keeps fwidth quads intact at the bank).
    if (p.y < 120. || p.y > 208. || p.x < 100. || p.x > 195.) return base;
    float shore = PondDistance(p);
    float aa = max(.13,.55*fwidth(shore));
    if (shore > 4. || p.y < 124. || p.y > 204.) return base;
    // Cover the last few texels of the old blue outline at the bank.
    if (base.b > base.g + .05 && base.r < base.b)
        base = mix(vec3(.23,.66,.54),vec3(.39,.84,.62),smoothstep(127.,195.,p.y));
    if (shore > aa) return base;

    float t = uTime;
    vec2 q = p-vec2(146.,161.);
    vec2 warp = vec2(sin(.37*q.y+t),cos(.41*q.x-1.3*t));
    float wave = sin(.23*q.x+.46*q.y+t+.55*warp.x)
               + cos(.43*q.x-.32*q.y-.81*t+.7*warp.y);
    // Turquoise shelf, deeper blue centre and broken ribbons of light.
    float deep = smoothstep(2.,16.,-shore+wave);
    vec3 water = mix(vec3(.10,.86,.92),vec3(.05,.42,.86),deep);
    water += vec3(.02,.068,.054)*wave;
    float drift = sin(q.x*.16 + q.y*.08 + .58*t + warp.x*.45);
    float filament = abs(sin(q.y*.53 + drift + .27*warp.y - t*.43));
    float glint = (1.-smoothstep(.04,.32,filament))*smoothstep(.48,1.5,wave+drift);
    water += vec3(.50,.37,.19)*glint;
    float ledge = abs(shore+3.4+.22*wave);
    float edgeLight = .52+.25*drift+.16*wave;
    water += vec3(.48,.36,.19)*edgeLight*(1.-smoothstep(.24-aa,.24+aa,ledge));

    // Each ripple follows its own bumper, including moving and single layouts.
    for (int i=0; i<3; ++i) {
        vec4 wake = uPond[i];
        if (wake.z <= 0.) continue;
        vec2 delta = (p-wake.xy)*vec2(.90,1.4);
        float radius = length(delta+.27*warp);
        float phase = fract(.67*t+.33*float(i));
        float ring = abs(radius-7.-9.*phase);
        float crest = (1.-smoothstep(.34-aa,.34+aa,ring))*sin(3.14159*phase);
        float foam = 1.-smoothstep(.28-aa,.44+aa,abs(radius-7.5-2.*wake.w));
        float broken = smoothstep(-.45,.32,sin(delta.x*.47+warp.y)+delta.y*.14);
        water *= 1.-.23*wake.z*(1.-smoothstep(3.,9.,radius));
        float splash = 1.-smoothstep(.25,.85,abs(radius-11.-1.4*warp.x));
        splash *= smoothstep(.3,.87,cos(delta.x*1.7+delta.y*.8+t));
        float light = (.48*crest+foam*(.67+wake.w))*broken + splash*wake.w;
        water += wake.z*vec3(.75,.72,.44)*light;
    }
    vec3 bank = mix(vec3(.06,.14,.35),vec3(.06,.29,.53),smoothstep(-2.,-.8,shore));
    vec3 pool = mix(water,bank,smoothstep(-2.2-aa,-2.2+aa,shore));
    return mix(pool,base,smoothstep(-aa,aa,shore));
}
