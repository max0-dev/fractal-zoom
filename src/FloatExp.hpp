#pragma once
// FloatExp: a floating-point number with a double mantissa and a 64-bit binary exponent.
//
//     value = m * 2^e,   0.5 <= |m| < 1   (or m == 0)
//
// Precision is the same as double (53 bits) but the range is practically unlimited, so it can
// represent pixel sizes like 1e-5000 that would underflow to 0 in a plain double.
// It's used on the CPU for the zoom scale and for the BLA coefficients.
#include <cmath>
#include <cstdint>
#include <limits>

struct FloatExp {
    double m = 0.0;
    int64_t e = 0;

    FloatExp() = default;
    FloatExp(double v) { int ex; m = std::frexp(v, &ex); e = m == 0.0 ? 0 : ex; }
    static FloatExp make(double mant, int64_t exp)
    {
        FloatExp r(mant);
        if (r.m != 0.0) r.e += exp;
        return r;
    }

    // Converting back to double: underflows to 0 / overflows to inf exactly like you'd expect.
    double toDouble() const
    {
        if (m == 0.0) return 0.0;
        if (e < -1100) return 0.0;
        if (e > 1100) return m > 0 ? INFINITY : -INFINITY;
        return std::ldexp(m, int(e));
    }
    double log2abs() const { return m == 0.0 ? -INFINITY : std::log2(std::fabs(m)) + double(e); }
    bool isZero() const { return m == 0.0; }

    friend FloatExp operator*(FloatExp a, FloatExp b) { return make(a.m * b.m, a.e + b.e); }
    friend FloatExp operator/(FloatExp a, FloatExp b) { return make(a.m / b.m, a.e - b.e); }
    friend FloatExp operator-(FloatExp a) { a.m = -a.m; return a; }
    friend FloatExp operator+(FloatExp a, FloatExp b)
    {
        if (a.m == 0.0) return b;
        if (b.m == 0.0) return a;
        if (a.e < b.e) std::swap(a, b);
        int64_t d = a.e - b.e;
        if (d > 60) return a; // b is below a's precision
        return make(a.m + std::ldexp(b.m, -int(d)), a.e);
    }
    friend FloatExp operator-(FloatExp a, FloatExp b) { return a + (-b); }
    friend bool operator<(FloatExp a, FloatExp b) { return (b - a).m > 0.0; }
    friend FloatExp abs(FloatExp a) { a.m = std::fabs(a.m); return a; }
    friend FloatExp max(FloatExp a, FloatExp b) { return a < b ? b : a; }
    friend FloatExp min(FloatExp a, FloatExp b) { return a < b ? a : b; }
    friend FloatExp sqrt(FloatExp a)
    {
        if (a.e & 1) { a.m *= 2.0; a.e -= 1; }
        return make(std::sqrt(a.m), a.e / 2);
    }
};

// Complex number with a *shared* exponent: (re + i im) * 2^e. Cheaper than two FloatExps and
// accurate enough, because a complex number's magnitude is dominated by its larger component.
struct CFloatExp {
    double re = 0.0, im = 0.0;
    int64_t e = 0;

    CFloatExp() = default;
    CFloatExp(double r, double i, int64_t ex = 0) : re(r), im(i), e(ex) { normalize(); }

    void normalize()
    {
        double big = std::fmax(std::fabs(re), std::fabs(im));
        if (big == 0.0) { re = im = 0.0; e = 0; return; }
        int ex;
        std::frexp(big, &ex);
        re = std::ldexp(re, -ex);
        im = std::ldexp(im, -ex);
        e += ex;
    }
    FloatExp norm() const { return FloatExp::make(std::hypot(re, im), e); } // |z|

    friend CFloatExp operator*(const CFloatExp& a, const CFloatExp& b)
    {
        return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re, a.e + b.e};
    }
    friend CFloatExp operator+(CFloatExp a, CFloatExp b)
    {
        if (a.re == 0.0 && a.im == 0.0) return b;
        if (b.re == 0.0 && b.im == 0.0) return a;
        if (a.e < b.e) std::swap(a, b);
        int64_t d = a.e - b.e;
        if (d > 60) return a;
        return {a.re + std::ldexp(b.re, -int(d)), a.im + std::ldexp(b.im, -int(d)), a.e};
    }
};
