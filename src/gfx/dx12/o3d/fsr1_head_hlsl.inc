// The part of look_post.cpp's shaders that calls AMD's FSR 1 (third_party/fsr1, MIT): compiled after the passes there and
// AMD's two headers, with FSR1 defined. EASU enlarges the scene after its antialiasing, RCAS sharpens it inside Grade.
R"(
// k0.xy = the drawn part of the scene in pixels, k0.zw = its texture's size, k1.xy = the window's size
float2 EasuIn(float2 p) { return k5.x < 1.0 || k5.y < 1.0 ? min(p, k5.zw - 0.5 / k0.zw) : p; } // (what an earlier, larger picture left stays out)
AF4 FsrEasuRF(AF2 p) { return tA.GatherRed(sL, EasuIn(p)); }
AF4 FsrEasuGF(AF2 p) { return tA.GatherGreen(sL, EasuIn(p)); }
AF4 FsrEasuBF(AF2 p) { return tA.GatherBlue(sL, EasuIn(p)); }
AF4 FsrRcasLoadF(ASU2 p) { return tA.Load(int3(p, 0)); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
)"
