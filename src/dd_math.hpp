#pragma once

#include "dsp.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace dsd {

// 106-bit Double-Double (fp64x2, ~32 decimal digits, ~-638 dB numerical floor)
struct Dd {
    double hi = 0.0;
    double lo = 0.0;
};

struct DdComplex {
    double rh = 0.0, rl = 0.0, ih = 0.0, il = 0.0;
};
static_assert(sizeof(DdComplex) == 4 * sizeof(double));

struct DdFrame {
    Dd l{};
    Dd r{};
};
static_assert(sizeof(DdFrame) == 4 * sizeof(double));

// Structure-of-Arrays 106-bit complex buffer for contiguous 8-wide AVX-512 / 4-wide AVX2 loads.
struct DdComplexSoA {
    std::vector<double> rh, rl, ih, il;

    DdComplexSoA() = default;
    explicit DdComplexSoA(size_t n) : rh(n, 0.0), rl(n, 0.0), ih(n, 0.0), il(n, 0.0) {}

    size_t size() const noexcept { return rh.size(); }
    void resize(size_t n) {
        rh.resize(n, 0.0);
        rl.resize(n, 0.0);
        ih.resize(n, 0.0);
        il.resize(n, 0.0);
    }
    void clear_zero() noexcept {
        std::fill(rh.begin(), rh.end(), 0.0);
        std::fill(rl.begin(), rl.end(), 0.0);
        std::fill(ih.begin(), ih.end(), 0.0);
        std::fill(il.begin(), il.end(), 0.0);
    }
};

