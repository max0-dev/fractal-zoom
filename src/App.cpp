#include "App.hpp"

#include "GlUtil.hpp"
#include "Screenshot.hpp"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {

constexpr double kLog2_10 = 3.321928094887362;

// 2^x for a large (possibly huge negative) real x, as a FloatExp.
FloatExp exp2fe(double x)
{
    double ip = std::floor(x);
    return FloatExp::make(std::exp2(x - ip), int64_t(ip));
}

} // namespace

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
    // We install our own scroll callback, so let ImGui skip installing its callbacks and
    // forward the rest by hand.
    ImGui_ImplGlfw_InitForOpenGL(m_window, false);
    glfwSetMouseButtonCallback(m_window, ImGui_ImplGlfw_MouseButtonCallback);
    glfwSetKeyCallback(m_window, ImGui_ImplGlfw_KeyCallback);
    glfwSetCharCallback(m_window, ImGui_ImplGlfw_CharCallback);
    glfwSetCursorPosCallback(m_window, ImGui_ImplGlfw_CursorPosCallback);
    glfwSetCursorEnterCallback(m_window, ImGui_ImplGlfw_CursorEnterCallback);
    glfwSetWindowFocusCallback(m_window, ImGui_ImplGlfw_WindowFocusCallback);
    ImGui_ImplOpenGL3_Init("#version 460");

    m_renderer.init();

    // Initial view from the command line.
    glfwGetFramebufferSize(m_window, &m_fbW, &m_fbH);
    m_view.pixelSize = exp2fe(std::log2(3.0 / std::max(m_fbH, 1)) - m_opts.depth * kLog2_10);
    m_view.center.setPrecision(requiredPrecision() + 64);
    if (!m_view.center.re.set(m_opts.centerRe) || !m_view.center.im.set(m_opts.centerIm))
        throw std::runtime_error("could not parse --center");
    m_params.maxIter = m_opts.maxIter;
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

mpfr_prec_t App::requiredPrecision() const
{
    // A pixel of size 2^-k needs about k bits just to be addressed; the extra bits absorb the
    // error amplification of the chaotic iteration.
    double bits = -m_view.pixelSize.log2abs() + 32.0;
    return std::max<mpfr_prec_t>(64, mpfr_prec_t(bits));
}

double App::zoomDepth() const
{
    return (std::log2(3.0 / std::max(m_fbH, 1)) - m_view.pixelSize.log2abs()) / kLog2_10;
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
    //   centre' = centre + cursor * pixelSize * (1 - factor)
    // The shift is a FloatExp added into the MPFR centre, so it works at any depth.
    if (m_scrollAccum != 0.0) {
        double factor = std::pow(0.8, m_scrollAccum);
        m_view.center.re.add(FloatExp(cx * (1.0 - factor)) * m_view.pixelSize);
        m_view.center.im.add(FloatExp(cy * (1.0 - factor)) * m_view.pixelSize);
        m_view.pixelSize = m_view.pixelSize * FloatExp(factor);
        m_scrollAccum = 0.0;
        m_dirty = true;
        // Grow the centre's precision as we go deeper (with headroom, so we rarely reallocate).
        if (m_view.center.precision() < requiredPrecision()) m_view.center.setPrecision(requiredPrecision() + 64);
    }

    // Drag to pan.
    bool down = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (down && !m_dragging && !io.WantCaptureMouse) m_dragging = true;
    if (!down) m_dragging = false;
    if (m_dragging && (cx != m_lastX || cy != m_lastY)) {
        m_view.center.re.add(FloatExp(m_lastX - cx) * m_view.pixelSize);
        m_view.center.im.add(FloatExp(m_lastY - cy) * m_view.pixelSize);
        m_dirty = true;
    }
    m_lastX = cx;
    m_lastY = cy;
}

bool App::refUsable() const
{
    // An orbit is usable for the current parameters if it was computed with them and is long
    // enough. A reference that escaped early is fine: pixels simply rebase when it runs out.
    return m_ref && m_ref->paramsVersion == m_paramsVersion &&
           (m_ref->escaped || m_ref->maxIter >= m_params.maxIter);
}

