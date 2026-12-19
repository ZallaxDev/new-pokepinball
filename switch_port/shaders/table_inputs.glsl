layout(binding = 0) uniform sampler2D uTex0;
layout(binding = 1) uniform sampler2D uTex1;
layout(binding = 2) uniform sampler2D uShape;
layout(binding = 3) uniform sampler2DShadow uShadowMap;
layout(binding = 4) uniform sampler2D uGlowMap;
layout(binding = 5) uniform sampler2D uAoMap;
layout(binding = 6) uniform sampler2D uFloorLive;
layout(binding = 7) uniform sampler2D uFloorArt;
layout(binding = 8) uniform sampler2D uLampBase;
// The redrawn lights (mode 10): which playfield pixel each point of their
// bands shows, the lights' art (premultiplied) and how much of it shines.
layout(binding = 9) uniform sampler2D uLightsRef;
layout(binding = 10) uniform sampler2D uLightsArt;
layout(binding = 11) uniform sampler2D uLightsLit;
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec4 vColour;
layout(location = 3) in vec3 vWorld;
layout(location = 4) in vec4 vLight;
layout(location = 0) out vec4 fragColour;
