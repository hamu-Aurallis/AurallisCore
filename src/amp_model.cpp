#include "amp_model.hpp"
#include "dsp.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <sstream>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace dsd {
namespace {
constexpr double pi = std::numbers::pi_v<double>;

double finite_or_zero(double sample) noexcept {
    return std::isfinite(sample) ? sample : 0.0;
}

double smooth_factor(double seconds, unsigned rate) noexcept {
    return -std::expm1(-1.0 / (seconds * static_cast<double>(rate)));
}

double lp_alpha(double hz, unsigned rate) noexcept {
    return -std::expm1(-2.0 * pi * hz / static_cast<double>(rate));
}

double amp_bessel_i0(double x) noexcept {
    double sum = 1.0, term = 1.0;
    const double x2 = 0.25 * x * x;
    for (int k = 1; k <= 40; ++k) {
        term *= x2 / (double(k) * double(k));
        sum += term;
        if (term < 1e-16 * sum) break;
    }
    return sum;
}

double amp_sinc(double x) noexcept {
    return std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
}

// SIMD 2x symmetric halfband interpolator (> 215 dB image rejection, exact integer group delay P input frames)
class HalfbandUp2x {
public:
    void init(unsigned pairs, double beta) {
        pairs_ = pairs;
        coeffs_.resize(pairs);
        const double norm = amp_bessel_i0(beta);
        double sum = 0.0;
        for (unsigned j = 0; j < pairs; ++j) {
            const double dist = double(j) + 0.5 - double(pairs);
            const double x = dist / (double(pairs) + 0.5);
            coeffs_[j] = amp_bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - x * x))) / norm * amp_sinc(dist);
            sum += 2.0 * coeffs_[j];
        }
        for (double& w : coeffs_) w /= sum;
        reset();
    }

    void reset() noexcept {
        hist_.assign(2u * pairs_ - 1u, Frame{0.0, 0.0});
    }

    void run(const Frame* in, size_t n, std::vector<Frame>& out) noexcept {
        if (n == 0) { out.clear(); return; }
        const size_t hlen = 2u * pairs_ - 1u;
        scratch_.resize(hlen + n);
        std::copy(hist_.begin(), hist_.end(), scratch_.begin());
        std::copy_n(in, n, scratch_.begin() + static_cast<std::ptrdiff_t>(hlen));
        out.resize(2u * n);

        const double* c = coeffs_.data();
        const unsigned P = pairs_;
        size_t i = 0;
#if defined(__aarch64__)
        for (; i + 1 < n; i += 2) {
            const Frame* p = scratch_.data() + i;
            out[2 * i] = p[P - 1];
            out[2 * i + 2] = p[P];
            float64x2_t sum0 = vdupq_n_f64(0.0);
            float64x2_t sum1 = vdupq_n_f64(0.0);
            for (unsigned j = 0; j < P; ++j) {
                const float64x2_t cv = vdupq_n_f64(c[j]);
                const float64x2_t pair0 = vaddq_f64(vld1q_f64(&p[j].l), vld1q_f64(&p[2 * P - 1 - j].l));
                const float64x2_t pair1 = vaddq_f64(vld1q_f64(&p[j + 1].l), vld1q_f64(&p[2 * P - j].l));
                sum0 = vfmaq_f64(sum0, pair0, cv);
                sum1 = vfmaq_f64(sum1, pair1, cv);
            }
            vst1q_f64(&out[2 * i + 1].l, sum0);
            vst1q_f64(&out[2 * i + 3].l, sum1);
        }
        if (i < n) {
            const Frame* p = scratch_.data() + i;
            out[2 * i] = p[P - 1];
            float64x2_t sum = vdupq_n_f64(0.0);
            for (unsigned j = 0; j < P; ++j) {
                const float64x2_t pair = vaddq_f64(vld1q_f64(&p[j].l), vld1q_f64(&p[2 * P - 1 - j].l));
                sum = vfmaq_n_f64(sum, pair, c[j]);
            }
            vst1q_f64(&out[2 * i + 1].l, sum);
        }
#elif defined(__x86_64__) || defined(_M_X64)
        for (; i + 1 < n; i += 2) {
            const Frame* p = scratch_.data() + i;
            out[2 * i] = p[P - 1];
            out[2 * i + 2] = p[P];
            __m256d sum = _mm256_setzero_pd();
            for (unsigned j = 0; j < P; ++j) {
                const __m256d pair = _mm256_add_pd(_mm256_loadu_pd(&p[j].l), _mm256_loadu_pd(&p[2 * P - 1 - j].l));
                sum = _mm256_fmadd_pd(pair, _mm256_set1_pd(c[j]), sum);
            }
            _mm_storeu_pd(&out[2 * i + 1].l, _mm256_castpd256_pd128(sum));
            _mm_storeu_pd(&out[2 * i + 3].l, _mm256_extractf128_pd(sum, 1));
        }
        if (i < n) {
            const Frame* p = scratch_.data() + i;
            out[2 * i] = p[P - 1];
            __m128d sum = _mm_setzero_pd();
            for (unsigned j = 0; j < P; ++j) {
                const __m128d pair = _mm_add_pd(_mm_loadu_pd(&p[j].l), _mm_loadu_pd(&p[2 * P - 1 - j].l));
                sum = _mm_fmadd_pd(pair, _mm_set1_pd(c[j]), sum);
            }
            _mm_storeu_pd(&out[2 * i + 1].l, sum);
        }
#else
        for (; i < n; ++i) {
            const Frame* p = scratch_.data() + i;
            out[2 * i] = p[P - 1];
            double sl = 0.0, sr = 0.0;
            for (unsigned j = 0; j < P; ++j) {
                sl += (p[j].l + p[2 * P - 1 - j].l) * c[j];
                sr += (p[j].r + p[2 * P - 1 - j].r) * c[j];
            }
            out[2 * i + 1] = {sl, sr};
        }
#endif
        std::copy_n(scratch_.end() - static_cast<std::ptrdiff_t>(hlen), hlen, hist_.begin());
    }

