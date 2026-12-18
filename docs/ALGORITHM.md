# How fractal-zoom works

This document explains every technique the renderer uses, in the order they were added.
Each section names the commit that introduced it, so you can read the explanation and then the
code: `git show <hash>`.

---

## 1. The escape-time algorithm (`72971f9`)

For every pixel take a complex number `c`, start at `z = 0` and iterate

    z  ->  z^2 + c

If `|z|` ever exceeds the *bailout radius* `R`, the point escapes and is outside the Mandelbrot
set; the number of iterations it took decides its colour. Points that never escape (within
`maxIter`) are inside.

A plain count gives visible colour bands. The **smooth iteration count**

    nu = n + 1 - log2( log|z_n| / log R ) / log2(p)

interpolates between integer counts, using how far past the bailout `z` landed. A large `R`
(256 here) makes it smoother.

**GPU mapping.** `shaders/iterate.comp` is a compute shader: one GPU thread per pixel, 8x8
threads per work group. It writes `nu` (or `-1` for "inside") into a 32-bit float texture. A
second pass (`shaders/colorize.frag`, a single full-screen triangle) maps those numbers to
colours. Because of that split, changing the palette never recomputes the fractal.

**The wall.** A 32-bit float has a 24-bit mantissa. Neighbouring pixels at zoom ~1e5 differ by
less than one unit in the last place of `c`, so they all become the same number: the image turns
to blocks. A double only moves the wall to ~1e14, and your Intel Iris Xe has almost no fp64
hardware anyway.

## 2. Arbitrary precision for one point (`ff4fe2e`)

MPFR numbers can have thousands of bits, but are far too slow to use for millions of pixels.
The trick is to use them for **one** point only. The code adds three number types:

| type | what | used for |
|------|------|----------|
| `BigFloat` (`src/BigFloat.hpp`) | RAII wrapper over MPFR's `mpfr_t` | view centre, reference point |
| `FloatExp` (`src/FloatExp.hpp`) | `double` mantissa + `int64` exponent | pixel size, BLA coefficients |
| `float` | plain GPU floats | everything per pixel |

`FloatExp` is the unsung hero: same precision as a double, but `1e-5000` doesn't underflow.

`ReferenceOrbit.cpp` computes `Z_0, Z_1, Z_2, ...` of a single *reference point* at full precision
on a background thread (`Worker.hpp`, "latest request wins": a new request cancels a stale one).

## 3. Perturbation theory (`dd39272`)

Write each pixel's orbit as reference plus a small difference, `z_n = Z_n + δ_n`, with
`c = C + δc`. Substituting into `z^2 + c` and subtracting `Z_{n+1} = Z_n^2 + C`:

    δ_{n+1} = 2 Z_n δ_n + δ_n^2 + δc

This formula never subtracts two nearly equal large numbers ("catastrophic cancellation"), so
`δ` keeps all 24 bits of *relative* precision in a float, however tiny it is. Only `Z_n` (stored
as floats, values of order 1) and `δc` (pixel offset times pixel size) are needed on the GPU.

**Rebasing** (Zhuoran, 2021). Classic perturbation suffers "glitches": regions where `δ` stops being
small and precision collapses. The fix: if at some point `|Z_m + δ| < |δ|`, the pixel is closer to
the *start* of the reference orbit than to `Z_m`, so set `δ = Z_m + δ - Z_0` and continue from
`m = 0`. The same happens when the reference escapes before the pixel does. With rebasing a
single reference serves the whole image.

The camera now stores its centre as MPFR numbers. Panning and zooming add `FloatExp` offsets
into it; the GPU only ever sees `(view centre - reference) / pixel size`, which fits in a float.

## 4. Rescaling: unlimited depth (`063702e`)

Perturbation fixes *precision* but not *range*: below ~1e-38 a float flushes to zero. So `δ` is
stored as `δ = w * 2^se` with `|w| ~ 1` and an integer exponent `se`. Dividing the recurrence by
`S = 2^se`:

    w' = 2 Z w + S w^2 + δc / S

`S` may underflow to 0 at depth, which is harmless because `δ^2` is then truly negligible. When
`|w|` drifts outside `[1e-4, 1e4]`, its exponent is moved into `se` (`frexp`/`ldexp`). Cost:
roughly one extra multiply per iteration. Verified byte-identical to step 3 where both work.

## 5. Any power, both planes (`3f31581`)

Mandelbrot and Julia sets are the same iteration; only the variable the screen controls differs:

| plane | pixel controls | fixed | δ_0 | δc |
|-------|---------------|-------|-----|-----|
| Mandelbrot | `c` | seed `z_0` | 0 | pixel offset |
| Julia | `z_0` | `c` | pixel offset | 0 |