namespace dd_ops {

// Exact 106-bit mathematical constants
inline constexpr Dd kPi     = { 3.141592653589793115997963468544185161590576171875,
                                1.22464679914735320717376402945839660462569212467758e-16 };
inline constexpr Dd kHalfPi = { 1.5707963267948965579989817342720925807952880859375,
                                6.1232339957367660358688201472919830231284606233879e-17 };

inline Dd two_sum(double a, double b) noexcept {
    const double s = a + b;
    const double v = s - a;
    return { s, (a - (s - v)) + (b - v) };
}

inline Dd quick_two_sum(double a, double b) noexcept {
    const double s = a + b;
    return { s, b - (s - a) };
}

inline Dd two_prod(double a, double b) noexcept {
    const double p = a * b;
    return { p, std::fma(a, b, -p) };
}

inline Dd add(Dd a, Dd b) noexcept {
    const Dd s = two_sum(a.hi, b.hi);
    const Dd t = two_sum(a.lo, b.lo);
    const Dd c = quick_two_sum(s.hi, s.lo + t.hi);
    return quick_two_sum(c.hi, c.lo + t.lo);
}

inline Dd sub(Dd a, Dd b) noexcept {
    return add(a, { -b.hi, -b.lo });
}

inline Dd mul(Dd a, Dd b) noexcept {
    const Dd p = two_prod(a.hi, b.hi);
    const double e = std::fma(a.hi, b.lo, a.lo * b.hi);
    return quick_two_sum(p.hi, p.lo + e);
}

inline Dd mul_d(Dd a, double b) noexcept {
    const Dd p = two_prod(a.hi, b);
    return quick_two_sum(p.hi, std::fma(a.lo, b, p.lo));
}

inline Dd div(Dd a, Dd b) noexcept {
    const double q1 = a.hi / b.hi;
    const Dd r1 = sub(a, mul_d(b, q1));
    const double q2 = r1.hi / b.hi;
    const Dd r2 = sub(r1, mul_d(b, q2));
    const double q3 = r2.hi / b.hi;
    const Dd s = quick_two_sum(q1, q2);
    return add(s, { q3, 0.0 });
}

inline Dd sqrt(Dd a) noexcept {
    if (a.hi <= 0.0) return { 0.0, 0.0 };
    const double s0 = std::sqrt(a.hi);
    const Dd sq = two_prod(s0, s0);
    const Dd diff = sub(a, sq);
    const double corr = diff.hi / (2.0 * s0);
    const Dd x1 = quick_two_sum(s0, corr);
    // Second refinement guarantees full 106-bit accuracy
    const Dd r = sub(a, mul(x1, x1));
    return add(x1, div(r, mul_d(x1, 2.0)));
}

// Exact 106-bit sin(r) and cos(r) for |r| <= pi/2 via 16-term Taylor expansion.
inline void sin_cos_small(Dd r, Dd& out_s, Dd& out_c) noexcept {
    const Dd r2 = mul(r, r);
    const Dd nr2 = { -r2.hi, -r2.lo };
    Dd s = r, ts = r;
    Dd c = { 1.0, 0.0 }, tc = { 1.0, 0.0 };
    for (int k = 1; k <= 16; ++k) {
        tc = div(mul(tc, nr2), { double((2 * k - 1) * (2 * k)), 0.0 });
        c = add(c, tc);
        ts = div(mul(ts, nr2), { double((2 * k) * (2 * k + 1)), 0.0 });
        s = add(s, ts);
        if (std::abs(tc.hi) < 1e-34 && std::abs(ts.hi) < 1e-34) break;
    }
    out_s = s;
    out_c = c;
}

// Exact 106-bit sin(pi * u) and cos(pi * u) with exact integer reduction BEFORE multiplying by pi!
inline void sin_cos_pi(Dd u, Dd& out_s, Dd& out_c) noexcept {
    // Reduce u mod 2 using quadrant k = round(2*u) so |u - k/2| <= 0.25 => |angle| <= pi/4!
    const int64_t q = static_cast<int64_t>(std::llround(2.0 * u.hi + 2.0 * u.lo));
    const Dd frac = sub(u, { 0.5 * static_cast<double>(q), 0.0 });
    const Dd r = mul(frac, kPi);
    Dd sr, cr;
    sin_cos_small(r, sr, cr);
    switch (q & 3) {
        case 0: out_s = sr; out_c = cr; break;
        case 1: out_s = cr; out_c = { -sr.hi, -sr.lo }; break;
        case 2: out_s = { -sr.hi, -sr.lo }; out_c = { -cr.hi, -cr.lo }; break;
        default: out_s = { -cr.hi, -cr.lo }; out_c = sr; break;
    }
}

inline Dd sinc(Dd u) noexcept {
    if (std::abs(u.hi) < 1e-17) return { 1.0, 0.0 };
    Dd s, c;
    sin_cos_pi(u, s, c);
    return div(s, mul(kPi, u));
}

inline const std::array<Dd, 128>& inv_k2_table() noexcept {
    static const auto tbl = [] {
        std::array<Dd, 128> t{};
        for (size_t k = 1; k < t.size(); ++k) {
            t[k] = div({ 1.0, 0.0 }, { static_cast<double>(k * k), 0.0 });
        }
        return t;
    }();
    return tbl;
}

inline Dd bessel_i0(Dd x) noexcept {
    const auto& inv_k2 = inv_k2_table();
    const Dd y = mul_d(mul(x, x), 0.25);
    Dd sum = { 1.0, 0.0 };
    Dd term = { 1.0, 0.0 };
    for (size_t k = 1; k < inv_k2.size(); ++k) {
        term = mul(mul(term, y), inv_k2[k]);
        sum = add(sum, term);
        if (term.hi <= sum.hi * 1e-33) break;
    }
    return sum;
}

// Runtime AVX-512F+DQ availability check (safe on AVX2-only CPUs compiled with -march=x86-64-v3)
inline bool avx512_available() noexcept {
#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__clang__) || defined(__GNUC__))
    static const bool ok = __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq");
    return ok;
#else
    return false;
#endif
}

#if defined(__x86_64__) || defined(_M_X64)
inline void vtwo_sum_256(__m256d a, __m256d b, __m256d& s, __m256d& e) noexcept {
    s = _mm256_add_pd(a, b);
    const __m256d v = _mm256_sub_pd(s, a);
    e = _mm256_add_pd(_mm256_sub_pd(a, _mm256_sub_pd(s, v)), _mm256_sub_pd(b, v));
}

inline void vdd_add_256(__m256d ah, __m256d al, __m256d bh, __m256d bl,
                        __m256d& sh, __m256d& sl) noexcept {
    __m256d s, e;
    vtwo_sum_256(ah, bh, s, e);
    const __m256d t = _mm256_add_pd(_mm256_add_pd(al, bl), e);
    sh = _mm256_add_pd(s, t);
    sl = _mm256_sub_pd(t, _mm256_sub_pd(sh, s));
}

inline void vdd_sub_256(__m256d ah, __m256d al, __m256d bh, __m256d bl,
                        __m256d& sh, __m256d& sl) noexcept {
    const __m256d nz = _mm256_set1_pd(-0.0);
    vdd_add_256(ah, al, _mm256_xor_pd(bh, nz), _mm256_xor_pd(bl, nz), sh, sl);
}

inline void vdd_mul_256(__m256d ah, __m256d al, __m256d bh, __m256d bl,
                        __m256d& ph, __m256d& pl) noexcept {
    const __m256d p = _mm256_mul_pd(ah, bh);
    const __m256d e = _mm256_fmadd_pd(ah, bl, _mm256_fmadd_pd(al, bh, _mm256_fmsub_pd(ah, bh, p)));
    ph = _mm256_add_pd(p, e);
    pl = _mm256_sub_pd(e, _mm256_sub_pd(ph, p));
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
inline void vtwo_sum_512(__m512d a, __m512d b, __m512d& s, __m512d& e) noexcept {
    s = _mm512_add_pd(a, b);
    const __m512d v = _mm512_sub_pd(s, a);
    e = _mm512_add_pd(_mm512_sub_pd(a, _mm512_sub_pd(s, v)), _mm512_sub_pd(b, v));
}

__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
inline void vdd_add_512(__m512d ah, __m512d al, __m512d bh, __m512d bl,
                        __m512d& sh, __m512d& sl) noexcept {
    __m512d s, e;
    vtwo_sum_512(ah, bh, s, e);
    const __m512d t = _mm512_add_pd(_mm512_add_pd(al, bl), e);
    sh = _mm512_add_pd(s, t);
    sl = _mm512_sub_pd(t, _mm512_sub_pd(sh, s));
}

__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
inline void vdd_sub_512(__m512d ah, __m512d al, __m512d bh, __m512d bl,
                        __m512d& sh, __m512d& sl) noexcept {
    const __m512d zero = _mm512_setzero_pd();
    vdd_add_512(ah, al, _mm512_sub_pd(zero, bh), _mm512_sub_pd(zero, bl), sh, sl);
}

__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
inline void vdd_mul_512(__m512d ah, __m512d al, __m512d bh, __m512d bl,
                        __m512d& ph, __m512d& pl) noexcept {
    const __m512d p = _mm512_mul_pd(ah, bh);
    const __m512d e = _mm512_fmadd_pd(ah, bl, _mm512_fmadd_pd(al, bh, _mm512_fmsub_pd(ah, bh, p)));
    ph = _mm512_add_pd(p, e);
    pl = _mm512_sub_pd(e, _mm512_sub_pd(ph, p));
}

__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
static void fft_stage_512(double* rh, double* rl, double* ih, double* il,
                          const double* wrh, const double* wrl, const double* wih, const double* wil,
                          size_t size, size_t half) noexcept {
    const size_t step = half * 2;
    for (size_t i = 0; i < size; i += step) {
        for (size_t j = 0; j < half; j += 8) {
            const size_t p0 = i + j;
            const size_t p1 = p0 + half;
            const __m512d wh = _mm512_loadu_pd(wrh + j), wl = _mm512_loadu_pd(wrl + j);
            const __m512d yh = _mm512_loadu_pd(wih + j), yl = _mm512_loadu_pd(wil + j);
            const __m512d vrh = _mm512_loadu_pd(rh + p1), vrl = _mm512_loadu_pd(rl + p1);
            const __m512d vih = _mm512_loadu_pd(ih + p1), vil = _mm512_loadu_pd(il + p1);

            __m512d a1h, a1l, a2h, a2l, b1h, b1l, b2h, b2l;
            vdd_mul_512(wh, wl, vrh, vrl, a1h, a1l);
            vdd_mul_512(yh, yl, vih, vil, a2h, a2l);
            vdd_mul_512(wh, wl, vih, vil, b1h, b1l);
            vdd_mul_512(yh, yl, vrh, vrl, b2h, b2l);

            __m512d trh, trl, tih, til;
            vdd_sub_512(a1h, a1l, a2h, a2l, trh, trl);
            vdd_add_512(b1h, b1l, b2h, b2l, tih, til);

            const __m512d urh = _mm512_loadu_pd(rh + p0), url = _mm512_loadu_pd(rl + p0);
            const __m512d uih = _mm512_loadu_pd(ih + p0), uil = _mm512_loadu_pd(il + p0);
            __m512d orh, orl, oih, oil;
            vdd_add_512(urh, url, trh, trl, orh, orl);
            vdd_add_512(uih, uil, tih, til, oih, oil);
            _mm512_storeu_pd(rh + p0, orh); _mm512_storeu_pd(rl + p0, orl);
            _mm512_storeu_pd(ih + p0, oih); _mm512_storeu_pd(il + p0, oil);

            vdd_sub_512(urh, url, trh, trl, orh, orl);
            vdd_sub_512(uih, uil, tih, til, oih, oil);
            _mm512_storeu_pd(rh + p1, orh); _mm512_storeu_pd(rl + p1, orl);
            _mm512_storeu_pd(ih + p1, oih); _mm512_storeu_pd(il + p1, oil);
        }
    }
}

__attribute__((target("avx512f,avx512dq,avx512vl,fma")))
static size_t accumulate_dd_512(double* srh, double* srl, double* sih, double* sil,
                                const double* hrh, const double* hrl, const double* hih, const double* hil,
                                const double* xrh, const double* xrl, const double* xih, const double* xil,
                                size_t bins) noexcept {
    size_t j = 0;
    for (; j + 8 <= bins; j += 8) {
        const __m512d a_rh = _mm512_loadu_pd(hrh + j), a_rl = _mm512_loadu_pd(hrl + j);
        const __m512d a_ih = _mm512_loadu_pd(hih + j), a_il = _mm512_loadu_pd(hil + j);
        const __m512d b_rh = _mm512_loadu_pd(xrh + j), b_rl = _mm512_loadu_pd(xrl + j);
        const __m512d b_ih = _mm512_loadu_pd(xih + j), b_il = _mm512_loadu_pd(xil + j);

        __m512d p1h, p1l, p2h, p2l, q1h, q1l, q2h, q2l;
        vdd_mul_512(a_rh, a_rl, b_rh, b_rl, p1h, p1l);
        vdd_mul_512(a_ih, a_il, b_ih, b_il, p2h, p2l);
        vdd_mul_512(a_rh, a_rl, b_ih, b_il, q1h, q1l);
        vdd_mul_512(a_ih, a_il, b_rh, b_rl, q2h, q2l);

        __m512d prh, prl, pih, pil;
        vdd_sub_512(p1h, p1l, p2h, p2l, prh, prl);
        vdd_add_512(q1h, q1l, q2h, q2l, pih, pil);

        __m512d nrh, nrl, nih, nil;
        vdd_add_512(_mm512_loadu_pd(srh + j), _mm512_loadu_pd(srl + j), prh, prl, nrh, nrl);
        vdd_add_512(_mm512_loadu_pd(sih + j), _mm512_loadu_pd(sil + j), pih, pil, nih, nil);
        _mm512_storeu_pd(srh + j, nrh); _mm512_storeu_pd(srl + j, nrl);
        _mm512_storeu_pd(sih + j, nih); _mm512_storeu_pd(sil + j, nil);
    }
    return j;
}
#endif
#endif

} // namespace dd_ops

// Contiguous SoA 106-bit complex MAC: sum[0..bins) += h[0..bins) * x[0..bins)
inline void accumulate_dd_complex_soa(double* srh, double* srl, double* sih, double* sil,
                                      const double* hrh, const double* hrl, const double* hih, const double* hil,
                                      const double* xrh, const double* xrl, const double* xih, const double* xil,
                                      size_t bins) noexcept {
    size_t j = 0;
#if defined(__x86_64__) || defined(_M_X64)
#if defined(__clang__) || defined(__GNUC__)
    if (dd_ops::avx512_available()) {
        j = dd_ops::accumulate_dd_512(srh, srl, sih, sil, hrh, hrl, hih, hil, xrh, xrl, xih, xil, bins);
    }
#endif
    for (; j + 4 <= bins; j += 4) {
        const __m256d a_rh = _mm256_loadu_pd(hrh + j), a_rl = _mm256_loadu_pd(hrl + j);
        const __m256d a_ih = _mm256_loadu_pd(hih + j), a_il = _mm256_loadu_pd(hil + j);
        const __m256d b_rh = _mm256_loadu_pd(xrh + j), b_rl = _mm256_loadu_pd(xrl + j);
        const __m256d b_ih = _mm256_loadu_pd(xih + j), b_il = _mm256_loadu_pd(xil + j);

        __m256d p1h, p1l, p2h, p2l, q1h, q1l, q2h, q2l;
        dd_ops::vdd_mul_256(a_rh, a_rl, b_rh, b_rl, p1h, p1l);
        dd_ops::vdd_mul_256(a_ih, a_il, b_ih, b_il, p2h, p2l);
        dd_ops::vdd_mul_256(a_rh, a_rl, b_ih, b_il, q1h, q1l);
        dd_ops::vdd_mul_256(a_ih, a_il, b_rh, b_rl, q2h, q2l);

        __m256d prh, prl, pih, pil;
        dd_ops::vdd_sub_256(p1h, p1l, p2h, p2l, prh, prl);
        dd_ops::vdd_add_256(q1h, q1l, q2h, q2l, pih, pil);

        __m256d nrh, nrl, nih, nil;
        dd_ops::vdd_add_256(_mm256_loadu_pd(srh + j), _mm256_loadu_pd(srl + j), prh, prl, nrh, nrl);
        dd_ops::vdd_add_256(_mm256_loadu_pd(sih + j), _mm256_loadu_pd(sil + j), pih, pil, nih, nil);
        _mm256_storeu_pd(srh + j, nrh); _mm256_storeu_pd(srl + j, nrl);
        _mm256_storeu_pd(sih + j, nih); _mm256_storeu_pd(sil + j, nil);
    }
#endif
    for (; j < bins; ++j) {
        const Dd ar{ hrh[j], hrl[j] }, ai{ hih[j], hil[j] };
        const Dd br{ xrh[j], xrl[j] }, bi{ xih[j], xil[j] };
        const Dd pr = dd_ops::sub(dd_ops::mul(ar, br), dd_ops::mul(ai, bi));
        const Dd pi = dd_ops::add(dd_ops::mul(ar, bi), dd_ops::mul(ai, br));
        const Dd nr = dd_ops::add({ srh[j], srl[j] }, pr);
        const Dd ni = dd_ops::add({ sih[j], sil[j] }, pi);
        srh[j] = nr.hi; srl[j] = nr.lo;
        sih[j] = ni.hi; sil[j] = ni.lo;
    }
}

// 106-bit Double-Double SoA Radix-2 FFT with exact 106-bit twiddle factors and AVX-512 / AVX2 SIMD.
class DdFftPlan {
public:
    explicit DdFftPlan(size_t size) : size_(size), indices_(size) {
        if (!std::has_single_bit(size)) throw std::invalid_argument("DD FFT size must be power of two");
        for (size_t i = 1; i < size; ++i)
            indices_[i] = (indices_[i >> 1] >> 1) | ((i & 1) ? (size >> 1) : 0);
        const size_t total = size ? size - 1 : 0;
        wrh_.resize(total); wrl_.resize(total);
        wih_.resize(total); wil_.resize(total);
        for (size_t half = 1; half < size; half *= 2) {
            const Dd inv_half = dd_ops::div({ 1.0, 0.0 }, { static_cast<double>(half), 0.0 });
            for (size_t i = 0; i < half; ++i) {
                const Dd u = dd_ops::mul_d(inv_half, -static_cast<double>(i));
                Dd s, c;
                dd_ops::sin_cos_pi(u, s, c);
                const size_t idx = half - 1 + i;
                wrh_[idx] = c.hi; wrl_[idx] = c.lo;
                wih_[idx] = s.hi; wil_[idx] = s.lo;
            }
        }
    }