private:
    unsigned pairs_ = 0;
    std::vector<double> coeffs_;
    std::vector<Frame> hist_, scratch_;
};

// Matching SIMD 2:1 symmetric halfband decimator:
// Combined with HalfbandUp2x(P), total Up->Down group delay is EXACTLY (2*P - 1) integer low-rate frames.
class HalfbandDown2x {
public:
    void init(unsigned pairs, double beta) {
        pairs_ = pairs;
        coeffs_.resize(pairs);
        const double norm = amp_bessel_i0(beta);
        double sum = 0.0;
        for (unsigned j = 0; j < pairs; ++j) {
            const double dist = double(j) + 0.5 - double(pairs);
            const double x = dist / (double(pairs) + 0.5);
            coeffs_[j] = amp_bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - x * x))) / norm * amp_sinc(dist);
            sum += 2.0 * coeffs_[j];
        }
        for (double& w : coeffs_) w = 0.5 * (w / sum);
        reset();
    }

    void reset() noexcept {
        hist_.assign(4u * pairs_ - 3u, Frame{0.0, 0.0});
    }

    void run(const Frame* in2x, size_t n_out, Frame* out) noexcept {
        if (n_out == 0) return;
        const size_t hlen = 4u * pairs_ - 3u;
        scratch_.resize(hlen + 2u * n_out);
        std::copy(hist_.begin(), hist_.end(), scratch_.begin());
        std::copy_n(in2x, 2u * n_out, scratch_.begin() + static_cast<std::ptrdiff_t>(hlen));

        const unsigned P = pairs_;
        const size_t center = 2u * P - 1u;
        const size_t span_last = 4u * P - 2u;
        const double* c = coeffs_.data();

        for (size_t i = 0; i < n_out; ++i) {
            const Frame* w = scratch_.data() + 2u * i;
#if defined(__aarch64__)
            float64x2_t acc0 = vmulq_n_f64(vld1q_f64(&w[center].l), 0.5);
            float64x2_t acc1 = vdupq_n_f64(0.0);
            unsigned j = 0;
            for (; j + 1 < P; j += 2) {
                const size_t a0 = 2u * j, b0 = span_last - 2u * j;
                const size_t a1 = 2u * (j + 1u), b1 = span_last - 2u * (j + 1u);
                const float64x2_t p0 = vaddq_f64(vld1q_f64(&w[a0].l), vld1q_f64(&w[b0].l));
                const float64x2_t p1 = vaddq_f64(vld1q_f64(&w[a1].l), vld1q_f64(&w[b1].l));
                acc0 = vfmaq_n_f64(acc0, p0, c[j]);
                acc1 = vfmaq_n_f64(acc1, p1, c[j + 1u]);
            }
            float64x2_t sum = vaddq_f64(acc0, acc1);
            for (; j < P; ++j) {
                const size_t a = 2u * j, b = span_last - 2u * j;
                sum = vfmaq_n_f64(sum, vaddq_f64(vld1q_f64(&w[a].l), vld1q_f64(&w[b].l)), c[j]);
            }
            vst1q_f64(&out[i].l, sum);
#elif defined(__x86_64__) || defined(_M_X64)
            __m128d acc0 = _mm_mul_pd(_mm_loadu_pd(&w[center].l), _mm_set1_pd(0.5));
            __m128d acc1 = _mm_setzero_pd();
            unsigned j = 0;
            for (; j + 1 < P; j += 2) {
                const size_t a0 = 2u * j, b0 = span_last - 2u * j;
                const size_t a1 = 2u * (j + 1u), b1 = span_last - 2u * (j + 1u);
                const __m128d p0 = _mm_add_pd(_mm_loadu_pd(&w[a0].l), _mm_loadu_pd(&w[b0].l));
                const __m128d p1 = _mm_add_pd(_mm_loadu_pd(&w[a1].l), _mm_loadu_pd(&w[b1].l));
                acc0 = _mm_fmadd_pd(p0, _mm_set1_pd(c[j]), acc0);
                acc1 = _mm_fmadd_pd(p1, _mm_set1_pd(c[j + 1u]), acc1);
            }
            __m128d sum = _mm_add_pd(acc0, acc1);
            for (; j < P; ++j) {
                const size_t a = 2u * j, b = span_last - 2u * j;
                sum = _mm_fmadd_pd(_mm_add_pd(_mm_loadu_pd(&w[a].l), _mm_loadu_pd(&w[b].l)), _mm_set1_pd(c[j]), sum);
            }
            _mm_storeu_pd(&out[i].l, sum);
#else
            double sl = 0.5 * w[center].l;
            double sr = 0.5 * w[center].r;
            for (unsigned j = 0; j < P; ++j) {
                const size_t a = 2u * j, b = span_last - 2u * j;
                sl += (w[a].l + w[b].l) * c[j];
                sr += (w[a].r + w[b].r) * c[j];
            }
            out[i] = {sl, sr};
#endif
        }
        std::copy_n(scratch_.end() - static_cast<std::ptrdiff_t>(hlen), hlen, hist_.begin());
    }