For `z^p + c`: `(Z+δ)^p - Z^p = Σ_k C(p,k) Z^(p-k) δ^k`, evaluated with Horner's scheme.
Pressing **J** takes the Julia parameter `c` from the point under the cursor *at full MPFR
precision*, so this works at any depth.

## 6. Progressive rendering (`7768231`, `5d91a2e`)

Deep images can take seconds of GPU time. One huge dispatch freezes the UI, and a long enough
one makes the driver reset the GPU. So:

* **Tiles.** A render *job* splits the image into 64x64 tiles (smaller at very high iteration
  counts), sorted centre-out. Each frame dispatches tiles until a time budget (~14 ms) is used,
  measured with `glFinish()`.
* **Two layers and reprojection.** The last *finished* image stays on screen. Each layer stores
  where it was computed, and the display shader maps the current camera onto it with
  `texel = a * fragCoord + b`. Panning and zooming therefore respond instantly; new tiles are
  drawn over the reprojected old image as they arrive.
* **Adaptive resolution.** While the camera moves, jobs run at reduced resolution. The scale is
  tuned so a preview finishes in about one frame (cost ∝ scale²). When you stop, a
  full-resolution job refines the image.
* **Slow start.** When the kind of work changes (e.g. BLA turns off), the per-tile cost estimate
  is untrustworthy, so the batch size starts at one tile and doubles (like TCP).

## 7. Bilinear approximation, BLA (`098ebe7`)

While `|δ| << |Z|`, the `δ^2` term is negligible and one step is *linear*:

    δ' ≈ A δ + B δc,     A = p Z^(p-1),  B = 1   (B = 0 on the Julia plane)

Two linear steps compose into one: `(A2, B2) ∘ (A1, B1) = (A2 A1, A2 B1 + B2)`. `BlaTable.cpp`
builds a binary tree over the reference orbit: level `k`, entry `j` skips `2^k` iterations
starting at `m = j * 2^k`. Each entry has a validity radius `R`:

* single step: the quadratic term must stay below `ε` times the linear one:
  `R = ε · 2|Z| / (p-1)` with `ε = 2^-24` (float precision)
* merged: `R = min(R_x, (R_y - |B_x| δc_max) / |A_x|)`, because after step x, `δ` must still lie
  inside step y's radius

At reference index `m`, the shader tries the longest skip that starts at `m` and whose radius
contains `|δ|`; otherwise it takes one normal step. `A` and `B` grow astronomically, so they are
stored as (mantissa, exponent), and a skip simply adds `A`'s exponent to `se`.

**What it took to make BLA fast on the GPU** (measured; the full story is in the commit message):

1. A runtime `if (useBla)` made the shader 25% slower *even with BLA off*: register pressure.
   → **Shader specialisation**: `#define POWER` / `#define USE_BLA` per compiled variant.
2. Steps were 11x fewer, but each cost ~8x more: up to 17 dependent memory loads per lookup,
   nearly all of them failing. → Radii in their own dense array (**struct of arrays**), and a
   per-pixel **level hint** (after a skip of `2^k`, try at most `2^(k+1)` next).

Result: 23x faster at 1e31 with a million iterations (91 s → 3.9 s), with iteration values
matching the exact computation to ~0.04.

## 8. Automatic colouring and iterations (`783932d`, `0c6da66`)

At depth every pixel needs tens of thousands of iterations; only the *differences* matter. The
compute shader finds the image's smallest escape count (shared-memory reduction per work group,
then one `atomicMin` per group; non-negative floats compare like their bit patterns). Colours
are computed relative to it, and max iterations is raised to `2 · min + 1000` (or 4x when nothing
escaped at all).

---

## Things tried and rejected

Not every idea is a win; the measurements decided.

* **Moving the reference to the deepest pixel.** In the tests it gained nothing or made renders
  slower: the costly pixels were interior points of *other* components, where BLA can't help
  whatever the reference. Doing it properly means finding the mini-Mandelbrot nucleus with
  Newton's method.
* **Stopping BLA after a failed lookup.** It disabled BLA entirely, because on the Mandelbrot
  plane `Z_0 = 0` makes the very first lookup fail.

## Where to go next

* Newton's method to find minibrot nuclei (better references, "zoom to the next minibrot")
* Distance estimation for sharper filaments (needs the derivative `dz/dc` perturbed too)
* Series approximation / higher-order BLA, as in KF2, Fraktaler-3 and Imagina
* Offscreen poster rendering at arbitrary resolution

## References

* K. I. Martin, *Superfractalthing maths* (2013): perturbation theory for the Mandelbrot set
* Zhuoran, fractalforums.org (2021): rebasing and bilinear approximation
* C. Heiland-Allen, *Deep zoom theory and practice* (mathr.co.uk): rescaling, BLA radii
* I. Quilez, *Palettes*: cosine colour palettes
