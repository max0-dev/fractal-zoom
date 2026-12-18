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
    m_renderer.warmUp(2);

    // Initial view from the command line (or a --location string).
    glfwGetFramebufferSize(m_window, &m_fbW, &m_fbH);
    m_lastFbW = m_fbW;
    m_lastFbH = m_fbH;
    Location start;
    if (!m_opts.location.empty()) {
        auto parsed = Location::parse(m_opts.location);
        if (!parsed) throw std::runtime_error("could not parse --location");
        start = *parsed;
    } else {
        start.re = m_opts.centerRe;
        start.im = m_opts.centerIm;
        start.depth = m_opts.depth;
        start.maxIter = m_opts.maxIter;
        start.power = m_opts.power;
        start.julia = m_opts.julia;
        if (m_opts.julia) { start.juliaRe = m_opts.juliaRe; start.juliaIm = m_opts.juliaIm; }
    }
    if (!loadLocation(start)) throw std::runtime_error("could not parse the start location");
    m_useBla = !m_opts.noBla;
    if (m_opts.autoZoom > 0.0) { m_autoZoom = true; m_autoZoomRate = float(m_opts.autoZoom); }
}

bool App::loadLocation(const Location& loc)
{
    View view;
    view.pixelSize = exp2fe(std::log2(3.0 / std::max(m_fbH, 1)) - loc.depth * kLog2_10);
    const mpfr_prec_t prec = std::max<mpfr_prec_t>(64, mpfr_prec_t(-view.pixelSize.log2abs()) + 96);
    view.center = BigComplex(0.0, 0.0, prec);
    if (!view.center.re.set(loc.re) || !view.center.im.set(loc.im)) return false;
    BigComplex juliaC(0.0, 0.0, prec);
    if (loc.julia && (!juliaC.re.set(loc.juliaRe) || !juliaC.im.set(loc.juliaIm))) return false;

    m_view = std::move(view);
    m_params.julia = loc.julia;
    if (loc.julia) m_params.juliaC = std::move(juliaC);
    m_params.power = std::clamp(loc.power, 2, 8);
    m_renderer.warmUp(m_params.power);
    m_autoIter = loc.maxIter <= 0;
    m_params.maxIter = m_autoIter ? 1000 : loc.maxIter;
    m_otherPlaneViewValid = false;
    m_autoZoom = false;
    markParamsChanged();
    return true;
}

Location App::currentLocation() const
{
    Location loc;
    loc.re = m_view.center.re.toString();
    loc.im = m_view.center.im.toString();
    loc.depth = zoomDepth();
    loc.julia = m_params.julia;
    if (loc.julia) {
        loc.juliaRe = m_params.juliaC.re.toString();
        loc.juliaIm = m_params.juliaC.im.toString();
    }
    loc.power = m_params.power;
    loc.maxIter = m_autoIter ? 0 : m_params.maxIter;
    return loc;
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
        markViewChanged();
        // Grow the centre's precision as we go deeper (with headroom, so we rarely reallocate).
        if (m_view.center.precision() < requiredPrecision()) m_view.center.setPrecision(requiredPrecision() + 64);
    }

    // Auto zoom (Space): continuous zoom towards the screen centre; steer by dragging.
    bool space = glfwGetKey(m_window, GLFW_KEY_SPACE) == GLFW_PRESS && !io.WantCaptureKeyboard;
    if (space && !m_spaceWasDown) m_autoZoom = !m_autoZoom;
    m_spaceWasDown = space;
    if (m_autoZoom) {
        double now = glfwGetTime();
        double dt = std::min(now - m_lastFrameTime, 0.1);
        m_view.pixelSize = m_view.pixelSize * FloatExp(std::exp2(-m_autoZoomRate * dt));
        if (m_view.center.precision() < requiredPrecision()) m_view.center.setPrecision(requiredPrecision() + 64);
        markViewChanged();
    }
    if (m_cycleSpeed != 0.0f) {
        double dt = std::min(glfwGetTime() - m_lastFrameTime, 0.1);
        m_color.offset = float(std::fmod(m_color.offset + m_cycleSpeed * dt + 1.0, 1.0));
    }
    m_lastFrameTime = glfwGetTime();

    // Drag to pan.
    bool down = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (down && !m_dragging && !io.WantCaptureMouse) m_dragging = true;
    if (!down) m_dragging = false;
    if (m_dragging && (cx != m_lastX || cy != m_lastY)) {
        m_view.center.re.add(FloatExp(m_lastX - cx) * m_view.pixelSize);
        m_view.center.im.add(FloatExp(m_lastY - cy) * m_view.pixelSize);
        markViewChanged();
    }
    m_lastX = cx;
    m_lastY = cy;

    // R: reset view, H: hide UI.
    bool rDown = glfwGetKey(m_window, GLFW_KEY_R) == GLFW_PRESS && !io.WantCaptureKeyboard;
    if (rDown && !m_resetKeyWasDown) resetView();
    m_resetKeyWasDown = rDown;
    bool hDown = glfwGetKey(m_window, GLFW_KEY_H) == GLFW_PRESS && !io.WantCaptureKeyboard;
    if (hDown && !m_hideKeyWasDown) m_showUi = !m_showUi;
    m_hideKeyWasDown = hDown;

    // J: toggle Mandelbrot <-> Julia. Entering Julia takes c from the point under the cursor.
    bool jDown = glfwGetKey(m_window, GLFW_KEY_J) == GLFW_PRESS && !io.WantCaptureKeyboard;
    if (jDown && !m_juliaKeyWasDown) setJulia(!m_params.julia, true);
    m_juliaKeyWasDown = jDown;
}