private:
    unsigned pairs_ = 0;
    std::vector<double> coeffs_;
    std::vector<Frame> hist_, scratch_;
};

// Smooth C4 excitation guard: exact identity for |x| <= onset, smooth ceiling beyond.
double soft_limit(double input, double onset, double ceiling) noexcept {
    const double magnitude = std::abs(input);
    if (magnitude <= onset) return input;
    const double width = 2.0 * (ceiling - onset);
    if (magnitude >= onset + width) return std::copysign(ceiling, input);
    const double t = (magnitude - onset) / width;
    const double bend = t * t * t * t * (2.5 + t * (-3.0 + t));
    return std::copysign(onset + width * (t - bend), input);
}

// C-infinity smooth attack/release envelope follower (zero piecewise switching).
double smooth_envelope(double previous, double drive, double attack, double release) noexcept {
    const double d = drive - previous;
    const double w = 0.5 + 0.5 * d / std::sqrt(d * d + 0.0025);
    return previous + d * (release + w * (attack - release));
}

// Cytomic TPT SVF state for unconditional FP64 numerical precision at 352.8 kHz - 3 MHz.
struct TptBellCoeffs {
    double a1 = 0.0, a2 = 0.0, a3 = 0.0, k = 1.0, gain_m = 0.0;
};

struct TptHighShelfCoeffs {
    double a1 = 0.0, a2 = 0.0, a3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
};

TptBellCoeffs design_tpt_bell(double rate, double fc, double db_gain, double q) noexcept {
    const double a = std::pow(10.0, db_gain / 40.0);
    const double g = std::tan(pi * std::min(fc, 0.45 * rate) / rate);
    const double k = 1.0 / (q * a);
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    return {a1, a2, a3, k, k * (a * a - 1.0)};
}

TptHighShelfCoeffs design_tpt_high_shelf(double rate, double fc, double db_gain) noexcept {
    const double a = std::pow(10.0, db_gain / 40.0);
    const double g = std::tan(pi * std::min(fc, 0.45 * rate) / rate) * std::sqrt(a);
    constexpr double k = std::numbers::sqrt2_v<double>;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    return {a1, a2, a3, a * a, k * a * (1.0 - a), 1.0 - a * a};
}

double run_tpt_bell(const TptBellCoeffs& c, double x, double& ic1, double& ic2) noexcept {
    const double v3 = x - ic2;
    const double v1 = c.a1 * ic1 + c.a2 * v3;
    const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
    ic1 = 2.0 * v1 - ic1;
    ic2 = 2.0 * v2 - ic2;
    return x + c.gain_m * v1;
}

double run_tpt_high_shelf(const TptHighShelfCoeffs& c, double x, double& ic1, double& ic2) noexcept {
    const double v3 = x - ic2;
    const double v1 = c.a1 * ic1 + c.a2 * v3;
    const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
    ic1 = 2.0 * v1 - ic1;
    ic2 = 2.0 * v2 - ic2;
    return c.m0 * x + c.m1 * v1 + c.m2 * v2;
}

bool parse_uint_range(std::string_view token, unsigned lo, unsigned hi, unsigned& out) noexcept {
    if (token.empty()) return false;
    unsigned v = 0;
    const auto* begin = token.data();
    const auto* end = begin + token.size();
    const auto res = std::from_chars(begin, end, v);
    if (res.ec != std::errc{} || res.ptr != end || v < lo || v > hi) return false;
    out = v;
    return true;
}

unsigned choose_os_factor(unsigned rate) noexcept {
    if (rate >= 176400u) return 1u;
    if (rate >= 64000u) return 4u;
    return 8u;
}

} // namespace

// Internal linear-phase polyphase halfband oversampler (4x or 8x, > 210 dB anti-aliasing)
// with zero-multiply integer-delay bypass ring and automatic history pre-warming on live OFF->ON.
struct TubeAmpStage::Oversampler {
    static constexpr size_t kHistoryCap = 256u; // power-of-2 > 2 * 79 + 32

    unsigned factor = 4u;
    unsigned delay_samples = 73u;
    bool filters_warm = false;

    HalfbandUp2x up1, up2, up3;
    HalfbandDown2x dn3, dn2, dn1;
    Frame parity_delay{};
    std::vector<Frame> b2, b4, b8, a4, a2;
    std::array<Frame, kHistoryCap> history{};
    size_t hist_write = 0;

