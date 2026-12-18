#pragma once
#include "Renderer.hpp"

struct GLFWwindow;

class App {
public:
    App();
    ~App();
    void run();

private:
    void handleInput();
    void drawUi();
    // Cursor position in framebuffer pixels relative to the screen centre, y pointing up.
    void cursorOffset(double& dx, double& dy) const;

    GLFWwindow* m_window = nullptr;
    Renderer m_renderer;
    ViewParams m_view;
    ColorParams m_color;
    bool m_dirty = true;        // view/fractal params changed => recompute
    bool m_dragging = false;
    double m_lastX = 0, m_lastY = 0;
    double m_scrollAccum = 0;
    int m_fbW = 0, m_fbH = 0;
};
