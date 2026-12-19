#pragma once
// Minimal OpenGL 3.3 core loader (Windows / WGL): only the entry points the OpenGL backend uses.
// Every function is a pointer `gl::X` loaded by gl::load() after a context is current.
#include <cstddef>
#include <cstdint>

namespace omsi::gfx::gl {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLfloat = float;
using GLdouble = double;
using GLchar = char;
using GLubyte = unsigned char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

constexpr GLenum GL_FALSE = 0, GL_TRUE = 1;
constexpr GLenum GL_TRIANGLES = 0x0004, GL_LINES = 0x0001;
constexpr GLenum GL_UNSIGNED_BYTE = 0x1401, GL_UNSIGNED_INT = 0x1405, GL_FLOAT = 0x1406;
constexpr GLenum GL_DEPTH_BUFFER_BIT = 0x0100, GL_COLOR_BUFFER_BIT = 0x4000;
constexpr GLenum GL_DEPTH_TEST = 0x0B71, GL_CULL_FACE = 0x0B44, GL_BLEND = 0x0BE2, GL_SCISSOR_TEST = 0x0C11;
constexpr GLenum GL_POLYGON_OFFSET_FILL = 0x8037, GL_POLYGON_OFFSET_LINE = 0x2A02;
constexpr GLenum GL_FRAMEBUFFER_SRGB = 0x8DB9, GL_MULTISAMPLE = 0x809D;
constexpr GLenum GL_GREATER = 0x0204, GL_GEQUAL = 0x0206, GL_ALWAYS = 0x0207, GL_LESS = 0x0201;
constexpr GLenum GL_FRONT = 0x0404, GL_BACK = 0x0405, GL_FRONT_AND_BACK = 0x0408;
constexpr GLenum GL_CW = 0x0900, GL_CCW = 0x0901;
constexpr GLenum GL_LINE = 0x1B01, GL_FILL = 0x1B02;
constexpr GLenum GL_SRC_ALPHA = 0x0302, GL_ONE_MINUS_SRC_ALPHA = 0x0303, GL_ONE = 1, GL_ZERO = 0;
constexpr GLenum GL_ONE_MINUS_DST_COLOR = 0x0307;
constexpr GLenum GL_FUNC_ADD = 0x8006, GL_FUNC_REVERSE_SUBTRACT = 0x800B;
constexpr GLenum GL_TEXTURE_2D = 0x0DE1, GL_TEXTURE0 = 0x84C0;
constexpr GLenum GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803;
constexpr GLenum GL_TEXTURE_BASE_LEVEL = 0x813C, GL_TEXTURE_MAX_LEVEL = 0x813D;
constexpr GLenum GL_TEXTURE_MAX_ANISOTROPY = 0x84FE;
constexpr GLenum GL_LINEAR = 0x2601, GL_NEAREST = 0x2600, GL_LINEAR_MIPMAP_LINEAR = 0x2703;
constexpr GLenum GL_REPEAT = 0x2901, GL_CLAMP_TO_EDGE = 0x812F;
constexpr GLenum GL_RGBA = 0x1908, GL_RGBA8 = 0x8058, GL_RGB = 0x1907, GL_SRGB8_ALPHA8 = 0x8C43;
constexpr GLenum GL_COMPRESSED_RGBA_S3TC_DXT1_EXT = 0x83F1, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT = 0x83F2,
                 GL_COMPRESSED_RGBA_S3TC_DXT5_EXT = 0x83F3;
constexpr GLenum GL_COMPRESSED_RED_RGTC1 = 0x8DBB, GL_COMPRESSED_RG_RGTC2 = 0x8DBD;
constexpr GLenum GL_COMPRESSED_RGBA_BPTC_UNORM = 0x8E8C;
constexpr GLenum GL_UNPACK_ALIGNMENT = 0x0CF5, GL_PACK_ALIGNMENT = 0x0D05;
constexpr GLenum GL_ARRAY_BUFFER = 0x8892, GL_ELEMENT_ARRAY_BUFFER = 0x8893;
constexpr GLenum GL_STATIC_DRAW = 0x88E4, GL_DYNAMIC_DRAW = 0x88E8, GL_STREAM_DRAW = 0x88E0;
constexpr GLenum GL_VERTEX_SHADER = 0x8B31, GL_FRAGMENT_SHADER = 0x8B30;
constexpr GLenum GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_INFO_LOG_LENGTH = 0x8B84;
constexpr GLenum GL_VENDOR = 0x1F00, GL_RENDERER = 0x1F01, GL_VERSION = 0x1F02;
constexpr GLenum GL_LOWER_LEFT = 0x8CA1, GL_ZERO_TO_ONE = 0x935F;
constexpr GLenum GL_TIME_ELAPSED = 0x88BF, GL_QUERY_RESULT = 0x8866, GL_QUERY_RESULT_AVAILABLE = 0x8867;
constexpr GLenum GL_NUM_EXTENSIONS = 0x821D, GL_EXTENSIONS = 0x1F03;
constexpr GLenum GL_FRAMEBUFFER = 0x8D40, GL_READ_FRAMEBUFFER = 0x8CA8, GL_DRAW_FRAMEBUFFER = 0x8CA9;
constexpr GLenum GL_RENDERBUFFER = 0x8D41, GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_DEPTH_ATTACHMENT = 0x8D00;
constexpr GLenum GL_FRAMEBUFFER_COMPLETE = 0x8CD5, GL_DEPTH_COMPONENT32F = 0x8CAC, GL_DEPTH_COMPONENT24 = 0x81A6;
constexpr GLenum GL_DEPTH = 0x1801, GL_COLOR = 0x1800, GL_MAX_SAMPLES = 0x8D57;

#define OMSI_GL_FUNCS(X)                                                                                         \
    X(void, Clear, (GLbitfield))                                                                                 \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))                                                    \
    X(void, ClearDepth, (GLdouble))                                                                              \
    X(void, Enable, (GLenum))                                                                                    \
    X(void, Disable, (GLenum))                                                                                   \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))                                                          \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei))                                                           \
    X(void, DepthFunc, (GLenum))                                                                                 \
    X(void, DepthMask, (GLboolean))                                                                              \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                             \
    X(void, CullFace, (GLenum))                                                                                  \
    X(void, FrontFace, (GLenum))                                                                                 \
    X(void, BlendFunc, (GLenum, GLenum))                                                                         \
    X(void, PolygonMode, (GLenum, GLenum))                                                                       \
    X(void, PolygonOffset, (GLfloat, GLfloat))                                                                   \
    X(void, BindTexture, (GLenum, GLuint))                                                                       \
    X(void, GenTextures, (GLsizei, GLuint*))                                                                     \
    X(void, DeleteTextures, (GLsizei, const GLuint*))                                                            \
    X(void, TexParameteri, (GLenum, GLenum, GLint))                                                              \
    X(void, TexParameterf, (GLenum, GLenum, GLfloat))                                                            \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))            \
    X(void, PixelStorei, (GLenum, GLint))                                                                        \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))                                 \
    X(void, DrawElements, (GLenum, GLsizei, GLenum, const void*))                                                \
    X(void, DrawArrays, (GLenum, GLint, GLsizei))                                                                \
    X(void, GetIntegerv, (GLenum, GLint*))                                                                       \
    X(const GLubyte*, GetString, (GLenum))                                                                       \
    X(GLenum, GetError, ())                                                                                      \
    X(void, Finish, ())                                                                                          \
    X(void, Flush, ())                                                                                           \
    X(void, LineWidth, (GLfloat))

