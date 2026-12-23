// Expanded silhouette outline (uMode 1, uAlphaRef == 0; below it, see-through).
#include "table_block.glsl"
layout(location = 0) out MED vec4 fragColour;
void main() {
    MED vec3 ink = vec3(.035, .066, .235) * uMaterial.rgb * SCENE_SCALE;
    fragColour = vec4(ink, 1.0 + uAlphaRef);
}
