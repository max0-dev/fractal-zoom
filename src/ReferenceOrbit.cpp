#include "ReferenceOrbit.hpp"

bool computeReferenceOrbit(const BigComplex& point, const FractalParams& params, mpfr_prec_t prec,
                           ReferenceOrbit& out, const std::atomic<bool>& cancel, std::atomic<int>& progress)
{
    out.point = point;
    out.precision = prec;
    out.power = params.power;
    out.julia = params.julia;
    out.seedRe = params.seedRe;
    out.seedIm = params.seedIm;
    out.maxIter = params.maxIter;
    out.z.clear();
    out.z.reserve(size_t(params.maxIter) + 1);
    out.escaped = false;

    // z and c at full precision.
    BigFloat zr(prec), zi(prec), cr(prec), ci(prec);
    if (params.julia) {
        mpfr_set(zr.get(), point.re.get(), MPFR_RNDN);
        mpfr_set(zi.get(), point.im.get(), MPFR_RNDN);
        mpfr_set(cr.get(), params.juliaC.re.get(), MPFR_RNDN);
        mpfr_set(ci.get(), params.juliaC.im.get(), MPFR_RNDN);
    } else {
        zr.set(params.seedRe);
        zi.set(params.seedIm);
        mpfr_set(cr.get(), point.re.get(), MPFR_RNDN);
        mpfr_set(ci.get(), point.im.get(), MPFR_RNDN);
    }

    BigFloat t1(prec), t2(prec), t3(prec), pr(prec), pi(prec);
    const double R2 = params.bailout * params.bailout;

    for (int n = 0;; ++n) {
        double dr = zr.toDouble(), di = zi.toDouble();
        out.z.emplace_back(dr, di);
        if (dr * dr + di * di > R2) { out.escaped = true; break; }
        if (n >= params.maxIter) break;
        if ((n & 1023) == 0) {
            if (cancel.load(std::memory_order_relaxed)) return false;
            progress.store(n, std::memory_order_relaxed);
        }

        if (params.power == 2) {
            // (x + iy)^2 = x^2 - y^2 + 2ixy   -> 3 multiplications
            mpfr_sqr(t1.get(), zr.get(), MPFR_RNDN);
            mpfr_sqr(t2.get(), zi.get(), MPFR_RNDN);
            mpfr_mul(t3.get(), zr.get(), zi.get(), MPFR_RNDN);
            mpfr_sub(zr.get(), t1.get(), t2.get(), MPFR_RNDN);
            mpfr_mul_2ui(zi.get(), t3.get(), 1, MPFR_RNDN);
        } else {
            // general integer power by repeated complex multiplication: p = z^(power)
            mpfr_set(pr.get(), zr.get(), MPFR_RNDN);
            mpfr_set(pi.get(), zi.get(), MPFR_RNDN);
            for (int k = 1; k < params.power; ++k) {
                mpfr_mul(t1.get(), pr.get(), zr.get(), MPFR_RNDN);
                mpfr_mul(t2.get(), pi.get(), zi.get(), MPFR_RNDN);
                mpfr_mul(t3.get(), pr.get(), zi.get(), MPFR_RNDN);
                mpfr_mul(pi.get(), pi.get(), zr.get(), MPFR_RNDN);
                mpfr_sub(pr.get(), t1.get(), t2.get(), MPFR_RNDN);
                mpfr_add(pi.get(), pi.get(), t3.get(), MPFR_RNDN);
            }
            mpfr_swap(zr.get(), pr.get());
            mpfr_swap(zi.get(), pi.get());
        }
        mpfr_add(zr.get(), zr.get(), cr.get(), MPFR_RNDN);
        mpfr_add(zi.get(), zi.get(), ci.get(), MPFR_RNDN);
    }
    progress.store(int(out.z.size()), std::memory_order_relaxed);
    return true;
}