bool App::imageComplete() const { return refUsable() && !m_refPending && !m_dirty; }

void App::updateReference()
{
    // 1. Pick up a finished orbit from the worker thread.
    {
        std::lock_guard lock(m_refMutex);
        if (m_finishedRef) {
            if (m_finishedRef->paramsVersion == m_pendingVersion) m_refPending = false;
            if (m_finishedRef->paramsVersion == m_paramsVersion) {
                m_ref = std::move(m_finishedRef);
                std::printf("reference: %zu iterations%s, %ld bits\n", m_ref->z.size(),
                            m_ref->escaped ? " (escaped)" : "", long(m_ref->precision));
                m_renderer.uploadOrbit(m_ref->z);
                m_dirty = true;
            }
            m_finishedRef.reset();
        }
    }

    // 2. Decide whether we need a new one.
    const mpfr_prec_t required = requiredPrecision();
    bool need = !refUsable() || m_ref->precision < required;
    if (!need) {
        // Is the reference still reasonably close to the view? (offset measured in pixels)
        double ox = (diff(m_view.center.re, m_ref->point.re) / m_view.pixelSize).toDouble();
        double oy = (diff(m_view.center.im, m_ref->point.im) / m_view.pixelSize).toDouble();
        need = std::hypot(ox, oy) > 2.0 * std::max(m_fbW, m_fbH);
    }
    if (!need) return;
    if (m_refPending && m_pendingVersion == m_paramsVersion && m_pendingPrecision >= required) return; // on its way

    // 3. Submit: the reference point is the current view centre.
    const mpfr_prec_t prec = required + 64;
    BigComplex point = m_view.center;
    point.setPrecision(prec);
    FractalParams params = m_params;
    const uint64_t version = m_paramsVersion;
    m_refPending = true;
    m_pendingVersion = version;
    m_pendingPrecision = prec;
    m_worker.submit([this, point = std::move(point), params = std::move(params), prec,
                     version](const std::atomic<bool>& cancel) {
        auto orbit = std::make_unique<ReferenceOrbit>();
        if (!computeReferenceOrbit(point, params, prec, *orbit, cancel, m_refProgress)) return;
        orbit->paramsVersion = version;
        std::lock_guard lock(m_refMutex);
        m_finishedRef = std::move(orbit);
    });
}

void App::drawUi()
{
    ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Fractal Zoom");
    ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
    ImGui::Text("Zoom: 10^%.2f   precision: %ld bits", zoomDepth(), long(m_view.center.precision()));
    if (m_ref)
        ImGui::Text("Reference: %zu iterations%s", m_ref->z.size(), m_ref->escaped ? " (escaped)" : "");
    if (m_refPending) ImGui::Text("Computing reference... %d", m_refProgress.load());

    int maxIter = m_params.maxIter;
    if (ImGui::SliderInt("Max iterations", &maxIter, 10, 1000000, "%d", ImGuiSliderFlags_Logarithmic)) {
        m_params.maxIter = maxIter;
        m_dirty = true; // refUsable() decides whether the reference must be extended
    }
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
        updateReference();

        m_renderer.resize(m_fbW, m_fbH);
        static int lastW = 0, lastH = 0;
        if (m_fbW != lastW || m_fbH != lastH) { m_dirty = true; lastW = m_fbW; lastH = m_fbH; }
        if (m_dirty && refUsable()) {
            ComputeParams cp;
            cp.refOffsetX = float((diff(m_view.center.re, m_ref->point.re) / m_view.pixelSize).toDouble());
            cp.refOffsetY = float((diff(m_view.center.im, m_ref->point.im) / m_view.pixelSize).toDouble());
            cp.pixelSizeM = float(m_view.pixelSize.m);
            cp.pixelSizeE = int(std::clamp<int64_t>(m_view.pixelSize.e, INT32_MIN / 2, INT32_MAX / 2));
            cp.maxIter = m_params.maxIter;
            cp.bailout = float(m_params.bailout);
            m_renderer.compute(cp);
            m_dirty = false;
        }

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
