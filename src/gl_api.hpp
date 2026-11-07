#pragma once
// The OpenGL 3.3 core functions and constants the viewer uses, loaded at run time.
// No GLAD/GLEW, and no gl.h: on Windows it only covers OpenGL 1.1 anyway.
#include <cstddef>

#if defined(_WIN32)
#define GL_API_CALL __stdcall
#else
#define GL_API_CALL
#endif

namespace gl {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;

inline constexpr GLboolean GL_FALSE = 0;
inline constexpr GLenum GL_POINTS = 0x0000;
inline constexpr GLenum GL_LINES = 0x0001;
inline constexpr GLenum GL_TRIANGLES = 0x0004;
inline constexpr GLenum GL_ONE = 1;
inline constexpr GLenum GL_SRC_ALPHA = 0x0302;
inline constexpr GLenum GL_ONE_MINUS_SRC_ALPHA = 0x0303;
inline constexpr GLenum GL_DEPTH_TEST = 0x0B71;
inline constexpr GLenum GL_BLEND = 0x0BE2;
inline constexpr GLenum GL_UNPACK_ALIGNMENT = 0x0CF5;
inline constexpr GLenum GL_TEXTURE_2D = 0x0DE1;
inline constexpr GLenum GL_UNSIGNED_BYTE = 0x1401;
inline constexpr GLenum GL_FLOAT = 0x1406;
inline constexpr GLenum GL_RED = 0x1903;
inline constexpr GLint GL_LINEAR = 0x2601;
inline constexpr GLenum GL_TEXTURE_MAG_FILTER = 0x2800;
inline constexpr GLenum GL_TEXTURE_MIN_FILTER = 0x2801;
inline constexpr GLenum GL_TEXTURE_WRAP_S = 0x2802;
inline constexpr GLenum GL_TEXTURE_WRAP_T = 0x2803;
inline constexpr GLint GL_REPEAT = 0x2901;
inline constexpr GLenum GL_COLOR_BUFFER_BIT = 0x00004000;
inline constexpr GLenum GL_TEXTURE_3D = 0x806F;
inline constexpr GLenum GL_TEXTURE_WRAP_R = 0x8072;
inline constexpr GLint GL_CLAMP_TO_EDGE = 0x812F;
inline constexpr GLint GL_R8 = 0x8229;
inline constexpr GLint GL_R32F = 0x822E;
inline constexpr GLenum GL_TEXTURE0 = 0x84C0;
inline constexpr GLenum GL_PROGRAM_POINT_SIZE = 0x8642;
inline constexpr GLenum GL_ARRAY_BUFFER = 0x8892;
inline constexpr GLenum GL_STREAM_DRAW = 0x88E0;
inline constexpr GLenum GL_STATIC_DRAW = 0x88E4;
inline constexpr GLenum GL_FRAGMENT_SHADER = 0x8B30;
inline constexpr GLenum GL_VERTEX_SHADER = 0x8B31;
inline constexpr GLenum GL_COMPILE_STATUS = 0x8B81;
inline constexpr GLenum GL_LINK_STATUS = 0x8B82;

// Every function as (return type, name, parameters); declared and loaded from this list.
#define GL_API_FUNCTIONS(X)                                                                          \
    X(void, glViewport, GLint x, GLint y, GLsizei width, GLsizei height)                              \
    X(void, glClearColor, GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)                    \
    X(void, glClear, GLbitfield mask)                                                                \
    X(void, glEnable, GLenum capability)                                                             \
    X(void, glDisable, GLenum capability)                                                            \
    X(void, glBlendFunc, GLenum source, GLenum destination)                                          \
    X(void, glDrawArrays, GLenum mode, GLint first, GLsizei count)                                   \
    X(void, glPixelStorei, GLenum name, GLint value)                                                 \
    X(void, glGenTextures, GLsizei n, GLuint* textures)                                              \
    X(void, glDeleteTextures, GLsizei n, const GLuint* textures)                                     \
    X(void, glBindTexture, GLenum target, GLuint texture)                                            \
    X(void, glActiveTexture, GLenum unit)                                                            \
    X(void, glTexParameteri, GLenum target, GLenum name, GLint value)                                \
    X(void, glTexImage2D, GLenum target, GLint level, GLint internalFormat, GLsizei width,           \
      GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels)                   \
    X(void, glTexImage3D, GLenum target, GLint level, GLint internalFormat, GLsizei width,           \
      GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void* pixels)   \
    X(void, glTexSubImage3D, GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei width,   \
      GLsizei height, GLsizei depth, GLenum format, GLenum type, const void* pixels)                 \
    X(GLuint, glCreateShader, GLenum type)                                                           \
    X(void, glShaderSource, GLuint shader, GLsizei count, const GLchar* const* sources,              \
      const GLint* lengths)                                                                          \
    X(void, glCompileShader, GLuint shader)                                                          \
    X(void, glGetShaderiv, GLuint shader, GLenum name, GLint* value)                                 \
    X(void, glGetShaderInfoLog, GLuint shader, GLsizei size, GLsizei* length, GLchar* log)           \
    X(void, glDeleteShader, GLuint shader)                                                           \
    X(GLuint, glCreateProgram)                                                                       \
    X(void, glAttachShader, GLuint program, GLuint shader)                                           \
    X(void, glLinkProgram, GLuint program)                                                           \
    X(void, glGetProgramiv, GLuint program, GLenum name, GLint* value)                               \
    X(void, glGetProgramInfoLog, GLuint program, GLsizei size, GLsizei* length, GLchar* log)         \
    X(void, glDeleteProgram, GLuint program)                                                         \
    X(void, glUseProgram, GLuint program)                                                            \
    X(GLint, glGetUniformLocation, GLuint program, const GLchar* name)                                \
    X(void, glUniform1i, GLint location, GLint value)                                                \
    X(void, glUniform1f, GLint location, GLfloat value)                                              \
    X(void, glUniform3f, GLint location, GLfloat x, GLfloat y, GLfloat z)                            \
    X(void, glUniformMatrix4fv, GLint location, GLsizei count, GLboolean transpose,                  \
      const GLfloat* value)                                                                          \
    X(void, glGenVertexArrays, GLsizei n, GLuint* arrays)                                            \
    X(void, glDeleteVertexArrays, GLsizei n, const GLuint* arrays)                                   \
    X(void, glBindVertexArray, GLuint array)                                                         \
    X(void, glGenBuffers, GLsizei n, GLuint* buffers)                                                \
    X(void, glDeleteBuffers, GLsizei n, const GLuint* buffers)                                       \
    X(void, glBindBuffer, GLenum target, GLuint buffer)                                              \
    X(void, glBufferData, GLenum target, GLsizeiptr size, const void* data, GLenum usage)            \
    X(void, glEnableVertexAttribArray, GLuint index)                                                 \
    X(void, glVertexAttribPointer, GLuint index, GLint size, GLenum type, GLboolean normalized,      \
      GLsizei stride, const void* offset)

#define GL_API_DECLARE(type, name, ...) inline type(GL_API_CALL* name)(__VA_ARGS__) = nullptr;
GL_API_FUNCTIONS(GL_API_DECLARE)
#undef GL_API_DECLARE

// Fills in the functions above through getProcAddress, which is given their full names
// ("glViewport") and returns null for a function the driver lacks. Returns the name of
// the first missing function, or null when all of them are there.
const char* load(void* (*getProcAddress)(const char* name));

}  // namespace gl
