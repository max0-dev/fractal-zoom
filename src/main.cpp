#include "App.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>

static void usage()
{
    std::puts("usage: fractal_zoom [--size W H] [--center RE IM] [--depth D] [--iter N] [--power P]\n"
              "                    [--julia CRE CIM] [--screenshot out.png] [--autozoom RATE --frames N]\n"
              "                    [--no-bla] [--location FILE]\n"
              "  --depth D   zoom factor 10^D (image height = 3 * 10^-D)\n"
              "  --iter N    fixed max iterations (default: automatic)");
}

int main(int argc, char** argv)
{
    AppOptions opts;
    for (int i = 1; i < argc; ++i) {
        auto is = [&](const char* flag, int nargs) { return std::strcmp(argv[i], flag) == 0 && i + nargs < argc; };
        if (is("--size", 2)) { opts.width = std::atoi(argv[++i]); opts.height = std::atoi(argv[++i]); }
        else if (is("--screenshot", 1)) opts.screenshotPath = argv[++i];
        else if (is("--center", 2)) { opts.centerRe = argv[++i]; opts.centerIm = argv[++i]; }
        else if (is("--depth", 1)) opts.depth = std::atof(argv[++i]);
        else if (is("--iter", 1)) opts.maxIter = std::atoi(argv[++i]);
        else if (is("--power", 1)) opts.power = std::atoi(argv[++i]);
        else if (is("--autozoom", 1)) opts.autoZoom = std::atof(argv[++i]);
        else if (is("--frames", 1)) opts.frames = std::atoi(argv[++i]);
        else if (is("--no-bla", 0)) opts.noBla = true;
        else if (is("--location", 1)) {
            std::ifstream f(argv[++i]);
            if (!f) { std::fprintf(stderr, "cannot read %s\n", argv[i]); return 1; }
            opts.location.assign(std::istreambuf_iterator<char>(f), {});
        }
        else if (is("--julia", 2)) { opts.julia = true; opts.juliaRe = argv[++i]; opts.juliaIm = argv[++i]; }
        else { usage(); return std::strcmp(argv[i], "--help") == 0 ? 0 : 1; }
    }
    try {
        App app(opts);
        app.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
