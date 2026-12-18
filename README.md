# fractal-zoom

A GPU Mandelbrot / Julia explorer built for **unlimited zoom depth**: tested beyond 10^2000 at
~60 fps on an integrated Intel GPU, using only 32-bit floats on the GPU.

* Perturbation theory with rebasing, rescaled deltas and bilinear approximation (BLA)
* Any formula `z -> z^p + c` (p = 2..8) on the Mandelbrot or the Julia plane; press **J** to jump to
  the Julia set of the point under the cursor, at any depth
* Progressive, tiled rendering with reprojection and adaptive preview resolution, so the UI stays
  responsive however expensive the image is
* Automatic max iterations and colouring relative to the image's minimum
* Shareable full-precision locations, bookmarks, palettes, PNG screenshots

How it works, step by step and with the reasoning behind each choice: **[docs/ALGORITHM.md](docs/ALGORITHM.md)**.
The git history follows the same steps; every commit message explains its change.

## Building

Requirements: a C++20 compiler, CMake ≥ 3.25, Ninja, [vcpkg](https://github.com/microsoft/vcpkg)
and an OpenGL 4.6 GPU. On Linux, vcpkg also needs `autoconf-archive` and `zip` from the system
package manager (`sudo pacman -S autoconf-archive zip` on Arch).

```sh
export VCPKG_ROOT=~/vcpkg          # wherever vcpkg is cloned
cmake --preset release             # vcpkg builds the dependencies from vcpkg.json here
cmake --build --preset release
./build/release/fractal_zoom
```

| library | role |
|---------|------|
| GLFW | window, OpenGL context, input |
| glad | OpenGL function loader |
| Dear ImGui | parameter UI |
| MPFR (+GMP) | arbitrary-precision reference orbits |
| stb_image_write | PNG screenshots |

## Controls

| input | action |
|-------|--------|
| scroll | zoom about the cursor |
| left drag | pan |
| Space | toggle auto zoom (rate in the UI; negative zooms out) |
| J | toggle Julia set, with c = point under the cursor |
| R | reset view |
| H | hide / show the UI |
| F12 | save `fractal.png` (without UI) |

The **Location** panel copies the current place to the clipboard as text and pastes it back:

```
re=-0.743643887037158704752191506114774
im=0.131825904205311970493132056385139
depth=31
plane=mandelbrot
power=2
```

## Command line

```
fractal_zoom [--size W H] [--center RE IM] [--depth D] [--iter N] [--power P]
             [--julia CRE CIM] [--location FILE] [--screenshot out.png]
             [--autozoom RATE --frames N] [--no-bla]
```

* `--depth D`: zoom factor 10^D (image height = 3 · 10^-D)
* `--screenshot`: render until the image is complete, save it, exit (prints the GPU time)
* `--autozoom RATE --frames N`: headless benchmark of the interactive path (fps, worst frame,
  preview scale once per second)

## Code map

| file | |
|------|-|
| `src/App.*` | window, input, UI, camera, reference/BLA scheduling, job control |
| `src/Renderer.*` | GL resources, tiled render jobs, shader variants, display pass |
| `shaders/iterate.comp` | per-pixel perturbation + rescaling + BLA |
| `shaders/colorize.frag` | palette mapping and reprojection of the image layers |
| `src/ReferenceOrbit.*` | MPFR reference orbit |
| `src/BlaTable.*` | bilinear-approximation table |
| `src/BigFloat.hpp`, `src/FloatExp.hpp` | number types |
| `src/Worker.hpp` | "latest request wins" background thread |
| `src/Location.*` | shareable locations and bookmarks |
| `cmake/EmbedShaders.cmake` | turns the GLSL files into a C++ header at build time |
