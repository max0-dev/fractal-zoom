#pragma once
#include <glad/glad.h>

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

struct ViewParams {
    double centerX = -0.5, centerY = 0.0;
    double pixelSize = 3.0 / 800.0;
    int maxIter = 500;
    float bailout = 256.0f;
};

class Renderer {
public:
    void init();
    void shutdown();
    void resize(int width, int height);
    void compute(const ViewParams& view);
    void display(const ColorParams& color);

private:
    int m_width = 0, m_height = 0;
    GLuint m_iterProg = 0, m_displayProg = 0;
    GLuint m_iterTex = 0;
    GLuint m_vao = 0;
};