#define OMSI_GL_EXT_FUNCS(X)                                                                                     \
    X(void, GenBuffers, (GLsizei, GLuint*))                                                                      \
    X(void, DeleteBuffers, (GLsizei, const GLuint*))                                                             \
    X(void, BindBuffer, (GLenum, GLuint))                                                                        \
    X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum))                                               \
    X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*))                                          \
    X(void, GenVertexArrays, (GLsizei, GLuint*))                                                                 \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint*))                                                        \
    X(void, BindVertexArray, (GLuint))                                                                           \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))                       \
    X(void, EnableVertexAttribArray, (GLuint))                                                                   \
    X(GLuint, CreateShader, (GLenum))                                                                            \
    X(void, DeleteShader, (GLuint))                                                                              \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*))                                 \
    X(void, CompileShader, (GLuint))                                                                             \
    X(void, GetShaderiv, (GLuint, GLenum, GLint*))                                                               \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                              \
    X(GLuint, CreateProgram, ())                                                                                 \
    X(void, DeleteProgram, (GLuint))                                                                             \
    X(void, AttachShader, (GLuint, GLuint))                                                                      \
    X(void, BindAttribLocation, (GLuint, GLuint, const GLchar*))                                                 \
    X(void, LinkProgram, (GLuint))                                                                               \
    X(void, GetProgramiv, (GLuint, GLenum, GLint*))                                                              \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                             \
    X(void, UseProgram, (GLuint))                                                                                \
    X(GLint, GetUniformLocation, (GLuint, const GLchar*))                                                        \
    X(void, Uniform1i, (GLint, GLint))                                                                           \
    X(void, Uniform1f, (GLint, GLfloat))                                                                         \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat))                                                                \
    X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat))                                                       \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                                              \
    X(void, Uniform4fv, (GLint, GLsizei, const GLfloat*))                                                        \
    X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*))                                       \
    X(void, ActiveTexture, (GLenum))                                                                             \
    X(void, CompressedTexImage2D, (GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void*))        \
    X(void, GenerateMipmap, (GLenum))                                                                            \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum))                                                 \
    X(void, BlendEquation, (GLenum))                                                                             \
    X(void, GenQueries, (GLsizei, GLuint*))                                                                      \
    X(void, BeginQuery, (GLenum, GLuint))                                                                        \
    X(void, EndQuery, (GLenum))                                                                                  \
    X(void, GetQueryObjectiv, (GLuint, GLenum, GLint*))                                                          \
    X(void, GetQueryObjectui64v, (GLuint, GLenum, std::uint64_t*))                                               \
    X(const GLubyte*, GetStringi, (GLenum, GLuint))                                                              \
    X(void, GenFramebuffers, (GLsizei, GLuint*))                                                                 \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint*))                                                        \
    X(void, BindFramebuffer, (GLenum, GLuint))                                                                   \
    X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))                                           \
    X(void, GenRenderbuffers, (GLsizei, GLuint*))                                                                \
    X(void, DeleteRenderbuffers, (GLsizei, const GLuint*))                                                       \
    X(void, BindRenderbuffer, (GLenum, GLuint))                                                                  \
    X(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei))                                             \
    X(void, RenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))                         \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))       \
    X(GLenum, CheckFramebufferStatus, (GLenum))                                                                  \
    X(void, ClearBufferfv, (GLenum, GLint, const GLfloat*))

#define OMSI_GL_OPTIONAL_FUNCS(X) X(void, ClipControl, (GLenum, GLenum))

#define OMSI_GL_DECL(ret, name, args) using PFN_##name = ret(__stdcall*) args; extern PFN_##name name;
OMSI_GL_FUNCS(OMSI_GL_DECL)
OMSI_GL_EXT_FUNCS(OMSI_GL_DECL)
OMSI_GL_OPTIONAL_FUNCS(OMSI_GL_DECL)
#undef OMSI_GL_DECL

// Loads every pointer above (the context must be current). False when a required one is missing.
bool load(const char** missing = nullptr);
bool has_extension(const char* name);

} // namespace omsi::gfx::gl
