# fractal-zoom

A GPU Mandelbrot / Julia explorer built for *unlimited* zoom depth.

## Building

Requirements: a C++20 compiler, CMake ≥ 3.25, Ninja, [vcpkg](https://github.com/microsoft/vcpkg)
and an OpenGL 4.6 capable GPU. On Linux vcpkg also needs `autoconf-archive` and `zip` from the
system package manager.

```sh
export VCPKG_ROOT=~/vcpkg          # wherever vcpkg is cloned
cmake --preset release             # vcpkg installs the dependencies from vcpkg.json here
cmake --build --preset release
./build/release/fractal_zoom
```

Dependencies (all through vcpkg, pinned via `builtin-baseline`):

| library | role |
|---------|------|
| GLFW    | window, OpenGL context, input |
| glad    | OpenGL function loader |
| Dear ImGui | parameter UI |
| MPFR (+GMP) | arbitrary-precision arithmetic for the reference orbit |
