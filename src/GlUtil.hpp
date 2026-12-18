#pragma once
#include <glad/glad.h>

#include <initializer_list>
#include <string_view>
#include <utility>

namespace gl {

// Compile and link a program from (stage, source) pairs. Throws std::runtime_error with the
// driver's info log on failure.
GLuint makeProgram(std::initializer_list<std::pair<GLenum, std::string_view>> stages);

// Route GL_KHR_debug messages to stderr (errors and performance warnings only).
void enableDebugOutput();

} // namespace gl
