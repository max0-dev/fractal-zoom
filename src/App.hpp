#pragma once
#include "BigFloat.hpp"
#include "BlaTable.hpp"
#include "Location.hpp"
#include "ReferenceOrbit.hpp"
#include "Renderer.hpp"
#include "Worker.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

struct GLFWwindow;

struct AppOptions {
    int width = 1280, height = 800;
    std::string screenshotPath; // non-empty: render until the image is complete, save it, exit
    std::string centerRe = "-0.5", centerIm = "0";
    double depth = 0.0;         // zoom as a power of ten (image height = 3 * 10^-depth)
    int maxIter = 0; // 0 = automatic
    int power = 2;
    bool julia = false;
    std::string juliaRe, juliaIm;
    std::string location;  // full "key=value" location text (overrides the flags above)
    double autoZoom = 0.0; // > 0: start auto-zooming at this many doublings per second
    int frames = 0;        // > 0: quit after this many frames and print timing statistics
    bool noBla = false;
};

// The camera: an arbitrary-precision centre plus a pixel size with unbounded exponent.
struct View {
    BigComplex center{-0.5, 0.0, 64};
    FloatExp pixelSize = 3.0 / 800.0;
};

// Where a computed image layer sits in the plane (needed to reproject it later).
struct ImageView {
    BigComplex center;
    FloatExp texelSize;
    int w = 0, h = 0;
    float scale = 1.0f; // texels per screen pixel
};

class App {
public:
    explicit App(const AppOptions& opts);
    ~App();
    void run();

private:
    void handleInput();
    void drawUi();
    void updateReference();
    bool imageComplete() const;
    // Cursor position in framebuffer pixels relative to the screen centre, y pointing up.
    void cursorOffset(double& dx, double& dy) const;
    // Bits of precision needed for the current zoom level.
    mpfr_prec_t requiredPrecision() const;
    double zoomDepth() const; // log10 of the zoom factor
    void markParamsChanged() { ++m_paramsVersion; markViewChanged(); }
    void markViewChanged();
    void startJob(float scale);
    void renderStep();
    LayerMap layerMap(const ImageView& img) const;
    BigComplex pointUnderCursor() const;
    void setJulia(bool julia, bool cFromCursor);
    bool loadLocation(const Location& loc);
    Location currentLocation() const;
    void resetView();

    AppOptions m_opts;
    GLFWwindow* m_window = nullptr;
    Renderer m_renderer;
    View m_view;
    View m_otherPlaneView;   // camera of the plane (Mandelbrot/Julia) we're not looking at
    bool m_otherPlaneViewValid = false;
    bool m_juliaKeyWasDown = false;
    bool m_resetKeyWasDown = false, m_hideKeyWasDown = false;
    bool m_showUi = true;
    float m_cycleSpeed = 0.0f;   // palette offset change per second
    std::string m_status;
    FractalParams m_params;
    uint64_t m_paramsVersion = 1;
    ColorParams m_color;
    bool m_dirty = true; // view/fractal params changed => recompute

    // Progressive rendering state.
    ImageView m_frontImg, m_jobImg;
    bool m_frontImgValid = false;
    double m_lastViewChange = -1e9;   // glfwGetTime() of the last camera movement
    float m_interactiveScale = 0.5f;  // resolution scale while moving (adapted automatically)
    bool m_adaptiveScale = true;
    bool m_autoZoom = false;
    float m_autoZoomRate = 1.0f;      // zoom doublings per second
    bool m_spaceWasDown = false;
    double m_lastFrameTime = 0.0;
    float m_budgetMs = 14.0f;         // GPU time per frame spent on the fractal
    bool m_dragging = false;
    bool m_screenshotKeyWasDown = false;
    double m_lastX = 0, m_lastY = 0;
    double m_scrollAccum = 0;
    int m_fbW = 0, m_fbH = 0;
    int m_lastFbW = 0, m_lastFbH = 0; // to detect resizes

    // Reference orbit management. The worker writes m_finishedRef, the main thread picks it up.
    std::mutex m_refMutex;
    std::unique_ptr<ReferenceOrbit> m_finishedRef;
    std::shared_ptr<const ReferenceOrbit> m_ref; // the orbit currently on the GPU (shared with BLA jobs)
    uint64_t m_refSerial = 0;                    // incremented whenever m_ref changes
    std::atomic<int> m_refProgress{0};
    bool m_refPending = false;
    uint64_t m_pendingVersion = 0;
    mpfr_prec_t m_pendingPrecision = 0;
    bool refUsable() const;

    // BLA table management (built on its own worker so it never cancels a reference orbit).
    void updateBla();
    FloatExp currentDcMax() const; // largest |c_pixel - c_ref| on screen
    bool blaUsable() const;
    std::unique_ptr<BlaTable> m_finishedBla;
    uint64_t m_finishedBlaSerial = 0;
    BlaTable m_bla;                 // the table currently on the GPU (entries are dropped after upload)
    uint64_t m_blaSerial = 0;       // m_refSerial the table belongs to (0 = none)
    bool m_blaPending = false;
    bool m_useBla = true;
    bool m_autoIter = true; // raise max iterations as the image's minimum iteration grows
    float m_blaLog2Eps = -24.0f;

    // Declared last on purpose: members are destroyed in reverse order, so the worker thread is
    // joined *before* the mutex and result slot it writes to are destroyed.
    Worker m_worker;
    Worker m_blaWorker;
};
