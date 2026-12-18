#pragma once
// Bilinear approximation (BLA) table, after Zhuoran's method.
//
// While |delta| is small compared with |Z|, one perturbation step
//     delta' = p Z^(p-1) delta + (higher powers of delta) + dc
// is essentially *linear*:  delta' ~= A delta + B dc. Composing two linear steps gives another:
//     (A2, B2) o (A1, B1) = (A2 A1,  A2 B1 + B2).
// So we build a binary tree: level k entry j skips 2^k iterations starting at m = j * 2^k,
// together with a radius R: the skip is only valid while |delta| < R.
//
// A and B can be astronomically large (products of thousands of 2Z's), so they are stored as
// float mantissa + integer exponent; R is stored as log2(R).
#include "FloatExp.hpp"

#include <complex>
#include <cstdint>
#include <vector>

// Matches `struct Bla` in shaders/iterate.comp (std430 layout, 32 bytes).
struct GpuBla {
    float ar, ai, br, bi; // A, B mantissas
    int32_t ae, be;       // A, B exponents
    float pad[2];
};
static_assert(sizeof(GpuBla) == 32);

// Stored as two parallel arrays ("struct of arrays"): the GPU checks radii far more often than it
// applies a skip, so the radii are packed densely on their own.
struct BlaTable {
    std::vector<GpuBla> entries;         // levels 1..K concatenated (level 0 is never used on GPU)
    std::vector<float> logR;             // log2 of each entry's validity radius (-1e30 = never)
    std::vector<int32_t> levelOffset;    // index of level k's first entry  (k = 1..K, [0] unused)
    std::vector<int32_t> levelCount;     // number of entries in level k
    FloatExp dcMax;                      // the |dc| bound the table was built for
};

// orbit: Z_0..Z_{len-1};  dcMax: largest |dc| of any pixel (0 for Julia, where B = 0)
// log2Epsilon: accuracy threshold (about -24 for float deltas)
void buildBlaTable(const std::vector<std::complex<double>>& orbit, int power, bool julia, FloatExp dcMax,
                   double log2Epsilon, BlaTable& out);
