#pragma once
// The reference orbit: the iterates Z_0, Z_1, ... of ONE point, computed in arbitrary precision.
//
// Every pixel is later computed on the GPU as a small *difference* (delta) from this orbit,
// which is why the GPU can get away with 32-bit floats at any zoom depth (see docs/ALGORITHM.md).
#include "BigFloat.hpp"

#include <atomic>
#include <complex>
#include <cstdint>
#include <vector>

// The mathematical definition of the image. The formula is always z -> z^power + c; the
// "plane" decides which variable the screen maps to:
//   Mandelbrot plane: pixel = c,  z starts at a fixed seed z0   (z0 = 0 gives the classic set)
//   Julia plane:      pixel = z0, c is a fixed parameter
struct FractalParams {
    int power = 2;
    bool julia = false;
    BigComplex juliaC{-0.8, 0.156, 64};
    double seedRe = 0.0, seedIm = 0.0; // z0 for the Mandelbrot plane
    int maxIter = 1000;
    double bailout = 256.0;
};

struct ReferenceOrbit {
    BigComplex point;                   // the reference pixel's coordinate (c, or z0 for Julia)
    std::vector<std::complex<double>> z; // Z_0 .. Z_{len-1}; the last one may have escaped
    bool escaped = false;
    mpfr_prec_t precision = 0;
    // Snapshot of the fractal parameters the orbit was computed with:
    int power = 2;
    bool julia = false;
    double seedRe = 0.0, seedIm = 0.0;
    int maxIter = 0;
    uint64_t paramsVersion = 0;
};

// Computes the orbit. Returns false if `cancel` was raised before it finished.
// `progress` receives the current iteration (for the UI).
bool computeReferenceOrbit(const BigComplex& point, const FractalParams& params, mpfr_prec_t precision,
                           ReferenceOrbit& out, const std::atomic<bool>& cancel, std::atomic<int>& progress);