    explicit Oversampler(unsigned os_factor) : factor(os_factor) {
        // Stage 1: P1 = 28 (beta = 22.4, > 215 dB)
        // Stage 2: P2 = 18 (beta = 22.0, > 212 dB)
        // Stage 3: P3 = 13 (beta = 21.5, > 210 dB, 8x only)
        up1.init(28, 22.4);
        dn1.init(28, 22.4);
        up2.init(18, 22.0);
        dn2.init(18, 22.0);
        if (factor == 8u) {
            up3.init(13, 21.5);
            dn3.init(13, 21.5);
            // Exact integer delay: (2*28 - 1) + ((2*18 - 1 + 13) / 2) = 55 + 24 = 79 samples
            delay_samples = 79u;
        } else {
            // Exact integer delay: (2*28 - 1) + ((2*18 - 1 + 1) / 2) = 55 + 18 = 73 samples
            delay_samples = 73u;
        }
    }

    void record_history(const Frame* src, size_t n) noexcept {
        for (size_t i = 0; i < n; ++i) {
            history[hist_write] = src[i];
            hist_write = (hist_write + 1u) & (kHistoryCap - 1u);
        }
    }

    // Zero-multiply integer-delay pass-through when Organic Engine is steady-state OFF.
    void bypass_with_delay(std::span<Frame> frames) noexcept {
        filters_warm = false;
        for (auto& f : frames) {
            const Frame clean{finite_or_zero(f.l), finite_or_zero(f.r)};
            const size_t read_idx = (hist_write + kHistoryCap - delay_samples) & (kHistoryCap - 1u);
            const Frame delayed = history[read_idx];
            history[hist_write] = clean;
            hist_write = (hist_write + 1u) & (kHistoryCap - 1u);
            f = delayed;
        }
    }

    // Replay the last 192 frames of history through Up->Down (identity core) so filter states
    // match the exact integer delay line seamlessly on sample 0 of a live OFF->ON transition!
    void prewarm_from_history() noexcept {
        up1.reset(); dn1.reset();
        up2.reset(); dn2.reset();
        if (factor == 8u) { up3.reset(); dn3.reset(); }
        parity_delay = Frame{0.0, 0.0};

        constexpr size_t kWarmLen = 192u;
        std::array<Frame, kWarmLen> warm_in{};
        std::array<Frame, kWarmLen> warm_out{};
        const size_t start = (hist_write + kHistoryCap - kWarmLen) & (kHistoryCap - 1u);
        for (size_t i = 0; i < kWarmLen; ++i) {
            warm_in[i] = history[(start + i) & (kHistoryCap - 1u)];
        }
        up1.run(warm_in.data(), kWarmLen, b2);
        up2.run(b2.data(), b2.size(), b4);
        if (factor == 8u) {
            up3.run(b4.data(), b4.size(), b8);
            a4.resize(b4.size());
            dn3.run(b8.data(), b4.size(), a4.data());
            for (auto& v : a4) { Frame nxt = v; v = parity_delay; parity_delay = nxt; }
            a2.resize(b2.size());
            dn2.run(a4.data(), b2.size(), a2.data());
        } else {
            a2.resize(b2.size());
            dn2.run(b4.data(), b2.size(), a2.data());
            for (auto& v : a2) { Frame nxt = v; v = parity_delay; parity_delay = nxt; }
        }
        dn1.run(a2.data(), kWarmLen, warm_out.data());
        filters_warm = true;
    }
};

bool valid_amp_options(const AmpOptions& options) noexcept {
    const auto m = static_cast<unsigned>(options.mode);
    return m <= static_cast<unsigned>(TubeMode::pure) &&
           options.drive <= 100u &&
           options.iron <= 100u &&
           options.harmonic <= 100u &&
           options.intensity >= 50u &&
           options.intensity <= 400u;
}

const char* tube_mode_name(TubeMode mode) noexcept {
    switch (mode) {
    case TubeMode::warm: return "aura-tube-warm";
    case TubeMode::rich: return "aura-tube-rich";
    case TubeMode::pure: return "aura-classa-pure";
    }
    return "aura-tube-warm";
}

bool parse_tube_mode(std::string_view text, TubeMode& mode) noexcept {
    if (text == "aura-tube-warm" || text == "warm") { mode = TubeMode::warm; return true; }
    if (text == "aura-tube-rich" || text == "rich") { mode = TubeMode::rich; return true; }
    if (text == "aura-classa-pure" || text == "aura-tube-pure" || text == "pure") { mode = TubeMode::pure; return true; }
    return false;
}

std::string format_amp_options(const AmpOptions& options) {
    std::ostringstream os;
    os << (options.enabled ? 1 : 0) << ' '
       << tube_mode_name(options.mode) << ' '
       << options.drive << ' '
       << options.iron << ' '
       << options.harmonic << ' '
       << (options.voicing ? 1 : 0) << ' '
       << options.intensity;
    return os.str();
}

