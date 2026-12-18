#include "GlUtil.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace gl {

static GLuint compile(GLenum stage, std::string_view src)
{
    GLuint s = glCreateShader(stage);
    const char* ptr = src.data();
    GLint len = static_cast<GLint>(src.size());
    glShaderSource(s, 1, &ptr, &len);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint logLen = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &logLen);
        std::string log(static_cast<size_t>(logLen), '\0');
        glGetShaderInfoLog(s, logLen, nullptr, log.data());
        glDeleteShader(s);
        throw std::runtime_error("shader compile failed:\n" + log);
    }
    return s;
}

GLuint makeProgram(std::initializer_list<std::pair<GLenum, std::string_view>> stages)
{
    GLuint prog = glCreateProgram();
    std::vector<GLuint> shaders;
    for (auto& [stage, src] : stages) {
        GLuint s = compile(stage, src);
        glAttachShader(prog, s);
        shaders.push_back(s);
    }
    glLinkProgram(prog);
    for (GLuint s : shaders) glDeleteShader(s);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint logLen = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &logLen);
        std::string log(static_cast<size_t>(logLen), '\0');
        glGetProgramInfoLog(prog, logLen, nullptr, log.data());
        glDeleteProgram(prog);
        throw std::runtime_error("program link failed:\n" + log);
    }
    return prog;
}

void enableDebugOutput()
{
    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(
        [](GLenum, GLenum type, GLuint, GLenum severity, GLsizei, const GLchar* msg, const void*) {
            if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
            std::fprintf(stderr, "[GL %s] %s\n", type == GL_DEBUG_TYPE_ERROR ? "ERROR" : "info", msg);
        },
        nullptr);
}

} // namespace gl
