#include "Renderer.hpp"

#include "EmbeddedShaders.hpp"
#include "GlUtil.hpp"

void Renderer::init()
{
    m_iterProg = gl::makeProgram({{GL_COMPUTE_SHADER, kShader_iterate_comp}});
    m_displayProg = gl::makeProgram({{GL_VERTEX_SHADER, kShader_fullscreen_vert},
                                     {GL_FRAGMENT_SHADER, kShader_colorize_frag}});
    glCreateVertexArrays(1, &m_vao); // core profile requires a bound VAO even with no attributes
    glCreateBuffers(1, &m_orbitBuf);
}

void Renderer::shutdown()
{
    glDeleteProgram(m_iterProg);
    glDeleteProgram(m_displayProg);
    glDeleteTextures(1, &m_iterTex);
    glDeleteVertexArrays(1, &m_vao);
    glDeleteBuffers(1, &m_orbitBuf);
}

void Renderer::uploadOrbit(const std::vector<std::complex<double>>& orbit)
{
    // The GPU iterates in float, so the orbit is stored as float pairs (std430 vec2 array).
    std::vector<float> data;
    data.reserve(orbit.size() * 2);
    for (auto z : orbit) {
        data.push_back(float(z.real()));
        data.push_back(float(z.imag()));
    }
    glNamedBufferData(m_orbitBuf, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
    m_refLen = int(orbit.size());
}

void Renderer::resize(int width, int height)
{
    if (width == m_width && height == m_height) return;
    m_width = width;
    m_height = height;
    glDeleteTextures(1, &m_iterTex);
    // One 32-bit float per pixel: the smooth iteration count.
    glCreateTextures(GL_TEXTURE_2D, 1, &m_iterTex);
    glTextureStorage2D(m_iterTex, 1, GL_R32F, width, height);
    glTextureParameteri(m_iterTex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_iterTex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void Renderer::compute(const ComputeParams& p)
{
    if (m_refLen == 0) return;
    GLuint g = m_iterProg;
    glUseProgram(g);
    glProgramUniform1i(g, glGetUniformLocation(g, "uRefLen"), m_refLen);
    glProgramUniform2f(g, glGetUniformLocation(g, "uRefOffset"), p.refOffsetX, p.refOffsetY);
    glProgramUniform1f(g, glGetUniformLocation(g, "uPixelSizeM"), p.pixelSizeM);
    glProgramUniform1i(g, glGetUniformLocation(g, "uPixelSizeE"), p.pixelSizeE);
    glProgramUniform1i(g, glGetUniformLocation(g, "uMaxIter"), p.maxIter);
    glProgramUniform1f(g, glGetUniformLocation(g, "uBailout"), p.bailout);
    glProgramUniform1i(g, glGetUniformLocation(g, "uPower"), p.power);
    glProgramUniform1i(g, glGetUniformLocation(g, "uJulia"), p.julia ? 1 : 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_orbitBuf);
    glBindImageTexture(0, m_iterTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32F);
    glDispatchCompute((m_width + 7) / 8, (m_height + 7) / 8, 1);
    // Make the image writes visible to the texture fetches in the display pass.
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
}

void Renderer::display(const ColorParams& c)
{
    GLuint p = m_displayProg;
    glUseProgram(p);
    glProgramUniform3fv(p, glGetUniformLocation(p, "uPalA"), 1, c.a);
    glProgramUniform3fv(p, glGetUniformLocation(p, "uPalB"), 1, c.b);
    glProgramUniform3fv(p, glGetUniformLocation(p, "uPalC"), 1, c.c);
    glProgramUniform3fv(p, glGetUniformLocation(p, "uPalD"), 1, c.d);
    glProgramUniform1f(p, glGetUniformLocation(p, "uDensity"), c.density);
    glProgramUniform1f(p, glGetUniformLocation(p, "uOffset"), c.offset);
    glProgramUniform1i(p, glGetUniformLocation(p, "uMapping"), c.mapping);
    glProgramUniform3fv(p, glGetUniformLocation(p, "uInterior"), 1, c.interior);
    glBindTextureUnit(0, m_iterTex);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