BigComplex App::pointUnderCursor() const
{
    double cx, cy;
    cursorOffset(cx, cy);
    BigComplex p = m_view.center;
    p.re.add(FloatExp(cx) * m_view.pixelSize);
    p.im.add(FloatExp(cy) * m_view.pixelSize);
    return p;
}

void App::setJulia(bool julia, bool cFromCursor)
{
    if (julia == m_params.julia) return;
    if (julia && cFromCursor) m_params.juliaC = pointUnderCursor();
    // Each plane keeps its own camera so toggling back and forth doesn't lose your place.
    View current = m_view;
    if (m_otherPlaneViewValid) {
        m_view = m_otherPlaneView;
    } else {
        m_view = View{};
        m_view.center = BigComplex(julia ? 0.0 : -0.5, 0.0, 64);
        m_view.pixelSize = FloatExp(3.0 / std::max(m_fbH, 1));
    }
    m_otherPlaneView = std::move(current);
    m_otherPlaneViewValid = true;
    m_params.julia = julia;
    markParamsChanged();
}

bool App::refUsable() const
{
    // An orbit is usable for the current parameters if it was computed with them and is long
    // enough. A reference that escaped early is fine: pixels simply rebase when it runs out.
    return m_ref && m_ref->paramsVersion == m_paramsVersion &&
           (m_ref->escaped || m_ref->maxIter >= m_params.maxIter);
}

bool App::imageComplete() const
{
    return refUsable() && !m_refPending && !m_blaPending && !m_dirty && !m_renderer.jobActive() &&
           m_frontImgValid && m_frontImg.scale == 1.0f;
}

FloatExp App::currentDcMax() const
{
    if (!m_ref) return {};
    // Distance from the reference to the farthest screen corner, in pixels, times pixel size.
    double ox = (diff(m_view.center.re, m_ref->point.re) / m_view.pixelSize).toDouble();
    double oy = (diff(m_view.center.im, m_ref->point.im) / m_view.pixelSize).toDouble();
    double r = std::hypot(ox, oy) + 0.5 * std::hypot(double(m_fbW), double(m_fbH)) + 2.0;
    return FloatExp(r) * m_view.pixelSize;
}

bool App::blaUsable() const
{
    // A table built for a larger |dc| bound is still valid (just more conservative).
    return m_useBla && m_ref && m_blaSerial == m_refSerial &&
           (m_params.julia || !(m_bla.dcMax < currentDcMax()));
}

