#include "engine/gl.hpp"

#include "omsi/logger.hpp"

#include <cstring>

namespace feditor {
GlCaps caps;
void read_caps() {
    caps = {};
    const auto text = [](GLenum e) { const auto* s = reinterpret_cast<const char*>(glGetString(e)); return std::string(s ? s : ""); };
    const std::string v = text(GL_VERSION), x = text(GL_EXTENSIONS);
    const auto es = v.find("ES "); // (the first: some name their maker's own version after it)
    caps.es2 = es == std::string::npos || es + 3 >= v.size() || v[es + 3] < '3';
    const auto has = [&](const char* n) { return (x + " ").find(std::string(n) + " ") != std::string::npos; };
    if (caps.es2) caps.npot = has("GL_OES_texture_npot"), caps.wide_index = has("GL_OES_element_index_uint"), caps.etc1 = has("GL_OES_compressed_ETC1_RGB8_texture");
    if (has("GL_EXT_texture_filter_anisotropic")) glGetFloatv(0x84FF, &caps.aniso);
    (void)glGetError();
}

std::string shader_text(bool fragment, const std::string& defines, const char* body) {
    std::string s = caps.es2 ? "#version 100\n#define ES2\n#define texture texture2D\n" : "#version 300 es\n";
    s += defines;
    if (!fragment) s += caps.es2 ? "#define ATTR(n) attribute\n#define OUT varying\nprecision highp float;\n" : "#define ATTR(n) layout(location=n) in\n#define OUT out\nprecision highp float;\n";
    else if (caps.es2) s += "#ifdef GL_FRAGMENT_PRECISION_HIGH\n#define HP highp\n#else\n#define HP mediump\n#endif\n#define IN varying\n#define FRAG gl_FragColor\nprecision mediump float;\n";
    else s += "#define HP highp\n#define IN in\n#define FRAG frag\nprecision mediump float;\n";
    return s + body;
}
GLuint compile(const std::string& vs, const std::string& fs, std::string& error) {
    const auto one = [&](GLenum kind, const std::string& src) {
        const GLuint s = glCreateShader(kind);
        const char* p = src.c_str();
        glShaderSource(s, 1, &p, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[800]{};
            glGetShaderInfoLog(s, sizeof log, nullptr, log);
            error += log;
        }
        return s;
    };
    const GLuint v = one(GL_VERTEX_SHADER, vs), f = one(GL_FRAGMENT_SHADER, fs), p = glCreateProgram();
    glAttachShader(p, v), glAttachShader(p, f);
    if (caps.es2) {
        const char* const names[] = {"p", "uv", "n", "r0", "r1", "r2"};
        for (GLuint i = 0; i < 6; ++i) glBindAttribLocation(p, i, names[i]);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[800]{};
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        error += std::string("link: ") + log;
    }
    glDeleteShader(v), glDeleteShader(f);
    return p;
}

namespace {
void point(const Stream& s) {
    glBindBuffer(GL_ARRAY_BUFFER, s.vbo);
    for (int i = 0; i < s.n_attrs; ++i) {
        const auto& a = s.attrs[i];
        glEnableVertexAttribArray(a.at);
        glVertexAttribPointer(a.at, a.n, a.type, a.norm, s.stride, reinterpret_cast<void*>(a.off));
    }
}
} // namespace
void Stream::make(const Attr* a, int n, GLsizei st) {
    attrs = a, n_attrs = n, stride = st;
    glGenBuffers(1, &vbo);
    if (caps.es2) return;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    point(*this);
    glBindVertexArray(0);
}
void Stream::fill(const void* data, std::size_t bytes, GLenum use) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), data, use);
}
void Stream::bind() const {
    if (caps.es2) point(*this);
    else glBindVertexArray(vao);
}
void Stream::drop() {
    glDeleteBuffers(1, &vbo);
    if (!caps.es2) glDeleteVertexArrays(1, &vao);
    vao = vbo = 0;
}
} // namespace feditor
