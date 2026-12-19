// Vertex masks: red for luminous parts, green for polished metal, blue selects the albedo treatment.
// The texture supplies albedo and the dark facial markings.
#include "table_block.glsl"
#include "table_inputs.glsl"
#include "toon.glsl"
// The model itself, lit (uMode 0).
vec4 Shaded(vec3 ink) {
    vec3 n = normalize(vNormal);
    vec3 view = normalize(uEye.xyz - vWorld);
    vec3 albedo = texture(uTex0, vUv).rgb;
    float bulb = vColour.r, metal = vColour.g;
    float gold = smoothstep(.025, .14, albedo.r - albedo.b);
    float eye = gold * (1.0 - max(bulb, metal));
    bool sideActor = vColour.b > .25 && vColour.b < .75;
    float luma = dot(albedo, vec3(.3, .59, .11));
    vec3 paint = max(vec3(0), mix(vec3(luma), albedo, 1.58));
    // Reinforce the facial markings when the whole face is only 20 pixels wide.
    paint = mix(paint, ink, (1.0 - smoothstep(.34, .58, luma)) * (1.0 - bulb) * (1.0 - vColour.b));
    paint *= mix(vec3(.84, 1.03, 1.09), vec3(1.0), gold);
    if (sideActor) {
        // Keep Sharpedo's low-luminance blue distinct from its outline.
        paint = max(vec3(0), mix(vec3(luma), albedo, 1.18));
        paint += vec3(.12, .17, .24) * smoothstep(.08, .42, albedo.b - albedo.r);
    }
    float leaf = smoothstep(.04, .20, albedo.g - max(albedo.r, albedo.b));
    paint = mix(paint, vec3(1.35, .91, .08), leaf * vColour.b * uEmission);
    float shadow = 1.0;
    if (uShadows != 0) {
        vec3 p = .5 * vLight.xyz / vLight.w + .5;
        shadow = texture(uShadowMap, vec3(p.xy, p.z - .0012));
    }
    vec3 key = normalize(uLightDir.xyz + .48 * view);
    vec3 shade = ToonShade(n, key, shadow);
    vec3 colour = paint * shade;
    float facing = max(dot(n, view), 0.0);
    float rim = (1.0 - smoothstep(.08, .55, facing)) * smoothstep(.0, .8, n.z);
    colour += vec3(.25, .48, .68) * rim;
    float spec = max(dot(n, normalize(key + view)), 0.0);
    colour += vec3(.86, .95, 1.0) * pow(spec, 38.0) * (.22 + .48 * eye + .35 * metal) * (sideActor ? .4 : 1.0) * shadow;
    colour = mix(colour, colour * vec3(1.18, .92, .48), metal);
    colour += bulb * vec3(1.0, .69, .08) * (.30 + .93 * uEmission);
    colour += vec3(.26, .18, .035) * uEmission * rim;
    // Keep Cyndaquil's flame bright even inside the cave's shadow.
    if (vColour.b > .94 && vColour.b < .98)
        colour = vec3(.98, .08 + .81 * smoothstep(.31, .87, albedo.g), .012);
    // A glossy pearl and a warm blush while the launcher is held down.
    if (vColour.b > .18 && vColour.b < .23) {
        colour = vec3(1.17, .67, .42) * shade + vec3(1.25, 1.16, 1.0) * pow(spec, 20.0);
    } else if (vColour.b > .11 && vColour.b < .16) {
        colour *= vec3(1.52, .78, .76);
    }
    // Bring the savers' fur closer to the saturated saver palette.
    if (vColour.b > .44 && vColour.b < .47) {
        float fur = smoothstep(.13, .29, albedo.g - albedo.b);
        colour = mix(colour, vec3(1.13, .91, .095) * (shade + .14), fur * .72);
    }
    // Warm bounce light on the shaded upper ramp.
    if (vColour.b > .78 && vColour.b < .90)
        colour = mix(colour, paint * vec3(1.18, 1.03, .76), .48);
    if (sideActor && vColour.b < .43) {
        // Keep Chikorita's pale green readable in the shadow of its leaf.
        colour = mix(colour, paint * vec3(.73, 1.12, .85), .48);
    }
    if (sideActor && vColour.b > .53) {
        float flash = smoothstep(.53, .66, vColour.b);
        colour = mix(colour, vec3(.16, .40, 1.0) + vec3(1.0, 1.0, .8) * (rim + spec * spec), flash);
    }
    if (vColour.a < .25) {
        colour = vColour.rgb * (shade * .78 + .24) + .08 * rim;
        if (vUv.x > .0) {
            // Light the chipped faces separately. Recesses stay cool until
            // Cyndaquil heats the seams, with the brightest core inside.
            vec3 face = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
            if (dot(face, view) < 0.0) face = -face;
            vec3 rock = normalize(mix(n, face, .68));
            float edge = 1.0 - smoothstep(.16, .54, facing);
            float top = smoothstep(-.4, .75, vUv.y);
            colour = vColour.rgb * ToonShade(rock, key, shadow) * (.87 + .36 * top);
            colour = mix(colour, ink, .54 * edge);
            float seam = max(edge, 1.0 - smoothstep(.46, .83, vUv.x));
            float heat = uEmission * (.26 + .74 * seam);
            colour = mix(colour, vec3(.91, .062, .008), smoothstep(.21, .46, heat));
            colour += vec3(.19, .48, .013) * smoothstep(.5, .96, heat);
        }
    } else if (vColour.a < .75) {
        vec2 p = vUv;
        float spot = min(length(p - vec2(.50, .38)) - .36, length(p - vec2(-.52, .48)) - .27);
        spot = min(spot, length(p - vec2(-.27, -.58)) - .34);
        vec3 shell = mix(vec3(1.05, .97, .68), vec3(.42, .79, .13), 1.0 - smoothstep(-.04, .04, spot));
        float crack = abs(p.x - .14 * sin(18.0 * p.y));
        shell *= 1.0 - .78 * (1.0 - smoothstep(.035, .09, crack)) * step(1.45 - p.y, uEmission * 2.5);
        colour = shell * (.29 + .79 * shade) + .36 * pow(spec, 32.0) + .09 * rim;
    }
    // The legendaries: all of one colour when hurt, and their white flash.
    float wash = floor(uGlow * .5) * .01;
    colour = mix(colour, vec3(dot(colour, vec3(.3, .59, .11))), wash);
    colour = mix(colour * uMaterial.rgb, vec3(1.15), uGlow - 200.0 * wash);
    return vec4(colour * SCENE_SCALE, 1.0);
}

void main() {
    vec3 ink = vec3(.035, .066, .235);
    // A bonus board's Pokémon dissolving (camouflage, phasing).
    if (uMode != 2 && uAlphaRef > 0.0
        && fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) < uAlphaRef)
        discard;
    // One write per branch, no early return (one lost its write under
    // deko3d, as in post_down.frag).
    if (uMode == 1) {
        fragColour = vec4(ink * uMaterial.rgb * SCENE_SCALE, 1.0);
    } else if (uMode == 2) {
        float contact = 1.0 - smoothstep(.02, 1.0, dot(vUv, vUv));
        fragColour = vec4(ink * SCENE_SCALE, .48 * contact);
    } else {
        fragColour = Shaded(ink);
    }
}