void App::updateBla()
{
    {
        std::lock_guard lock(m_refMutex);
        if (m_finishedBla) {
            m_blaPending = false;
            if (m_finishedBlaSerial == m_refSerial) {
                m_renderer.uploadBla(*m_finishedBla);
                m_bla = std::move(*m_finishedBla);
                m_bla.entries = {}; // free the CPU copies; the GPU has them
                m_bla.logR = {};
                m_blaSerial = m_finishedBlaSerial;
                m_dirty = true;
            }
            m_finishedBla.reset();
        }
    }
    if (!m_useBla || !refUsable() || m_blaPending) return;

    // Rebuild when the table belongs to an older orbit, is too small for the view (zoomed out),
    // or is much more conservative than necessary (zoomed in by 2^10 since it was built).
    const FloatExp dcMax = currentDcMax();
    bool need = m_blaSerial != m_refSerial;
    if (!need && !m_params.julia)
        need = m_bla.dcMax < dcMax || dcMax * FloatExp(1024.0) < m_bla.dcMax;
    if (!need) return;

    m_blaPending = true;
    std::shared_ptr<const ReferenceOrbit> ref = m_ref;
    const uint64_t serial = m_refSerial;
    const FloatExp bound = dcMax * FloatExp(2.0); // headroom so small pans don't force a rebuild
    const double eps = m_blaLog2Eps;
    m_blaWorker.submit([this, ref, serial, bound, eps](const std::atomic<bool>&) {
        auto table = std::make_unique<BlaTable>();
        buildBlaTable(ref->z, ref->power, ref->julia, bound, eps, *table);
        std::lock_guard lock(m_refMutex);
        m_finishedBla = std::move(table);
        m_finishedBlaSerial = serial;
    });
}

void App::markViewChanged()
{
    m_dirty = true;
    m_lastViewChange = glfwGetTime();
}

LayerMap App::layerMap(const ImageView& img) const
{
    // A screen pixel x (gl_FragCoord, pixel centre) is the complex point  C + (x - W/2) * ps.
    // In the layer that point has texel coordinate  (point - C_L) / t_L + w_L / 2, so
    //     texel = x * a + b,   a = ps / t_L,   b = -W/2 * a + (C - C_L) / t_L + w_L / 2.
    LayerMap m;
    m.a = float((m_view.pixelSize / img.texelSize).toDouble());
    m.bx = float(-0.5 * m_fbW * m.a + (diff(m_view.center.re, img.center.re) / img.texelSize).toDouble() + 0.5 * img.w);
    m.by = float(-0.5 * m_fbH * m.a + (diff(m_view.center.im, img.center.im) / img.texelSize).toDouble() + 0.5 * img.h);
    return m;
}

void App::startJob(float scale)
{
    // A job that is replaced before finishing at reduced resolution means the scale is too
    // ambitious for this GPU / location: back off.
    if (m_renderer.jobActive() && m_jobImg.scale < 1.0f && m_adaptiveScale)
        m_interactiveScale = std::max(0.1f, m_interactiveScale * 0.85f);

    m_jobImg.center = m_view.center;
    m_jobImg.w = std::max(1, int(std::lround(m_fbW * scale)));
    m_jobImg.h = std::max(1, int(std::lround(m_fbH * scale)));
    m_jobImg.scale = scale;
    m_jobImg.texelSize = m_view.pixelSize * FloatExp(double(m_fbW) / m_jobImg.w);

    ComputeParams cp;
    cp.refOffsetX = float((diff(m_view.center.re, m_ref->point.re) / m_jobImg.texelSize).toDouble());
    cp.refOffsetY = float((diff(m_view.center.im, m_ref->point.im) / m_jobImg.texelSize).toDouble());
    cp.texelSizeM = float(m_jobImg.texelSize.m);
    cp.texelSizeE = int(std::clamp<int64_t>(m_jobImg.texelSize.e, INT32_MIN / 2, INT32_MAX / 2));
    cp.maxIter = m_params.maxIter;
    cp.bailout = float(m_params.bailout);
    cp.power = m_params.power;
    cp.julia = m_params.julia;
    cp.useBla = blaUsable();
    m_renderer.beginJob(m_jobImg.w, m_jobImg.h, cp);
    m_dirty = false;
}

