#include "BlaTable.hpp"

#include <algorithm>

namespace {

struct Bla {
    CFloatExp A, B;
    FloatExp R;
};

GpuBla toGpu(const Bla& b)
{
    auto clampExp = [](int64_t e) { return int32_t(std::clamp<int64_t>(e, -2'000'000'000, 2'000'000'000)); };
    GpuBla g{};
    g.ar = float(b.A.re); g.ai = float(b.A.im); g.ae = clampExp(b.A.e);
    g.br = float(b.B.re); g.bi = float(b.B.im); g.be = clampExp(b.B.e);
    return g;
}

} // namespace

void buildBlaTable(const std::vector<std::complex<double>>& orbit, int power, bool julia, FloatExp dcMax,
                   double log2Epsilon, BlaTable& out)
{
    out.entries.clear();
    out.logR.clear();
    out.levelOffset.assign(1, 0);
    out.levelCount.assign(1, 0);
    out.dcMax = dcMax;
    if (orbit.size() < 3) return;

    const FloatExp eps = FloatExp::make(1.0, int64_t(log2Epsilon));
    const size_t steps = orbit.size() - 1; // steps m -> m+1 available

    // Level 0: single steps.  A = p Z^(p-1), B = 1 (or 0 for Julia: dc is zero there).
    // Valid while the quadratic term C(p,2) Z^(p-2) delta^2 is below eps * |A delta|,
    // i.e. |delta| < eps * 2|Z| / (p-1).
    std::vector<Bla> level(steps);
    for (size_t m = 0; m < steps; ++m) {
        std::complex<double> Z = orbit[m];
        std::complex<double> A = double(power) * std::pow(Z, power - 1);
        level[m].A = CFloatExp(A.real(), A.imag());
        level[m].B = julia ? CFloatExp() : CFloatExp(1.0, 0.0);
        level[m].R = eps * FloatExp(2.0 * std::abs(Z) / double(power - 1));
    }

    // Levels 1..K: merge neighbouring pairs  x = [m, m+h), y = [m+h, m+2h)
    while (level.size() >= 2) {
        std::vector<Bla> next(level.size() / 2);
        for (size_t j = 0; j < next.size(); ++j) {
            const Bla& x = level[2 * j];
            const Bla& y = level[2 * j + 1];
            Bla& r = next[j];
            r.A = y.A * x.A;
            r.B = y.A * x.B + y.B;
            // After x, |delta| grows to at most |Ax| R + |Bx| dcMax; that must stay below Ry.
            FloatExp ax = x.A.norm();
            FloatExp ry = ax.isZero() ? y.R : (y.R - x.B.norm() * dcMax) / ax;
            if (ry.m < 0.0) ry = FloatExp();
            r.R = min(x.R, ry);
        }
        out.levelOffset.push_back(int32_t(out.entries.size()));
        out.levelCount.push_back(int32_t(next.size()));
        for (const Bla& b : next) {
            out.entries.push_back(toGpu(b));
            out.logR.push_back(b.R.isZero() ? -1e30f : float(b.R.log2abs()));
        }
        level = std::move(next);
    }
}
