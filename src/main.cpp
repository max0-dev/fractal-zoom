#include "App.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

static void usage()
{
    std::puts("usage: fractal_zoom [--size W H] [--screenshot out.png]");
}

int main(int argc, char** argv)
{
    AppOptions opts;
    for (int i = 1; i < argc; ++i) {
        auto is = [&](const char* flag, int nargs) { return std::strcmp(argv[i], flag) == 0 && i + nargs < argc; };
        if (is("--size", 2)) { opts.width = std::atoi(argv[++i]); opts.height = std::atoi(argv[++i]); }
        else if (is("--screenshot", 1)) opts.screenshotPath = argv[++i];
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
