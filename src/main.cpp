#include "App.hpp"

#include <cstdio>
#include <exception>

int main()
{
    try {
        App app;
        app.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