bool parse_amp_options(std::string_view text, AmpOptions& options) noexcept {
    std::array<std::string_view, 7> tokens{};
    size_t count = 0;
    size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n'))
            ++pos;
        if (pos >= text.size()) break;
        const size_t start = pos;
        while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\r' && text[pos] != '\n')
            ++pos;
        if (count >= tokens.size()) return false;
        tokens[count++] = text.substr(start, pos - start);
    }
    if (count != 6 && count != 7) return false;
    unsigned en = 0, drv = 0, irn = 0, harm = 0, voi = 0, inten = 100;
    TubeMode m = TubeMode::warm;
    if (!parse_uint_range(tokens[0], 0, 1, en)) return false;
    if (!parse_tube_mode(tokens[1], m)) return false;
    if (!parse_uint_range(tokens[2], 0, 100, drv)) return false;
    if (!parse_uint_range(tokens[3], 0, 100, irn)) return false;
    if (!parse_uint_range(tokens[4], 0, 100, harm)) return false;
    if (!parse_uint_range(tokens[5], 0, 1, voi)) return false;
    if (count == 7 && !parse_uint_range(tokens[6], 50, 400, inten)) return false;
    options.enabled = (en != 0);
    options.mode = m;
    options.drive = drv;
    options.iron = irn;
    options.harmonic = harm;
    options.voicing = (voi != 0);
    options.intensity = inten;
    return true;
}

void AmpRamp::set(double value, unsigned frames) noexcept {
    if (value == target_ && frames != 0) return;
    target_ = value;
    left_ = frames;
    if (!frames) value_ = value;
    else step_ = (value - value_) / static_cast<double>(frames);
}

double AmpRamp::next() noexcept {
    if (left_) {
        value_ += step_;
        if (!--left_) value_ = target_;
    }
    return value_;
}

TubeAmpStage::ModeProfile TubeAmpStage::profile_for(TubeMode mode) noexcept {
    switch (mode) {
    case TubeMode::warm:
        return {
            /*triode_drive_gain*/ 1.60,
            /*even_gain*/         0.044,
            /*odd_gain*/          0.028,
            /*beta_even*/         0.48,
            /*beta_odd*/          0.65,
            /*miller_hz*/         3200.0,
            /*hf_bleed*/          0.025,
            /*core_hz*/           115.0,
            /*core_leak_hz*/      22.0,
            /*core_drive*/        0.72,
            /*core_dc_bias*/      0.34,
            /*core_eddy_hz*/      2200.0,
            /*core_mix*/          0.16,
            /*cathode_depth*/     0.18,
            /*sag_depth*/         0.16,
            /*voice_lo_hz*/       118.0,
            /*voice_lo_db*/       +0.52,
            /*voice_lo_q*/        0.62,
            /*voice_hi_hz*/       10500.0,
            /*voice_hi_db*/       -0.22
        };
    case TubeMode::rich:
        return {
            /*triode_drive_gain*/ 1.75,
            /*even_gain*/         0.038,
            /*odd_gain*/          0.044,
            /*beta_even*/         0.45,
            /*beta_odd*/          0.78,
            /*miller_hz*/         3600.0,
            /*hf_bleed*/          0.030,
            /*core_hz*/           130.0,
            /*core_leak_hz*/      24.0,
            /*core_drive*/        0.90,
            /*core_dc_bias*/      0.22,
            /*core_eddy_hz*/      2600.0,
            /*core_mix*/          0.20,
            /*cathode_depth*/     0.22,
            /*sag_depth*/         0.20,
            /*voice_lo_hz*/       92.0,
            /*voice_lo_db*/       +0.62,
            /*voice_lo_q*/        0.65,
            /*voice_hi_hz*/       11500.0,
            /*voice_hi_db*/       -0.14
        };
    case TubeMode::pure:
        return {
            /*triode_drive_gain*/ 1.35,
            /*even_gain*/         0.028,
            /*odd_gain*/          0.016,
            /*beta_even*/         0.40,
            /*beta_odd*/          0.50,
            /*miller_hz*/         4200.0,
            /*hf_bleed*/          0.030,
            /*core_hz*/           98.0,
            /*core_leak_hz*/      20.0,
            /*core_drive*/        0.55,
            /*core_dc_bias*/      0.24,
            /*core_eddy_hz*/      3000.0,
            /*core_mix*/          0.10,
            /*cathode_depth*/     0.12,
            /*sag_depth*/         0.10,
            /*voice_lo_hz*/       110.0,
            /*voice_lo_db*/       +0.26,
            /*voice_lo_q*/        0.65,
            /*voice_hi_hz*/       13500.0,
            /*voice_hi_db*/       +0.14
        };
    }
    return profile_for(TubeMode::warm);
}

TubeAmpStage::TubeAmpStage(unsigned rate, const AmpOptions& options)
    : input_rate_(std::max(1u, rate)),
      os_factor_(choose_os_factor(input_rate_)),
      rate_(input_rate_ * os_factor_),
      ramp_frames_(std::max(1u, rate_ / 50u)),
      logical_enabled_(options.enabled),
      dip_fade_len_(std::max(1u, static_cast<unsigned>(static_cast<uint64_t>(input_rate_) * 15u / 1000u))),
      dip_sil_len_(std::max(2u, static_cast<unsigned>(static_cast<uint64_t>(input_rate_) * 40u / 1000u))),
      dip_mid_(dip_fade_len_ + dip_sil_len_ / 2u),
      dip_total_(2u * dip_fade_len_ + dip_sil_len_),
      dc_alpha_(lp_alpha(2.0, rate_)),
      detector_alpha_(lp_alpha(600.0, rate_)),
      cathode_atk_(smooth_factor(0.018, rate_)),
      cathode_rel_(smooth_factor(0.120, rate_)),
      sag_atk_(smooth_factor(0.012, rate_)),
      sag_rel_(smooth_factor(0.180, rate_)) {
    if (os_factor_ > 1u) {
        os_ = std::make_unique<Oversampler>(os_factor_);
        os_delay_samples_ = os_->delay_samples;
        os_->filters_warm = true; // initialized to zero matching zeroed history
    }
    configure_targets(options, 0);
}

