#pragma once
#include "BlaTable.hpp"

#include <glad/glad.h>

#include <complex>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Parameters for the colouring pass (cheap; changing them never triggers a recompute).
struct ColorParams {
    float a[3] = {0.5f, 0.5f, 0.5f};
    float b[3] = {0.5f, 0.5f, 0.5f};
    float c[3] = {1.0f, 1.0f, 1.0f};
    float d[3] = {0.0f, 0.10f, 0.20f};
    float density = 1.0f;
    float offset = 0.0f;
    int mapping = 1; // 0 linear, 1 sqrt, 2 log
    float interior[3] = {0.0f, 0.0f, 0.0f};
    bool autoRange = true; // colour relative to the image's smallest iteration count
};

// Everything the iteration shader needs for one image. All values are relative to the
// reference orbit, so they fit in floats regardless of zoom depth.
struct ComputeParams {
    float refOffsetX = 0, refOffsetY = 0; // (image centre - reference point) / texel size
    float texelSizeM = 0;                 // texel size = texelSizeM * 2^texelSizeE (unbounded range)
    int texelSizeE = 0;
    int maxIter = 1000;
    float bailout = 256.0f;
    int power = 2;
    bool julia = false;
    bool useBla = false; // only if the uploaded table is valid for this image
};

// Maps a screen pixel to texel coordinates of an image layer:  texel = a * fragCoord + b.
// Used to reproject an image computed for an older camera onto the current one.
struct LayerMap {
    float a = 1.0f, bx = 0.0f, by = 0.0f;
};

class Renderer {
public:
    void init();
    void shutdown();
    void uploadOrbit(const std::vector<std::complex<double>>& orbit);
    void uploadBla(const BlaTable& table);
    // Compile both shader variants for this power now, so switching between them later (e.g.
    // while a new BLA table is being built) doesn't stall a frame on shader compilation.
    void warmUp(int power) { iterProgram(power, true); iterProgram(power, false); }

    // Progressive rendering. A job computes a width x height image in tiles; runJob() dispatches
    // tiles until the time budget is used up and returns true when the job just finished (the
    // work image then becomes the front image).
    void beginJob(int width, int height, const ComputeParams& params);
    bool runJob(double budgetMs);
    bool jobActive() const { return m_nextTile < m_tiles.size(); }
    float jobProgress() const { return m_tiles.empty() ? 1.0f : float(m_nextTile) / float(m_tiles.size()); }
    double lastJobMs() const { return m_lastJobMs; } // GPU time of the last completed job

    bool frontValid() const { return m_front.tex != 0; }
    // Smallest escape iteration count in the front image (-1 if nothing escaped).
    float frontMinIter() const { return m_frontMinIter; }
    void display(const ColorParams& color, const LayerMap& front, const LayerMap& work);

private:
    struct Layer {
        GLuint tex = 0;
        GLuint stats = 0; // 4-byte SSBO: min iteration (float bits) written by the shader
        int w = 0, h = 0;
    };
    struct Tile {
        int x, y;
    };
    static void ensureLayer(Layer& l, int w, int h);
    GLuint iterProgram(int power, bool bla); // compiled on first use, then cached

    std::map<std::pair<int, bool>, GLuint> m_iterProgs; // specialised variants of iterate.comp
    GLuint m_displayProg = 0;
    GLuint m_orbitBuf = 0;
    int m_refLen = 0;
    GLuint m_blaBuf = 0, m_blaRadiusBuf = 0;
    std::vector<int32_t> m_blaOffset, m_blaCount;
    GLuint m_vao = 0;

    Layer m_front, m_work;
    ComputeParams m_job;
    std::vector<Tile> m_tiles;
    size_t m_nextTile = 0;
    int m_tileSize = 64;
    double m_msPerTile = 1.0; // running estimate, used to size dispatch batches
    size_t m_batchCap = 1;    // "slow start": a new job's cost may differ wildly from the last one
    double m_jobMs = 0.0, m_lastJobMs = 0.0;
    float m_frontMinIter = -1.0f;
};
