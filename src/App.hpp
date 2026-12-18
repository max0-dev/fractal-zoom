#pragma once
#include "Renderer.hpp"

#include <string>

struct GLFWwindow;

struct AppOptions {
    int width = 1280, height = 800;
    std::string screenshotPath; // non-empty: render until the image is complete, save it, exit
};

class App {
public:
    explicit App(const AppOptions& opts);
    ~App();
    void run();

private:
    void handleInput();
    void drawUi();
    // Cursor position in framebuffer pixels relative to the screen centre, y pointing up.
    void cursorOffset(double& dx, double& dy) const;
    bool imageComplete() const { return !m_dirty; }

    AppOptions m_opts;
    GLFWwindow* m_window = nullptr;
    bool m_screenshotKeyWasDown = false;
    Renderer m_renderer;
    ViewParams m_view;
    ColorParams m_color;
    bool m_dirty = true;        // view/fractal params changed => recompute
    bool m_dragging = false;
    double m_lastX = 0, m_lastY = 0;
    double m_scrollAccum = 0;
    int m_fbW = 0, m_fbH = 0;
};
