#include "Renderer.hpp"

#include "EmbeddedShaders.hpp"
#include "GlUtil.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace {
constexpr float kNotComputed = -2.0f; // sentinel written into the work image before a job
}

void Renderer::init()
{
    m_displayProg = gl::makeProgram({{GL_VERTEX_SHADER, kShader_fullscreen_vert},
                                     {GL_FRAGMENT_SHADER, kShader_colorize_frag}});
    glCreateVertexArrays(1, &m_vao); // core profile requires a bound VAO even with no attributes
    glCreateBuffers(1, &m_orbitBuf);
    glCreateBuffers(1, &m_blaBuf);
    glCreateBuffers(1, &m_blaRadiusBuf);
}

void Renderer::shutdown()
{
    for (auto& [key, prog] : m_iterProgs) glDeleteProgram(prog);
    m_iterProgs.clear();
    glDeleteProgram(m_displayProg);
    for (Layer* l : {&m_front, &m_work}) {
        glDeleteTextures(1, &l->tex);
        glDeleteBuffers(1, &l->stats);
    }
    glDeleteVertexArrays(1, &m_vao);
    glDeleteBuffers(1, &m_orbitBuf);
    glDeleteBuffers(1, &m_blaBuf);
    glDeleteBuffers(1, &m_blaRadiusBuf);
}