TubeAmpStage::~TubeAmpStage() = default;

void TubeAmpStage::set_options(const AmpOptions& options) {
    if (options.enabled != logical_enabled_) {
        logical_enabled_ = options.enabled;
        dip_pending_ = options;
        if (!dip_active_) {
            dip_active_ = true;
            dip_pos_ = 0u;
            dip_switched_ = false;
        } else if (dip_pos_ >= dip_mid_) {
            // Re-toggled during fade-in: return smoothly into silence midpoint to re-switch cleanly
            dip_pos_ = dip_fade_len_;
            dip_switched_ = false;
        }
        return;
    }
    if (dip_active_ && !dip_switched_) {
        dip_pending_ = options;
        return;
    }
    configure_targets(options, ramp_frames_);
}

void TubeAmpStage::update_voicing_filters(const ModeProfile& p) noexcept {
    (void)p;
}

void TubeAmpStage::configure_targets(const AmpOptions& options, unsigned ramp) noexcept {
    mode_ = options.mode;
    const auto p = profile_for(options.mode);
    const bool any_effect = options.enabled && (options.drive > 0 || options.iron > 0 || options.voicing);
    const double strength = std::clamp(static_cast<double>(options.intensity) * 0.01, 0.5, 4.0);
    voice_scale_ = 1.0 + 0.55 * (strength - 1.0);
    const double d = static_cast<double>(options.drive) * 0.01;
    const double ir = static_cast<double>(options.iron) * 0.01;
    const double h_pos = static_cast<double>(options.harmonic) * 0.01;
    const double e_bal = 1.35 - 0.60 * h_pos;
    const double o_bal = 0.15 + 1.60 * h_pos;

    wet_mix_.set(any_effect ? 1.0 : 0.0, ramp);
    drive_amt_.set(d, ramp);
    iron_amt_.set(ir, ramp);
    even_weight_.set(p.even_gain * e_bal * strength, ramp);
    odd_weight_.set(p.odd_gain * o_bal * strength, ramp);
    voicing_mix_.set(options.voicing ? 1.0 : 0.0, ramp);
    miller_alpha_.set(lp_alpha(p.miller_hz, rate_), ramp);
    hf_bleed_.set(p.hf_bleed, ramp);
    core_step_.set(2.0 * pi * p.core_hz / static_cast<double>(rate_), ramp);
    core_leak_.set(lp_alpha(p.core_leak_hz, rate_), ramp);
    core_drive_.set(p.core_drive * (1.0 + 0.25 * (strength - 1.0)), ramp);
    core_bias_.set(p.core_dc_bias, ramp);
    core_eddy_.set(lp_alpha(p.core_eddy_hz, rate_), ramp);
    core_mix_.set(p.core_mix * std::min(2.6, 0.35 + 0.65 * strength), ramp);
    triode_gain_.set(p.triode_drive_gain, ramp);
    beta_even_.set(p.beta_even, ramp);
    beta_odd_.set(p.beta_odd, ramp);
    cathode_depth_.set(p.cathode_depth * (1.0 + 0.45 * (strength - 1.0)), ramp);
    sag_depth_.set(p.sag_depth * (1.0 + 0.45 * (strength - 1.0)), ramp);
}

double TubeAmpStage::detect_energy(Channel& ch, double x) const noexcept {
    ch.energy_fast += detector_alpha_ * (x * x - ch.energy_fast);
    ch.energy += detector_alpha_ * (ch.energy_fast - ch.energy);
    return ch.energy;
}

void TubeAmpStage::process_segment(std::span<Frame> frames) noexcept {
    if (frames.empty()) return;
    if (!os_) {
        if (!wet_mix_.active()) return;
        run_core(frames);
        return;
    }

    // Internal 4x / 8x linear-phase polyphase oversampling path (for < 176.4 kHz PCM)
    if (!wet_mix_.active()) {
        os_->bypass_with_delay(frames);
        return;
    }

    if (!os_->filters_warm) {
        os_->prewarm_from_history();
    }
    for (auto& f : frames) {
        f.l = finite_or_zero(f.l);
        f.r = finite_or_zero(f.r);
    }
    os_->record_history(frames.data(), frames.size());

    os_->up1.run(frames.data(), frames.size(), os_->b2);
    os_->up2.run(os_->b2.data(), os_->b2.size(), os_->b4);
    if (os_->factor == 8u) {
        os_->up3.run(os_->b4.data(), os_->b4.size(), os_->b8);
        run_core(os_->b8);
        os_->a4.resize(os_->b4.size());
        os_->dn3.run(os_->b8.data(), os_->b4.size(), os_->a4.data());
        for (auto& v : os_->a4) { Frame nxt = v; v = os_->parity_delay; os_->parity_delay = nxt; }
        os_->a2.resize(os_->b2.size());
        os_->dn2.run(os_->a4.data(), os_->b2.size(), os_->a2.data());
    } else {
        run_core(os_->b4);
        os_->a2.resize(os_->b2.size());
        os_->dn2.run(os_->b4.data(), os_->b2.size(), os_->a2.data());
        for (auto& v : os_->a2) { Frame nxt = v; v = os_->parity_delay; os_->parity_delay = nxt; }
    }
    os_->dn1.run(os_->a2.data(), frames.size(), frames.data());
}

