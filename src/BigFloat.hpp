#pragma once
// BigFloat: a minimal RAII wrapper around MPFR's arbitrary-precision float (mpfr_t).
//
// MPFR is a C library: you must call mpfr_init2 / mpfr_clear by hand and pass pointers around.
// This class gives us value semantics (copy, move, destructor) so we can store high-precision
// coordinates in ordinary structs. Only the handful of operations this program needs are wrapped;
// for anything else use get() and call MPFR directly.
#include "FloatExp.hpp"

#include <mpfr.h>

#include <string>
#include <utility>

class BigFloat {
public:
    explicit BigFloat(mpfr_prec_t prec = 64) { mpfr_init2(m_v, prec); mpfr_set_zero(m_v, 1); }
    BigFloat(double d, mpfr_prec_t prec) { mpfr_init2(m_v, prec); mpfr_set_d(m_v, d, MPFR_RNDN); }
    BigFloat(const BigFloat& o) { mpfr_init2(m_v, mpfr_get_prec(o.m_v)); mpfr_set(m_v, o.m_v, MPFR_RNDN); }
    BigFloat(BigFloat&& o) noexcept { mpfr_init2(m_v, MPFR_PREC_MIN); mpfr_swap(m_v, o.m_v); }
    BigFloat& operator=(const BigFloat& o)
    {
        if (this != &o) {
            mpfr_set_prec(m_v, mpfr_get_prec(o.m_v));
            mpfr_set(m_v, o.m_v, MPFR_RNDN);
        }
        return *this;
    }
    BigFloat& operator=(BigFloat&& o) noexcept { mpfr_swap(m_v, o.m_v); return *this; }
    ~BigFloat() { mpfr_clear(m_v); }

    mpfr_ptr get() { return m_v; }
    mpfr_srcptr get() const { return m_v; }

    mpfr_prec_t precision() const { return mpfr_get_prec(m_v); }
    // Change precision while keeping the value (rounded if the precision shrinks).
    void setPrecision(mpfr_prec_t p) { mpfr_prec_round(m_v, p, MPFR_RNDN); }

    void set(double d) { mpfr_set_d(m_v, d, MPFR_RNDN); }
    bool set(const std::string& s) { return mpfr_set_str(m_v, s.c_str(), 10, MPFR_RNDN) == 0; }
    double toDouble() const { return mpfr_get_d(m_v, MPFR_RNDN); }

    FloatExp toFloatExp() const
    {
        if (mpfr_zero_p(m_v)) return {};
        long ex;
        double m = mpfr_get_d_2exp(&ex, m_v, MPFR_RNDN);
        return FloatExp::make(m, ex);
    }

    // this += f (f may be far below double range; that's the whole point)
    void add(const FloatExp& f)
    {
        if (f.isZero()) return;
        BigFloat t(f.m, 64);
        mpfr_mul_2si(t.m_v, t.m_v, long(f.e), MPFR_RNDN);
        mpfr_add(m_v, m_v, t.m_v, MPFR_RNDN);
    }

    // Decimal representation with just enough digits for the current precision.
    std::string toString() const
    {
        size_t digits = size_t(double(precision()) * 0.30103) + 2;
        std::string fmt = "%." + std::to_string(digits) + "Rg";
        char* buf = nullptr;
        mpfr_asprintf(&buf, fmt.c_str(), m_v);
        std::string s(buf);
        mpfr_free_str(buf);
        return s;
    }

    friend FloatExp diff(const BigFloat& a, const BigFloat& b) // (a - b) as FloatExp, exact-ish
    {
        BigFloat t(std::max(a.precision(), b.precision()));
        mpfr_sub(t.m_v, a.m_v, b.m_v, MPFR_RNDN);
        return t.toFloatExp();
    }

private:
    mpfr_t m_v;
};

struct BigComplex {
    BigFloat re, im;
    BigComplex() = default;
    BigComplex(double r, double i, mpfr_prec_t p) : re(r, p), im(i, p) {}
    void setPrecision(mpfr_prec_t p) { re.setPrecision(p); im.setPrecision(p); }
    mpfr_prec_t precision() const { return re.precision(); }
};
