#include "gfx/gl/gl_api.hpp"

#include <windows.h>

#include <cstring>

namespace omsi::gfx::gl {

#define OMSI_GL_DEF(ret, name, args) PFN_##name name = nullptr;
OMSI_GL_FUNCS(OMSI_GL_DEF)
OMSI_GL_EXT_FUNCS(OMSI_GL_DEF)
OMSI_GL_OPTIONAL_FUNCS(OMSI_GL_DEF)
#undef OMSI_GL_DEF

namespace {
void* proc(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    // wglGetProcAddress returns 0/1/2/3/-1 for failures on some drivers, and nothing for GL 1.1 entry points
    const auto v = reinterpret_cast<std::intptr_t>(p);
    if (v == 0 || v == 1 || v == 2 || v == 3 || v == -1) {
        static HMODULE gl32 = LoadLibraryW(L"opengl32.dll");
        p = gl32 ? reinterpret_cast<void*>(GetProcAddress(gl32, name)) : nullptr;
    }
    return p;
}
} // namespace

bool load(const char** missing) {
    bool ok = true;
#define OMSI_GL_LOAD(ret, name, args)                                                                            \
    name = reinterpret_cast<PFN_##name>(proc("gl" #name));                                                       \
    if (!name && ok) {                                                                                           \
        ok = false;                                                                                              \
        if (missing) *missing = "gl" #name;                                                                      \
    }
    OMSI_GL_FUNCS(OMSI_GL_LOAD)
    OMSI_GL_EXT_FUNCS(OMSI_GL_LOAD)
#undef OMSI_GL_LOAD
    ClipControl = reinterpret_cast<PFN_ClipControl>(proc("glClipControl"));
    if (!ClipControl) ClipControl = reinterpret_cast<PFN_ClipControl>(proc("glClipControlARB"));
    return ok;
}

bool has_extension(const char* name) {
    if (!GetIntegerv || !GetStringi) return false;
    GLint n = 0;
    GetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; ++i) {
        const auto* e = reinterpret_cast<const char*>(GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (e && std::strcmp(e, name) == 0) return true;
    }
    return false;
}

} // namespace omsi::gfx::gl