void TubeAmpStage::process(std::span<Frame> frames) noexcept {
    if (frames.empty()) return;
    if (!dip_active_) {
        process_segment(frames);
        return;
    }

    // Relay-style brief mute dip on ON <-> OFF:
    //   [0 .. 15 ms):  smooth cosine-squared fade-out on previous state
    //   [15 .. 55 ms): exact digital silence; at 35 ms midpoint apply new ON/OFF state cleanly
    //   [55 .. 70 ms): smooth cosine-squared fade-in on new state
    size_t offset = 0;
    while (offset < frames.size()) {
        if (!dip_active_) {
            process_segment(frames.subspan(offset));
            break;
        }
        if (!dip_switched_ && dip_pos_ >= dip_mid_) {
            channels_ = {};
            sag_ = 0.0;
            configure_targets(dip_pending_, 0);
            dip_switched_ = true;
        }
        const unsigned next_stop = (!dip_switched_ && dip_pos_ < dip_mid_) ? dip_mid_ : dip_total_;
        const size_t chunk = std::min<size_t>(frames.size() - offset, static_cast<size_t>(next_stop - dip_pos_));
        auto sub = frames.subspan(offset, chunk);
        process_segment(sub);

        for (size_t i = 0; i < chunk; ++i) {
            const unsigned p = dip_pos_ + static_cast<unsigned>(i);
            double g = 1.0;
            if (p < dip_fade_len_) {
                const double t = static_cast<double>(p) / static_cast<double>(dip_fade_len_);
                g = 0.5 * (1.0 + std::cos(pi * t));
            } else if (p < dip_fade_len_ + dip_sil_len_) {
                g = 0.0;
            } else if (p < dip_total_) {
                const double t = static_cast<double>(p - dip_fade_len_ - dip_sil_len_) / static_cast<double>(dip_fade_len_);
                g = 0.5 * (1.0 - std::cos(pi * t));
            }
            sub[i].l *= g;
            sub[i].r *= g;
        }

        dip_pos_ += static_cast<unsigned>(chunk);
        offset += chunk;
        if (dip_pos_ >= dip_total_) {
            dip_active_ = false;
            dip_pos_ = 0u;
        }
    }
}