void App::renderStep()
{
    const bool interacting = glfwGetTime() - m_lastViewChange < 0.3;
    // Start a new job when the image is stale, or upgrade a low-res image once the user stops.
    const bool upgrade = !m_renderer.jobActive() && m_frontImgValid && m_frontImg.scale < 1.0f && !interacting;
    if ((m_dirty || upgrade) && refUsable()) startJob(interacting ? m_interactiveScale : 1.0f);

    if (!m_renderer.jobActive()) return;
    if (m_renderer.runJob(interacting ? m_budgetMs : 3.0 * m_budgetMs)) {
        m_frontImg = m_jobImg;
        m_frontImgValid = true;

        // Auto iterations: deep images need more iterations, and the smallest escape count tells
        // us roughly how many. Only ever raise, and by >= 1.5x, because raising may force the
        // reference orbit to be extended.
        // If nothing escaped at all we learn nothing from the image, so grow 4x (capped, because
        // a view can genuinely lie entirely inside the set).
        const float minIter = m_renderer.frontMinIter();
        if (m_autoIter) {
            double want = minIter >= 0.0f ? 2.0 * minIter + 1000.0
                                          : (m_params.maxIter < 1000000 ? 4.0 * m_params.maxIter : 0.0);
            if (want > m_params.maxIter) {
                want = std::max(want, 1.5 * m_params.maxIter);
                m_params.maxIter = int(std::min(std::ceil(want / 1000.0) * 1000.0, 50e6));
                m_dirty = true;
            }
        }
        if (m_jobImg.scale < 1.0f && m_adaptiveScale) {
            // Aim for a low-res job to finish within one frame's budget. Cost ~ pixels ~ scale^2.
            double ratio = std::sqrt(m_budgetMs / std::max(m_renderer.lastJobMs(), 0.1));
            float target = float(std::clamp(m_interactiveScale * ratio, 0.1, 1.0));
            m_interactiveScale += 0.5f * (target - m_interactiveScale);
        }
    }
}

