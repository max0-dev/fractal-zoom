#pragma once
#include <glad/glad.h>

#include <complex>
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
};

// Everything the iteration shader needs for one image. All values are relative to the
// reference orbit, so they fit in floats regardless of zoom depth.
struct ComputeParams {
    float refOffsetX = 0, refOffsetY = 0; // (view centre - reference point) / pixel size
    float pixelSizeM = 0; // pixel size = pixelSizeM * 2^pixelSizeE (unbounded range)
    int pixelSizeE = 0;
    int maxIter = 1000;
    float bailout = 256.0f;
    int power = 2;
    bool julia = false;
};

class Renderer {
public:
    void init();
    void shutdown();
    void resize(int width, int height);
    void uploadOrbit(const std::vector<std::complex<double>>& orbit);
    void compute(const ComputeParams& params);
    void display(const ColorParams& color);

private:
    int m_width = 0, m_height = 0;
    GLuint m_iterProg = 0, m_displayProg = 0;
    GLuint m_iterTex = 0;
    GLuint m_orbitBuf = 0;
    int m_refLen = 0;
    GLuint m_vao = 0;
};
