#pragma once
// What this phone's graphics card can do, and the few calls that differ between OpenGL ES 2 (phones of 2016 and before) and 3.
#include <GLES3/gl3.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace feditor {
struct GlCaps {
    bool es2 = false;       // no instances, no vertex arrays, no whole numbers, no ETC2
    bool npot = true;       // pictures whose sides are no powers of two may repeat
    bool wide_index = true; // more than 65535 vertices at once
    bool etc1 = false;
    float aniso = 1;
};
extern GlCaps caps;
void read_caps(); // with a context current

// in front of every shader: see shaders.hpp for the words it gives them
std::string shader_text(bool fragment, const std::string& defines, const char* body);
GLuint compile(const std::string& vs, const std::string& fs, std::string& error);

// Vertices of one kind with their buffer
struct Attr {
    GLuint at;
    GLint n;
    GLenum type;
    GLboolean norm;
    std::uintptr_t off;
};
struct Stream {
    GLuint vao = 0, vbo = 0;
    const Attr* attrs = nullptr;
    int n_attrs = 0;
    GLsizei stride = 0;
    void make(const Attr* a, int n, GLsizei stride);
    void fill(const void* data, std::size_t bytes, GLenum use = GL_STREAM_DRAW);
    void bind() const;
    void drop();
};
} // namespace feditor
