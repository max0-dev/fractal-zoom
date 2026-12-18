#include "App.hpp"

#include "GlUtil.hpp"
#include "Screenshot.hpp"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <cmath>
#include <cstdio>
#include <stdexcept>

App::App(const AppOptions& opts) : m_opts(opts)
{
    glfwSetErrorCallback([](int code, const char* msg) { std::fprintf(stderr, "GLFW %d: %s\n", code, msg); });
    if (!glfwInit()) throw std::runtime_error("glfwInit failed");
    // Compute shaders need OpenGL 4.3+, glClearTexImage 4.4+, DSA 4.5+.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
    m_window = glfwCreateWindow(m_opts.width, m_opts.height, "Fractal Zoom", nullptr, nullptr);
    if (!m_window) throw std::runtime_error("could not create an OpenGL 4.6 window");
    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
        throw std::runtime_error("failed to load OpenGL functions");
    std::printf("OpenGL %s on %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    gl::enableDebugOutput();

    glfwSetWindowUserPointer(m_window, this);
    glfwSetScrollCallback(m_window, [](GLFWwindow* w, double, double dy) {
        ImGui_ImplGlfw_ScrollCallback(w, 0, dy);
        if (!ImGui::GetIO().WantCaptureMouse) static_cast<App*>(glfwGetWindowUserPointer(w))->m_scrollAccum += dy;
    });

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    // install_callbacks=true chains to callbacks we set *before* this call (our scroll handler is
    // set above, but ImGui's own scroll callback would replace it, so we forward manually instead).
    ImGui_ImplGlfw_InitForOpenGL(m_window, false);
    glfwSetMouseButtonCallback(m_window, ImGui_ImplGlfw_MouseButtonCallback);
    glfwSetKeyCallback(m_window, ImGui_ImplGlfw_KeyCallback);
    glfwSetCharCallback(m_window, ImGui_ImplGlfw_CharCallback);
    glfwSetCursorPosCallback(m_window, ImGui_ImplGlfw_CursorPosCallback);
    glfwSetCursorEnterCallback(m_window, ImGui_ImplGlfw_CursorEnterCallback);
    glfwSetWindowFocusCallback(m_window, ImGui_ImplGlfw_WindowFocusCallback);
    ImGui_ImplOpenGL3_Init("#version 460");

    m_renderer.init();
}

App::~App()
{
    m_renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(m_window);
    glfwTerminate();
}

void App::cursorOffset(double& dx, double& dy) const
{
    double mx, my;
    int ww, wh;
    glfwGetCursorPos(m_window, &mx, &my);
    glfwGetWindowSize(m_window, &ww, &wh);
    double sx = ww ? double(m_fbW) / ww : 1.0, sy = wh ? double(m_fbH) / wh : 1.0; // HiDPI
    dx = mx * sx - 0.5 * m_fbW;
    dy = 0.5 * m_fbH - my * sy;
}

void App::handleInput()
{
    ImGuiIO& io = ImGui::GetIO();
    double cx, cy;
    cursorOffset(cx, cy);

    // Zoom about the cursor: keep the complex point under the cursor fixed.
    if (m_scrollAccum != 0.0) {
        double factor = std::pow(0.8, m_scrollAccum);
        m_view.centerX += cx * m_view.pixelSize * (1.0 - factor);
        m_view.centerY += cy * m_view.pixelSize * (1.0 - factor);
        m_view.pixelSize *= factor;
        m_scrollAccum = 0.0;
        m_dirty = true;
    }

    // Drag to pan.
    bool down = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (down && !m_dragging && !io.WantCaptureMouse) m_dragging = true;
    if (!down) m_dragging = false;
    if (m_dragging) {
        m_view.centerX -= (cx - m_lastX) * m_view.pixelSize;
        m_view.centerY -= (cy - m_lastY) * m_view.pixelSize;
        if (cx != m_lastX || cy != m_lastY) m_dirty = true;
    }
    m_lastX = cx;
    m_lastY = cy;
}

void App::drawUi()
{
    ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Fractal Zoom");
    ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
    ImGui::Text("Zoom: 10^%.2f", std::log10(3.0 / (m_view.pixelSize * m_fbH)));
    m_dirty |= ImGui::SliderInt("Max iterations", &m_view.maxIter, 10, 20000, "%d", ImGuiSliderFlags_Logarithmic);
    ImGui::SeparatorText("Colour");
    ImGui::SliderFloat("Density", &m_color.density, 0.01f, 20.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
    ImGui::SliderFloat("Offset", &m_color.offset, 0.0f, 1.0f);
    ImGui::Combo("Mapping", &m_color.mapping, "Linear\0Sqrt\0Log\0");
    ImGui::End();
}

void App::run()
{
    while (!glfwWindowShouldClose(m_window)) {
        glfwPollEvents();
        glfwGetFramebufferSize(m_window, &m_fbW, &m_fbH);
        if (m_fbW == 0 || m_fbH == 0) { glfwWaitEvents(); continue; } // minimised

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        handleInput();
        drawUi();

        m_renderer.resize(m_fbW, m_fbH);
        static int lastW = 0, lastH = 0;
        if (m_fbW != lastW || m_fbH != lastH) { m_dirty = true; lastW = m_fbW; lastH = m_fbH; }
        if (m_dirty) { m_renderer.compute(m_view); m_dirty = false; }

        glViewport(0, 0, m_fbW, m_fbH);
        m_renderer.display(m_color);

        // Screenshot of the fractal only (taken before the UI is drawn on top).
        bool key = glfwGetKey(m_window, GLFW_KEY_F12) == GLFW_PRESS;
        if (key && !m_screenshotKeyWasDown) saveScreenshot("fractal.png", m_fbW, m_fbH);
        m_screenshotKeyWasDown = key;
        if (!m_opts.screenshotPath.empty() && imageComplete()) {
            saveScreenshot(m_opts.screenshotPath, m_fbW, m_fbH);
            glfwSetWindowShouldClose(m_window, GLFW_TRUE);
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(m_window);
    }
}
