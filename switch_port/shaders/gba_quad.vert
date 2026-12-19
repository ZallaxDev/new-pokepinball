// A full-target quad for the GBA decoders (their fragments use gl_FragCoord).
layout(location = 0) in vec2 aPos;
void main() { gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0); }