void TubeAmpStage::run_core(std::span<Frame> frames) noexcept {
    if (!wet_mix_.active() || frames.empty()) return;

    const auto p = profile_for(mode_);
    const auto bell_c = design_tpt_bell(static_cast<double>(rate_), p.voice_lo_hz, p.voice_lo_db * voice_scale_, p.voice_lo_q);
    const auto shelf_c = design_tpt_high_shelf(static_cast<double>(rate_), p.voice_hi_hz, p.voice_hi_db * voice_scale_);

    const bool any_ramp = wet_mix_.ramping() || drive_amt_.ramping() || iron_amt_.ramping() ||
                          even_weight_.ramping() || odd_weight_.ramping() || voicing_mix_.ramping() ||
                          miller_alpha_.ramping() || hf_bleed_.ramping() || core_step_.ramping() ||
                          core_leak_.ramping() || core_drive_.ramping() || core_bias_.ramping() ||
                          core_eddy_.ramping() || core_mix_.ramping() || triode_gain_.ramping() ||
                          beta_even_.ramping() || beta_odd_.ramping() || cathode_depth_.ramping() ||
                          sag_depth_.ramping();

    double wet_m = wet_mix_.current();
    double d_amt = drive_amt_.current();
    double i_amt = iron_amt_.current();
    double e_wt = even_weight_.current();
    double o_wt = odd_weight_.current();
    double v_mix = voicing_mix_.current();
    double m_alpha = miller_alpha_.current();
    double bleed = hf_bleed_.current();
    double c_step = core_step_.current();
    double c_leak = core_leak_.current();
    double c_drv = core_drive_.current();
    double c_bias = core_bias_.current();
    double c_eddy = core_eddy_.current();
    double c_mix = core_mix_.current();
    double t_gain = triode_gain_.current();
    double b_even = beta_even_.current();
    double b_odd = beta_odd_.current();
    double cath_d = cathode_depth_.current();
    double sag_d = sag_depth_.current();

    double sb0 = c_drv * c_bias;
    double inv_r0 = 1.0 / std::sqrt(1.0 + sb0 * sb0);
    double b0 = c_bias * inv_r0;
    double inv_slope0 = (1.0 + sb0 * sb0) / inv_r0;
    double inv_c_step = 1.0 / c_step;
    double d_scale = t_gain * (0.70 + 0.65 * d_amt);
    double e_gain = d_amt * e_wt;
    double o_gain = d_amt * o_wt;
    double odd_makeup = 1.0 + 0.08 * o_gain * b_odd;
    double i_gain = i_amt * c_mix;
    const bool use_voicing = any_ramp || v_mix > 0.0;

    for (auto& frame : frames) {
        if (any_ramp) {
            wet_m = wet_mix_.next();
            d_amt = drive_amt_.next();
            i_amt = iron_amt_.next();
            e_wt = even_weight_.next();
            o_wt = odd_weight_.next();
            v_mix = voicing_mix_.next();
            m_alpha = miller_alpha_.next();
            bleed = hf_bleed_.next();
            c_step = core_step_.next();
            c_leak = core_leak_.next();
            c_drv = core_drive_.next();
            c_bias = core_bias_.next();
            c_eddy = core_eddy_.next();
            c_mix = core_mix_.next();
            t_gain = triode_gain_.next();
            b_even = beta_even_.next();
            b_odd = beta_odd_.next();
            cath_d = cathode_depth_.next();
            sag_d = sag_depth_.next();

            sb0 = c_drv * c_bias;
            inv_r0 = 1.0 / std::sqrt(1.0 + sb0 * sb0);
            b0 = c_bias * inv_r0;
            inv_slope0 = (1.0 + sb0 * sb0) / inv_r0;
            inv_c_step = 1.0 / c_step;
            d_scale = t_gain * (0.70 + 0.65 * d_amt);
            e_gain = d_amt * e_wt;
            o_gain = d_amt * o_wt;
            odd_makeup = 1.0 + 0.08 * o_gain * b_odd;
            i_gain = i_amt * c_mix;
        }

        const double dry_l = finite_or_zero(frame.l);
        const double dry_r = finite_or_zero(frame.r);

        const double lim_l = soft_limit(dry_l, 1.4, 2.2);
        const double lim_r = soft_limit(dry_r, 1.4, 2.2);

        const double e_l = detect_energy(channels_[0], lim_l);
        const double e_r = detect_energy(channels_[1], lim_r);
        sag_ = smooth_envelope(sag_, soft_limit(0.5 * (e_l + e_r), 0.9, 1.4), sag_atk_, sag_rel_);

        const double sag_gain = odd_makeup * (1.0 - 0.022 * d_amt * sag_d * (sag_ - 0.10));

        const auto process_ch = [&](Channel& ch, double dry, double lim) noexcept -> double {
            ch.cathode = smooth_envelope(ch.cathode, soft_limit(ch.energy, 1.2, 1.8), cathode_atk_, cathode_rel_);

            double voiced = dry;
            if (use_voicing) {
                const double lo_y = run_tpt_bell(bell_c, dry, ch.voice_lo.z1, ch.voice_lo.z2);
                const double hi_y = run_tpt_high_shelf(shelf_c, lo_y, ch.voice_hi.z1, ch.voice_hi.z2);
                voiced = dry + v_mix * (hi_y - dry);
            }

            ch.miller_lp1 += m_alpha * (lim - ch.miller_lp1);
            ch.miller_lp2 += m_alpha * (ch.miller_lp1 - ch.miller_lp2);
            const double x_nl = ch.miller_lp2 + bleed * (lim - ch.miller_lp2);

            const double dyn_mod = 1.0 + cath_d * ch.cathode + sag_d * sag_;
            const double u = d_scale * dyn_mod * x_nl;
            const double u2 = u * u;

            const double even_raw = u2 / std::sqrt(1.0 + b_even * u2);
            ch.triode_dc += dc_alpha_ * (even_raw - ch.triode_dc);
            const double even_term = e_gain * (even_raw - ch.triode_dc);

            const double odd_raw = (u / std::sqrt(1.0 + b_odd * u2)) - u;
            const double odd_term = o_gain * odd_raw;

            const double after_triode = voiced * sag_gain + even_term + odd_term;

            const double flux_in = soft_limit(after_triode, 1.4, 2.2);
            ch.core_flux = ch.core_flux + c_step * flux_in - c_leak * ch.core_flux;

            const double h_tot = ch.core_flux + c_bias;
            const double sh = c_drv * h_tot;
            const double m_an = (h_tot / std::sqrt(1.0 + sh * sh) - b0) * inv_slope0;
            const double nl_target = m_an - ch.core_flux;
            const double old_nl = ch.core_mag;
            ch.core_mag += c_eddy * (nl_target - old_nl);
            const double core_resid = -(ch.core_mag - old_nl) * inv_c_step;

            const double wet_delta = (after_triode - dry) + i_gain * core_resid;
            ch.out_dc += dc_alpha_ * (wet_delta - ch.out_dc);
            return dry + wet_m * (wet_delta - ch.out_dc);
        };

        frame.l = process_ch(channels_[0], dry_l, lim_l);
        frame.r = process_ch(channels_[1], dry_r, lim_r);
    }

    if (!wet_mix_.active()) {
        channels_ = {};
        sag_ = 0.0;
    }
}

} // namespace dsd
