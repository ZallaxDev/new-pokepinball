#include "env_defs.glsl"
#include "littleroot.glsl"
// (Its depth is drawn already and not written again.)
layout(early_fragment_tests) in;
layout(binding = 0) uniform MED sampler2D uAtlas;
layout(binding = 1) uniform sampler2D uSun;
layout(binding = 2) uniform sampler2D uSunRange; // the lowest and highest of uSun around each cell
layout(location = 0) in vec2 vUv;
layout(location = 1) in MED vec3 vTint;
layout(location = 2) in vec4 vMap;
layout(location = 0) out MED vec4 fragColour;

float shade(vec3 p) {
    // Reuse a fully wooded 4x4 patch of the sun map beyond its bounds.
    vec2 projected = p.xy + p.z*vec2(.85,.55);
    if (any(greaterThan(abs(projected-vec2(10,-10)),vec2(23.8,35.8))))
        projected = vec2(-10,-10) + mod(projected,4.);
    vec2 uv = (projected + vec2(14,46))/vec2(48,72);
    // All in the sun or all in the shade: the nine reads would say the same.
    vec2 range = texture(uSunRange,uv).rg*4. - p.z;
    if (range.y <= .055) return 0.;
    if (range.x >= .15) return 1.;
    float cover = 0.;
    for (int j=-1; j<=1; ++j)
        for (int i=-1; i<=1; ++i) {
            float h = texture(uSun,uv+vec2(i,j)*vec2(.00085,.00057)).r*4.;
            cover += smoothstep(.055,.15,h-p.z);
        }
    return cover/9.;
}

void main() {
    vec2 uv = vMap.w > 3.5 ? vec2(.3125, 0.) + fract(vMap.xy * .5) * .0625 : vUv;
    MED vec4 texel = texture(uAtlas, uv);
    if (texel.a < .5) discard;
    vec3 p = vMap.xyz;
    MED float shadow = shade(p);
    MED float sky = clamp((vTint.r-.62)*(1./.38),0.,1.);
    // Broken sunlight in the same projection as the shadow map. Vary
    // the width and strength of the rays along their path through leaves.
    vec2 q = p.xy + p.z*vec2(.85,.55);
    float lane = dot(q,vec2(.55,-.85));
    MED float canopy = .62*sin(.83*lane + .55*sin(q.y*.48)) + .43*sin(1.94*lane+.21*q.y)
                 + .33*sin(q.x*1.3+.44*q.y) + .29*sin(4.35*lane-.22*q.x);
    MED float shaft = smoothstep(.02,1.28,canopy);
    MED float afternoon = smoothstep(-8.,12.,lane);
    MED float sun = sky*(1.-shadow);
    MED vec3 ambient = vec3(.54,.65,.82) - vTint.g*vec3(.16,.15,.12);
    MED vec3 direct = vec3(1.18,1.08,.88) + vec3(.22,.14,.045)*shaft + vec3(.12,.06,.015)*afternoon;
    MED vec3 light = mix(ambient,direct,sun);
    MED vec3 lit = texel.rgb*light;
    // Golden edges on high leaves, blue sky fill under the eaves.
    MED float leaf = smoothstep(.04,.20,texel.g-texel.r);
    lit += vec3(.23,.14,.025)*leaf*sun*smoothstep(.35,1.55,p.z);
    lit += vec3(.115,.082,.038)*shaft*(.36+.64*sun);
    // Keep the full north road readable and fade out beyond Oldale.
    vec2 outside = vec2(p.x-villageCentre.x,p.y-clamp(p.y,-32.,villageCentre.y));
    float distanceFromMap = length(outside);
    MED float mist = .26*smoothstep(4.,38.,-p.y) + .33*smoothstep(13.,52.,distanceFromMap);
    // Blend the outer rows into the distant canopy before their geometry ends.
    MED vec2 fringe = smoothstep(vec2(76.,53.), vec2(96.,63.), abs(p.xy-vec2(10,-10)));
    MED float fringeMax = max(fringe.x,fringe.y);
    if (fringeMax > 0.) {
        MED vec3 distant = texture(uAtlas,.5+fract(p.xy*.125)*.25).rgb * vec3(1.06,.96,.89);
        lit = mix(lit, distant, fringeMax);
    }
    MED vec3 woods = mix(lit,vec3(.54,.78,.85),mist);
    MED vec3 rgb = mix(woods,vec3(.44,.78,1.),smoothstep(54.,105.,distanceFromMap))*SCENE_SCALE;
    fragColour = vec4(rgb,1.);
}