void App::updateReference()
{
    // 1. Pick up a finished orbit from the worker thread.
    {
        std::lock_guard lock(m_refMutex);
        if (m_finishedRef) {
            if (m_finishedRef->paramsVersion == m_pendingVersion) m_refPending = false;
            if (m_finishedRef->paramsVersion == m_paramsVersion) {
                m_ref = std::move(m_finishedRef);
                ++m_refSerial;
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

namespace {

struct PalettePreset {
    const char* name;
    float a[3], b[3], c[3], d[3];
};
// Cosine palettes: col(t) = a + b cos(2 pi (c t + d)).
constexpr PalettePreset kPalettes[] = {
    {"Ocean & gold", {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.10f, 0.20f}},
    {"Rainbow", {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.33f, 0.67f}},
    {"Fire", {0.5f, 0.3f, 0.1f}, {0.5f, 0.4f, 0.2f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.10f, 0.20f}},
    {"Ice", {0.6f, 0.75f, 0.9f}, {0.4f, 0.3f, 0.2f}, {1.0f, 1.0f, 1.0f}, {0.5f, 0.5f, 0.5f}},
    {"Electric", {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {2.0f, 1.0f, 0.0f}, {0.5f, 0.20f, 0.25f}},
    {"Greyscale", {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}},
};

} // namespace

void App::drawUi()
{
    ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({380, 0}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Fractal Zoom");

    // --- Status -------------------------------------------------------------------------------
    ImGui::Text("%.0f FPS   zoom 10^%.2f   %ld bits", ImGui::GetIO().Framerate, zoomDepth(),
                long(m_view.center.precision()));
    if (m_ref)
        ImGui::Text("Reference: %zu iterations%s", m_ref->z.size(), m_ref->escaped ? " (escaped)" : "");
    if (m_refPending) ImGui::Text("Computing reference... %d", m_refProgress.load());
    if (m_renderer.jobActive())
        ImGui::ProgressBar(m_renderer.jobProgress(), {-1, 0}, m_jobImg.scale < 1.0f ? "preview" : "rendering");
    else
        ImGui::Text("Last image: %.0f ms at %.0f%% resolution", m_renderer.lastJobMs(), 100.0 * m_frontImg.scale);

    // --- Location -----------------------------------------------------------------------------
    if (ImGui::CollapsingHeader("Location", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto& locs = builtinLocations();
        if (ImGui::BeginCombo("Bookmarks", "Go to...")) {
            for (const Location& l : locs)
                if (ImGui::Selectable(l.name.c_str())) loadLocation(l);
            ImGui::EndCombo();
        }
        if (ImGui::Button("Copy location")) ImGui::SetClipboardText(currentLocation().toString().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Paste location")) {
            const char* clip = ImGui::GetClipboardText();
            auto loc = clip ? Location::parse(clip) : std::nullopt;
            m_status = loc && loadLocation(*loc) ? "Location loaded" : "Clipboard has no valid location";
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset (R)")) resetView();
        if (!m_status.empty()) ImGui::TextDisabled("%s", m_status.c_str());
        ImGui::Checkbox("Auto zoom (Space)", &m_autoZoom);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##rate", &m_autoZoomRate, -4.0f, 8.0f, "%.1f x2/s");
    }

    // --- Formula ------------------------------------------------------------------------------
    if (ImGui::CollapsingHeader("Formula  z -> z^p + c", ImGuiTreeNodeFlags_DefaultOpen)) {
        int plane = m_params.julia ? 1 : 0;
        if (ImGui::Combo("Plane", &plane, "Mandelbrot (pixel = c)\0Julia (pixel = z0)\0")) setJulia(plane == 1, false);
        if (ImGui::SliderInt("Power p", &m_params.power, 2, 8)) {
            m_renderer.warmUp(m_params.power);
            markParamsChanged();
        }
        if (m_params.julia) {
            double c[2] = {m_params.juliaC.re.toDouble(), m_params.juliaC.im.toDouble()};
            if (ImGui::DragScalarN("c", ImGuiDataType_Double, c, 2, 0.0005f, nullptr, nullptr, "%.6f")) {
                m_params.juliaC = BigComplex(c[0], c[1], 64);
                markParamsChanged();
            }
        } else {
            double z0[2] = {m_params.seedRe, m_params.seedIm};
            if (ImGui::DragScalarN("Seed z0", ImGuiDataType_Double, z0, 2, 0.002f, nullptr, nullptr, "%.4f")) {
                m_params.seedRe = z0[0];
                m_params.seedIm = z0[1];
                markParamsChanged();
            }
        }
        int maxIter = m_params.maxIter;
        if (ImGui::SliderInt("Max iterations", &maxIter, 10, 10000000, "%d", ImGuiSliderFlags_Logarithmic)) {
            m_params.maxIter = maxIter;
            m_autoIter = false; // the user takes over
            m_dirty = true;     // refUsable() decides whether the reference must be extended
        }
        ImGui::Checkbox("Auto max iterations", &m_autoIter);
        float bailout = float(m_params.bailout);
        if (ImGui::SliderFloat("Bailout", &bailout, 2.0f, 1e4f, "%.0f", ImGuiSliderFlags_Logarithmic)) {
            m_params.bailout = bailout;
            markParamsChanged();
        }
    }

    // --- Colour -------------------------------------------------------------------------------
    if (ImGui::CollapsingHeader("Colour", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginCombo("Palette", "Presets...")) {
            for (const PalettePreset& p : kPalettes) {
                if (ImGui::Selectable(p.name)) {
                    std::copy(p.a, p.a + 3, m_color.a);
                    std::copy(p.b, p.b + 3, m_color.b);
                    std::copy(p.c, p.c + 3, m_color.c);
                    std::copy(p.d, p.d + 3, m_color.d);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SliderFloat("Density", &m_color.density, 0.01f, 20.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Offset", &m_color.offset, 0.0f, 1.0f);
        ImGui::SliderFloat("Cycle speed", &m_cycleSpeed, -1.0f, 1.0f, "%.2f");
        ImGui::Combo("Mapping", &m_color.mapping, "Linear\0Sqrt\0Log\0");
        ImGui::Checkbox("Relative to image minimum", &m_color.autoRange);
        if (m_renderer.frontMinIter() >= 0.0f) {
            ImGui::SameLine();
            ImGui::TextDisabled("(min %.0f)", m_renderer.frontMinIter());
        }
        if (ImGui::TreeNode("Palette vectors  a + b cos(2pi(c t + d))")) {
            ImGui::ColorEdit3("a (bias)", m_color.a);
            ImGui::ColorEdit3("b (amplitude)", m_color.b);
            ImGui::DragFloat3("c (frequency)", m_color.c, 0.01f, 0.0f, 4.0f);
            ImGui::DragFloat3("d (phase)", m_color.d, 0.005f, 0.0f, 1.0f);
            ImGui::ColorEdit3("Interior", m_color.interior);
            ImGui::TreePop();
        }
    }

    // --- Performance --------------------------------------------------------------------------
    if (ImGui::CollapsingHeader("Performance")) {
        if (ImGui::Checkbox("Bilinear approximation (BLA)", &m_useBla)) m_dirty = true;
        if (ImGui::SliderFloat("BLA log2(epsilon)", &m_blaLog2Eps, -40.0f, -10.0f, "%.0f")) m_blaSerial = 0;
        ImGui::TextDisabled(blaUsable() ? "BLA table: active" : (m_blaPending ? "BLA table: building" : "BLA table: off"));
        ImGui::Checkbox("Adaptive preview resolution", &m_adaptiveScale);
        ImGui::SliderFloat("Preview resolution", &m_interactiveScale, 0.1f, 1.0f, "%.2f");
        ImGui::SliderFloat("GPU budget / frame (ms)", &m_budgetMs, 4.0f, 50.0f, "%.0f");
    }

    // --- Help ---------------------------------------------------------------------------------
    if (ImGui::CollapsingHeader("Controls")) {
        ImGui::BulletText("Scroll: zoom about the cursor");
        ImGui::BulletText("Left drag: pan");
        ImGui::BulletText("Space: auto zoom towards the centre");
        ImGui::BulletText("J: toggle Julia set (c = point under cursor)");
        ImGui::BulletText("R: reset view   F12: screenshot   H: hide UI");
    }
    ImGui::End();
}

void App::resetView()
{
    Location l;
    if (m_params.julia) {
        l.re = "0";
        l.julia = true;
        l.juliaRe = m_params.juliaC.re.toString();
        l.juliaIm = m_params.juliaC.im.toString();
    }
    l.power = m_params.power;
    loadLocation(l);
}

void App::run()
{
    // Frame-time statistics for --frames (benchmark mode).
    int frame = 0;
    double statStart = glfwGetTime(), worst = 0.0, prev = statStart, total = 0.0;
    int statFrames = 0;
    m_lastFrameTime = glfwGetTime();

    while (!glfwWindowShouldClose(m_window)) {
        if (m_opts.frames > 0) {
            double now = glfwGetTime(), dt = now - prev;
            prev = now;
            if (frame > 0) { worst = std::max(worst, dt); total += dt; ++statFrames; }
            if (now - statStart >= 1.0) {
                std::printf("depth 10^%-8.2f %5.1f fps (worst frame %5.1f ms)  preview %.2f (last job %.1f ms)  ref %s\n",
                            zoomDepth(), statFrames / (now - statStart), worst * 1e3, m_interactiveScale,
                            m_renderer.lastJobMs(), m_refPending ? "computing" : "ok");
                statStart = now;
                statFrames = 0;
                worst = 0.0;
            }
            if (++frame > m_opts.frames) {
                std::printf("average %.2f ms/frame over %d frames, final depth 10^%.2f\n", 1e3 * total / (frame - 2),
                            frame - 2, zoomDepth());
                break;
            }
        }
        glfwPollEvents();
        glfwGetFramebufferSize(m_window, &m_fbW, &m_fbH);
        if (m_fbW == 0 || m_fbH == 0) { glfwWaitEvents(); continue; } // minimised

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        handleInput();
        if (m_showUi) drawUi();
        updateReference();
        updateBla();

        if (m_fbW != m_lastFbW || m_fbH != m_lastFbH) {
            // Keep the visible height of the plane constant when the window is resized (tiling
            // window managers resize new windows right after they open).
            if (m_lastFbH > 0) m_view.pixelSize = m_view.pixelSize * FloatExp(double(m_lastFbH) / m_fbH);
            markViewChanged();
            m_lastFbW = m_fbW;
            m_lastFbH = m_fbH;
        }
        renderStep();

        glViewport(0, 0, m_fbW, m_fbH);
        LayerMap frontMap = m_frontImgValid ? layerMap(m_frontImg) : LayerMap{};
        LayerMap workMap = m_renderer.jobActive() ? layerMap(m_jobImg) : LayerMap{};
        m_renderer.display(m_color, frontMap, workMap);

        // Screenshot of the fractal only (taken before the UI is drawn on top).
        bool key = glfwGetKey(m_window, GLFW_KEY_F12) == GLFW_PRESS;
        if (key && !m_screenshotKeyWasDown) saveScreenshot("fractal.png", m_fbW, m_fbH);
        m_screenshotKeyWasDown = key;
        if (!m_opts.screenshotPath.empty() && imageComplete()) {
            std::printf("image %dx%d computed in %.0f ms (GPU)\n", m_frontImg.w, m_frontImg.h, m_renderer.lastJobMs());
            saveScreenshot(m_opts.screenshotPath, m_fbW, m_fbH);
            glfwSetWindowShouldClose(m_window, GLFW_TRUE);
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(m_window);
    }
}
