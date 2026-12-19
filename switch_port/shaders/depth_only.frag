// The shadow map's casters without a cut-out: nothing but the depth is
// written there, so the fragments have no work (depth.frag's discard keeps
// the GPU from its depth-only path even where it is not taken).
void main() {
}