void Renderer::uploadBla(const BlaTable& t)
{
    // Never upload an empty buffer: binding a zero-sized SSBO is an error.
    GpuBla dummy{};
    const void* data = t.entries.empty() ? static_cast<const void*>(&dummy) : t.entries.data();
    size_t bytes = std::max<size_t>(sizeof(GpuBla), t.entries.size() * sizeof(GpuBla));
    glNamedBufferData(m_blaBuf, GLsizeiptr(bytes), data, GL_STATIC_DRAW);
    float noRadius = -1e30f;
    glNamedBufferData(m_blaRadiusBuf, GLsizeiptr(std::max<size_t>(1, t.logR.size()) * sizeof(float)),
                      t.logR.empty() ? &noRadius : t.logR.data(), GL_STATIC_DRAW);
    m_blaOffset = t.levelOffset;
    m_blaCount = t.levelCount;
    m_blaOffset.resize(32, 0); // the shader declares fixed-size arrays of 32 levels
    m_blaCount.resize(32, 0);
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

GLuint Renderer::iterProgram(int power, bool bla)
{
    auto key = std::make_pair(power, bla);
    if (auto it = m_iterProgs.find(key); it != m_iterProgs.end()) return it->second;
    // Insert the specialisation constants right after the "#version" line.
    std::string src = kShader_iterate_comp;
    size_t eol = src.find('\n');
    src.insert(eol + 1, "#define POWER " + std::to_string(power) + "\n#define USE_BLA " + (bla ? "1" : "0") + "\n");
    GLuint prog = gl::makeProgram({{GL_COMPUTE_SHADER, src}});
    m_iterProgs.emplace(key, prog);
    return prog;
}

void Renderer::ensureLayer(Layer& l, int w, int h)
{
    if (!l.stats) {
        glCreateBuffers(1, &l.stats);
        glNamedBufferStorage(l.stats, sizeof(uint32_t), nullptr, GL_DYNAMIC_STORAGE_BIT);
    }
    if (l.tex && l.w == w && l.h == h) return;
    glDeleteTextures(1, &l.tex);
    // One 32-bit float per texel: the smooth iteration count (immutable storage => fixed size).
    glCreateTextures(GL_TEXTURE_2D, 1, &l.tex);
    glTextureStorage2D(l.tex, 1, GL_R32F, w, h);
    glTextureParameteri(l.tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(l.tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    l.w = w;
    l.h = h;
}

void Renderer::beginJob(int width, int height, const ComputeParams& params)
{
    // Per-tile cost estimates only carry over between similar jobs. If the kind of work changed
    // (BLA on/off, another power, many more iterations), distrust the estimate: slow start.
    const bool similar = params.useBla == m_job.useBla && params.power == m_job.power &&
                         params.julia == m_job.julia && params.maxIter <= 2 * m_job.maxIter;
    m_batchCap = similar ? 256 : 1;

    ensureLayer(m_work, width, height);
    glClearTexImage(m_work.tex, 0, GL_RED, GL_FLOAT, &kNotComputed);
    const uint32_t noMin = 0xFFFFFFFFu;
    glClearNamedBufferData(m_work.stats, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &noMin);
    m_job = params;

    // Smaller tiles when pixels are expensive, so a single dispatch never runs long enough to
    // stall the UI (or trip the driver's GPU hang detection).
    m_tileSize = params.maxIter <= 20000 ? 64 : params.maxIter <= 200000 ? 32 : 16;
    m_tiles.clear();
    for (int y = 0; y < height; y += m_tileSize)
        for (int x = 0; x < width; x += m_tileSize) m_tiles.push_back({x, y});
    // Centre first: that's where the user is looking (and usually where the zoom is heading).
    auto dist = [&](const Tile& t) {
        float dx = float(t.x + m_tileSize / 2) - 0.5f * float(width);
        float dy = float(t.y + m_tileSize / 2) - 0.5f * float(height);
        return dx * dx + dy * dy;
    };
    std::sort(m_tiles.begin(), m_tiles.end(), [&](const Tile& a, const Tile& b) { return dist(a) < dist(b); });
    m_nextTile = 0;
    m_jobMs = 0.0;
}

bool Renderer::runJob(double budgetMs)
{
    if (!jobActive() || m_refLen == 0) return false;

    const int levels = int(std::count_if(m_blaCount.begin(), m_blaCount.end(), [](int c) { return c > 0; })) + 1;
    const bool useBla = m_job.useBla && levels > 1;
    GLuint g = iterProgram(m_job.power, useBla);
    glUseProgram(g);
    glProgramUniform1i(g, glGetUniformLocation(g, "uRefLen"), m_refLen);
    glProgramUniform2f(g, glGetUniformLocation(g, "uRefOffset"), m_job.refOffsetX, m_job.refOffsetY);
    glProgramUniform1f(g, glGetUniformLocation(g, "uPixelSizeM"), m_job.texelSizeM);
    glProgramUniform1i(g, glGetUniformLocation(g, "uPixelSizeE"), m_job.texelSizeE);
    glProgramUniform1i(g, glGetUniformLocation(g, "uMaxIter"), m_job.maxIter);
    glProgramUniform1f(g, glGetUniformLocation(g, "uBailout"), m_job.bailout);
    glProgramUniform1i(g, glGetUniformLocation(g, "uJulia"), m_job.julia ? 1 : 0);
    if (useBla) {
        glProgramUniform1i(g, glGetUniformLocation(g, "uBlaLevels"), levels);
        glProgramUniform1iv(g, glGetUniformLocation(g, "uBlaOffset"), 32, m_blaOffset.data());
        glProgramUniform1iv(g, glGetUniformLocation(g, "uBlaCount"), 32, m_blaCount.data());
    }
    const GLint tileLoc = glGetUniformLocation(g, "uTileOrigin");
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_orbitBuf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_blaBuf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_blaRadiusBuf);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_work.stats);
    glBindImageTexture(0, m_work.tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32F);

    // Dispatch in batches sized from the measured cost per tile, then glFinish() to measure.
    // (glFinish stalls the CPU until the GPU is done; that's acceptable here because the
    // only other thing this thread does is draw the UI.)
    using clock = std::chrono::steady_clock;
    // Drain previously queued work (last frame's display pass and buffer swap) first, so the
    // timings below measure only our own dispatches.
    glFinish();
    const auto start = clock::now();
    double elapsed = 0.0;
    do {
        double remaining = budgetMs - elapsed;
        size_t batch = size_t(std::clamp(remaining / std::max(m_msPerTile, 1e-3), 1.0, 256.0));
        // After a change in the kind of work (see beginJob) the per-tile estimate may be far too
        // optimistic. Like TCP slow start, begin with a single tile and double the cap per
        // batch, so a wrong estimate costs at most one small batch.
        batch = std::min({batch, m_batchCap, m_tiles.size() - m_nextTile});
        m_batchCap = std::min<size_t>(m_batchCap * 2, 256);
        const auto t0 = clock::now();
        for (size_t i = 0; i < batch; ++i) {
            const Tile& t = m_tiles[m_nextTile++];
            glProgramUniform2i(g, tileLoc, t.x, t.y);
            glDispatchCompute(GLuint(m_tileSize / 8), GLuint(m_tileSize / 8), 1);
        }
        glFinish();
        const double ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
        m_msPerTile = 0.7 * m_msPerTile + 0.3 * (ms / double(batch));
        elapsed = std::chrono::duration<double, std::milli>(clock::now() - start).count();
    } while (jobActive() && elapsed < budgetMs);
    m_jobMs += elapsed;

    // Make the image and statistics writes visible to the display pass (and the readback).
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);

    if (jobActive()) return false;
    std::swap(m_front, m_work); // finished: the work image becomes the displayed one
    m_lastJobMs = m_jobMs;
    // 4-byte readback; the GPU is already idle (glFinish above), so this doesn't stall.
    uint32_t bits = 0;
    glGetNamedBufferSubData(m_front.stats, 0, sizeof(bits), &bits);
    float minIter;
    std::memcpy(&minIter, &bits, sizeof(minIter));
    m_frontMinIter = bits == 0xFFFFFFFFu ? -1.0f : minIter;
    return true;
}

void Renderer::display(const ColorParams& c, const LayerMap& front, const LayerMap& work)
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
    glProgramUniform1i(p, glGetUniformLocation(p, "uAutoRange"), c.autoRange ? 1 : 0);
    if (m_front.stats) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, m_front.stats);
    if (m_work.stats) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, m_work.stats);
    glProgramUniform3f(p, glGetUniformLocation(p, "uFrontMap"), front.a, front.bx, front.by);
    glProgramUniform3f(p, glGetUniformLocation(p, "uWorkMap"), work.a, work.bx, work.by);
    glProgramUniform1i(p, glGetUniformLocation(p, "uFrontValid"), m_front.tex ? 1 : 0);
    glProgramUniform1i(p, glGetUniformLocation(p, "uWorkValid"), jobActive() ? 1 : 0);
    glProgramUniform1i(p, glGetUniformLocation(p, "uFront"), 0);
    glProgramUniform1i(p, glGetUniformLocation(p, "uWork"), 1);
    glBindTextureUnit(0, m_front.tex);
    glBindTextureUnit(1, m_work.tex);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