    void apply(DdComplexSoA& a, bool inverse = false) const noexcept {
        const size_t n = size_;
        double* rh = a.rh.data(); double* rl = a.rl.data();
        double* ih = a.ih.data(); double* il = a.il.data();
        for (size_t i = 0; i < n; ++i) {
            const size_t j = indices_[i];
            if (j > i) {
                std::swap(rh[i], rh[j]); std::swap(rl[i], rl[j]);
                std::swap(ih[i], ih[j]); std::swap(il[i], il[j]);
            }
        }
        if (inverse) {
            for (size_t i = 0; i < n; ++i) { ih[i] = -ih[i]; il[i] = -il[i]; }
        }

        // Stage half = 1 (w = 1 + 0i, zero multiplications)
        for (size_t i = 0; i < n; i += 2) {
            const Dd ur{ rh[i], rl[i] }, ui{ ih[i], il[i] };
            const Dd vr{ rh[i + 1], rl[i + 1] }, vi{ ih[i + 1], il[i + 1] };
            const Dd sr = dd_ops::add(ur, vr), si = dd_ops::add(ui, vi);
            const Dd dr = dd_ops::sub(ur, vr), di = dd_ops::sub(ui, vi);
            rh[i] = sr.hi; rl[i] = sr.lo; ih[i] = si.hi; il[i] = si.lo;
            rh[i + 1] = dr.hi; rl[i + 1] = dr.lo; ih[i + 1] = di.hi; il[i + 1] = di.lo;
        }
        // Stage half = 2 (w0 = 1, w1 = -i, zero multiplications)
        if (n >= 4) {
            for (size_t i = 0; i < n; i += 4) {
                // j = 0: w = 1
                {
                    const Dd ur{ rh[i], rl[i] }, ui{ ih[i], il[i] };
                    const Dd vr{ rh[i + 2], rl[i + 2] }, vi{ ih[i + 2], il[i + 2] };
                    const Dd sr = dd_ops::add(ur, vr), si = dd_ops::add(ui, vi);
                    const Dd dr = dd_ops::sub(ur, vr), di = dd_ops::sub(ui, vi);
                    rh[i] = sr.hi; rl[i] = sr.lo; ih[i] = si.hi; il[i] = si.lo;
                    rh[i + 2] = dr.hi; rl[i + 2] = dr.lo; ih[i + 2] = di.hi; il[i + 2] = di.lo;
                }
                // j = 1: w = -i => w * (vr + i*vi) = vi - i*vr
                {
                    const Dd ur{ rh[i + 1], rl[i + 1] }, ui{ ih[i + 1], il[i + 1] };
                    const Dd tr{ ih[i + 3], il[i + 3] }, ti{ -rh[i + 3], -rl[i + 3] };
                    const Dd sr = dd_ops::add(ur, tr), si = dd_ops::add(ui, ti);
                    const Dd dr = dd_ops::sub(ur, tr), di = dd_ops::sub(ui, ti);
                    rh[i + 1] = sr.hi; rl[i + 1] = sr.lo; ih[i + 1] = si.hi; il[i + 1] = si.lo;
                    rh[i + 3] = dr.hi; rl[i + 3] = dr.lo; ih[i + 3] = di.hi; il[i + 3] = di.lo;
                }
            }
        }

        const bool use_512 = dd_ops::avx512_available();
        for (size_t half = 4; half < n; half *= 2) {
            const size_t woff = half - 1;
            const double* wrh = wrh_.data() + woff;
            const double* wrl = wrl_.data() + woff;
            const double* wih = wih_.data() + woff;
            const double* wil = wil_.data() + woff;
#if defined(__x86_64__) || defined(_M_X64)
#if defined(__clang__) || defined(__GNUC__)
            if (use_512 && half >= 8) {
                dd_ops::fft_stage_512(rh, rl, ih, il, wrh, wrl, wih, wil, n, half);
                continue;
            }
#endif
            const size_t step = half * 2;
            for (size_t i = 0; i < n; i += step) {
                for (size_t j = 0; j < half; j += 4) {
                    const size_t p0 = i + j;
                    const size_t p1 = p0 + half;
                    const __m256d wh = _mm256_loadu_pd(wrh + j), wl = _mm256_loadu_pd(wrl + j);
                    const __m256d yh = _mm256_loadu_pd(wih + j), yl = _mm256_loadu_pd(wil + j);
                    const __m256d vrh = _mm256_loadu_pd(rh + p1), vrl = _mm256_loadu_pd(rl + p1);
                    const __m256d vih = _mm256_loadu_pd(ih + p1), vil = _mm256_loadu_pd(il + p1);

                    __m256d a1h, a1l, a2h, a2l, b1h, b1l, b2h, b2l;
                    dd_ops::vdd_mul_256(wh, wl, vrh, vrl, a1h, a1l);
                    dd_ops::vdd_mul_256(yh, yl, vih, vil, a2h, a2l);
                    dd_ops::vdd_mul_256(wh, wl, vih, vil, b1h, b1l);
                    dd_ops::vdd_mul_256(yh, yl, vrh, vrl, b2h, b2l);

                    __m256d trh, trl, tih, til;
                    dd_ops::vdd_sub_256(a1h, a1l, a2h, a2l, trh, trl);
                    dd_ops::vdd_add_256(b1h, b1l, b2h, b2l, tih, til);

                    const __m256d urh = _mm256_loadu_pd(rh + p0), url = _mm256_loadu_pd(rl + p0);
                    const __m256d uih = _mm256_loadu_pd(ih + p0), uil = _mm256_loadu_pd(il + p0);
                    __m256d orh, orl, oih, oil;
                    dd_ops::vdd_add_256(urh, url, trh, trl, orh, orl);
                    dd_ops::vdd_add_256(uih, uil, tih, til, oih, oil);
                    _mm256_storeu_pd(rh + p0, orh); _mm256_storeu_pd(rl + p0, orl);
                    _mm256_storeu_pd(ih + p0, oih); _mm256_storeu_pd(il + p0, oil);

                    dd_ops::vdd_sub_256(urh, url, trh, trl, orh, orl);
                    dd_ops::vdd_sub_256(uih, uil, tih, til, oih, oil);
                    _mm256_storeu_pd(rh + p1, orh); _mm256_storeu_pd(rl + p1, orl);
                    _mm256_storeu_pd(ih + p1, oih); _mm256_storeu_pd(il + p1, oil);
                }
            }
#else
            (void)use_512;
            const size_t step = half * 2;
            for (size_t i = 0; i < n; i += step) {
                for (size_t j = 0; j < half; ++j) {
                    const size_t p0 = i + j, p1 = p0 + half;
                    const Dd wr{ wrh[j], wrl[j] }, wi{ wih[j], wil[j] };
                    const Dd vr{ rh[p1], rl[p1] }, vi{ ih[p1], il[p1] };
                    const Dd tr = dd_ops::sub(dd_ops::mul(wr, vr), dd_ops::mul(wi, vi));
                    const Dd ti = dd_ops::add(dd_ops::mul(wr, vi), dd_ops::mul(wi, vr));
                    const Dd ur{ rh[p0], rl[p0] }, ui{ ih[p0], il[p0] };
                    const Dd or0 = dd_ops::add(ur, tr), oi0 = dd_ops::add(ui, ti);
                    const Dd or1 = dd_ops::sub(ur, tr), oi1 = dd_ops::sub(ui, ti);
                    rh[p0] = or0.hi; rl[p0] = or0.lo; ih[p0] = oi0.hi; il[p0] = oi0.lo;
                    rh[p1] = or1.hi; rl[p1] = or1.lo; ih[p1] = oi1.hi; il[p1] = oi1.lo;
                }
            }
#endif
        }

        if (inverse) {
            // Exact power-of-two scaling (zero rounding error in IEEE 754 exponent!)
            const double scale = 1.0 / static_cast<double>(n);
            for (size_t i = 0; i < n; ++i) {
                rh[i] *= scale; rl[i] *= scale;
                ih[i] = -ih[i] * scale; il[i] = -il[i] * scale;
            }
        }
    }

private:
    size_t size_;
    std::vector<size_t> indices_;
    std::vector<double> wrh_, wrl_, wih_, wil_;
};

// True 106-bit multi-threaded prototype kernel generator (supports WTA ultra-sharp & Kaiser).
inline std::vector<Dd> long_kernel_dd(unsigned taps, unsigned upsampling, double beta, Band band) {
    std::vector<Dd> h(taps);
    const size_t center = taps / 2;
    const double rolloff = (band == Band::wta) ? std::max(4.0, beta * 0.545) : std::max(4.0, beta * 0.60);
    const Dd num = (band == Band::apodizing) ? Dd{ 0.471, 0.0 } : Dd{ 0.5, 0.0 };
    const Dd cutoff = dd_ops::sub(dd_ops::div(num, { static_cast<double>(upsampling), 0.0 }),
                                  dd_ops::div({ rolloff, 0.0 }, { static_cast<double>(taps), 0.0 }));
    const Dd two_cut = dd_ops::mul_d(cutoff, 2.0);
    const Dd dd_beta{ beta, 0.0 };
    const Dd inv_norm = dd_ops::div({ 1.0, 0.0 }, dd_ops::bessel_i0(dd_beta));
    const Dd inv_center = dd_ops::div({ 1.0, 0.0 }, { static_cast<double>(center), 0.0 });

    const unsigned hw = std::thread::hardware_concurrency();
    const unsigned n_threads = std::clamp(hw ? hw : 4u, 1u, 8u);
    std::vector<Dd> partial_dc(n_threads);
    std::vector<std::thread> workers;
    workers.reserve(n_threads > 1 ? n_threads - 1 : 0);

    const auto worker = [&](unsigned tid) {
        const size_t total = center + 1;
        const size_t k_lo = (total * tid) / n_threads;
        const size_t k_hi = (total * (tid + 1)) / n_threads;
        Dd acc{ 0.0, 0.0 };
        // Sum outer-to-inner for optimal numerical conditioning
        for (size_t k = k_hi; k-- > k_lo;) {
            const Dd x = dd_ops::mul_d(inv_center, static_cast<double>(k));
            const Dd rad = dd_ops::sub({ 1.0, 0.0 }, dd_ops::mul(x, x));
            const Dd arg = dd_ops::mul(dd_beta, dd_ops::sqrt(rad.hi > 0.0 ? rad : Dd{ 0.0, 0.0 }));
            const Dd w = dd_ops::mul(dd_ops::bessel_i0(arg), inv_norm);
            const Dd s = dd_ops::sinc(dd_ops::mul_d(two_cut, static_cast<double>(k)));
            const Dd v = dd_ops::mul(dd_ops::mul(two_cut, s), w);
            h[center + k] = h[center - k] = v;
            acc = dd_ops::add(acc, k == 0 ? v : dd_ops::mul_d(v, 2.0));
        }
        partial_dc[tid] = acc;
    };

    for (unsigned t = 1; t < n_threads; ++t) workers.emplace_back(worker, t);
    worker(0);
    for (auto& w : workers) w.join();

    Dd dc{ 0.0, 0.0 };
    for (const Dd& p : partial_dc) dc = dd_ops::add(dc, p);
    const Dd scale = dd_ops::div({ static_cast<double>(upsampling), 0.0 }, dc);
    for (auto& v : h) v = dd_ops::mul(v, scale);
    return h;
}

// Exact 106-bit halfband filter coefficients for post-NUPOLS DoubleRate cascades.
inline std::vector<Dd> halfband_pairs_dd(unsigned pairs, double beta) {
    const Dd dd_beta{ beta, 0.0 };
    const Dd inv_norm = dd_ops::div({ 1.0, 0.0 }, dd_ops::bessel_i0(dd_beta));
    const Dd inv_span = dd_ops::div({ 1.0, 0.0 }, { static_cast<double>(pairs) + 0.5, 0.0 });
    std::vector<Dd> coeffs(pairs);
    Dd sum{ 0.0, 0.0 };
    for (unsigned j = 0; j < pairs; ++j) {
        const Dd dist{ static_cast<double>(j) + 0.5 - static_cast<double>(pairs), 0.0 };
        const Dd x = dd_ops::mul(dist, inv_span);
        const Dd rad = dd_ops::sub({ 1.0, 0.0 }, dd_ops::mul(x, x));
        const Dd w = dd_ops::mul(dd_ops::bessel_i0(dd_ops::mul(dd_beta, dd_ops::sqrt(rad))), inv_norm);
        coeffs[j] = dd_ops::mul(w, dd_ops::sinc(dist));
        sum = dd_ops::add(sum, dd_ops::mul_d(coeffs[j], 2.0));
    }
    const Dd inv_sum = dd_ops::div({ 1.0, 0.0 }, sum);
    for (auto& c : coeffs) c = dd_ops::mul(c, inv_sum);
    return coeffs;
}

} // namespace dsd
