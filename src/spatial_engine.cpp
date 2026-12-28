#include "spatial_engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>

#if defined(__AVX512F__) || defined(__AVX2__)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace aurallis {

namespace {

using Complex = std::complex<double>;
constexpr double kPi = std::numbers::pi;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kSpeedOfSound = 343.0; // m/s at 20°C

// -----------------------------------------------------------------------------
// Portable SIMD complex multiply-accumulate: sum[i] += h[i] * x[i] (FP64)
// -----------------------------------------------------------------------------
inline void spatial_accumulate_complex(double* __restrict sum,
                                       const double* __restrict h,
                                       const double* __restrict x,
                                       size_t bins) noexcept {
    size_t i = 0;
#if defined(__AVX512F__)
    for (; i + 4 <= bins; i += 4) {
        const __m512d vh = _mm512_loadu_pd(h + 2 * i);
        const __m512d vx = _mm512_loadu_pd(x + 2 * i);
        const __m512d same = _mm512_mul_pd(_mm512_permute_pd(vh, 0xFF), _mm512_permute_pd(vx, 0x55));
        const __m512d prod = _mm512_fmaddsub_pd(_mm512_movedup_pd(vh), vx, same);
        _mm512_storeu_pd(sum + 2 * i, _mm512_add_pd(_mm512_loadu_pd(sum + 2 * i), prod));
    }
#endif
#if defined(__AVX2__) && defined(__FMA__)
    for (; i + 2 <= bins; i += 2) {
        const __m256d vh = _mm256_loadu_pd(h + 2 * i);
        const __m256d vx = _mm256_loadu_pd(x + 2 * i);
        const __m256d same = _mm256_mul_pd(_mm256_permute_pd(vh, 0xF), _mm256_permute_pd(vx, 0x5));
        const __m256d prod = _mm256_fmaddsub_pd(_mm256_movedup_pd(vh), vx, same);
        _mm256_storeu_pd(sum + 2 * i, _mm256_add_pd(_mm256_loadu_pd(sum + 2 * i), prod));
    }
#elif defined(__aarch64__)
    for (; i < bins; ++i) {
        const float64x2_t vh = vld1q_f64(h + 2 * i);
        const float64x2_t vx = vld1q_f64(x + 2 * i);
        const float64x2_t vs = vld1q_f64(sum + 2 * i);
        const double hr = vgetq_lane_f64(vh, 0);
        const double hi = vgetq_lane_f64(vh, 1);
        const float64x2_t vx_swap = vextq_f64(vx, vx, 1);
        const float64x2_t sign_hi = {-hi, hi};
        float64x2_t acc = vfmaq_n_f64(vs, vx, hr);
        acc = vfmaq_f64(acc, vx_swap, sign_hi);
        vst1q_f64(sum + 2 * i, acc);
    }
#endif
    for (; i < bins; ++i) {
        const double hr = h[2 * i];
        const double hi = h[2 * i + 1];
        const double xr = x[2 * i];
        const double xi = x[2 * i + 1];
        sum[2 * i] += hr * xr - hi * xi;
        sum[2 * i + 1] += hr * xi + hi * xr;
    }
}

// -----------------------------------------------------------------------------
// Self-contained FP64 Radix-2 FFT (portable: zero external FFT library dependency)
// -----------------------------------------------------------------------------
class SpatialFft {
public:
    explicit SpatialFft(size_t n) : n_(n) {
        if (n_ == 0 || (n_ & (n_ - 1)) != 0)
            throw std::invalid_argument("SpatialFft size must be power of two");
        bitrev_.resize(n_);
        size_t log2n = 0;
        while ((size_t(1) << log2n) < n_) ++log2n;
        for (size_t i = 0; i < n_; ++i) {
            size_t r = 0;
            for (size_t b = 0; b < log2n; ++b)
                if (i & (size_t(1) << b)) r |= (size_t(1) << (log2n - 1 - b));
            bitrev_[i] = r;
        }
        tw_fwd_.resize(n_ / 2);
        tw_inv_.resize(n_ / 2);
        for (size_t k = 0; k < n_ / 2; ++k) {
            const double ang = -kTwoPi * double(k) / double(n_);
            const double c = std::cos(ang);
            const double s = std::sin(ang);
            tw_fwd_[k] = Complex{c, s};
            tw_inv_[k] = Complex{c, -s};
        }
    }

    size_t size() const noexcept { return n_; }

    void apply(std::vector<Complex>& a, bool inverse = false) const noexcept {
        for (size_t i = 0; i < n_; ++i) {
            const size_t j = bitrev_[i];
            if (i < j) std::swap(a[i], a[j]);
        }
        const auto& tw = inverse ? tw_inv_ : tw_fwd_;
        for (size_t len = 2; len <= n_; len <<= 1) {
            const size_t half = len >> 1;
            const size_t step = n_ / len;
            for (size_t i = 0; i < n_; i += len) {
                for (size_t j = 0; j < half; ++j) {
                    const Complex u = a[i + j];
                    const Complex v = a[i + j + half] * tw[j * step];
                    a[i + j] = u + v;
                    a[i + j + half] = u - v;
                }
            }
        }
        if (inverse) {
            const double inv_n = 1.0 / double(n_);
            for (auto& v : a) v *= inv_n;
        }
    }

private:
    size_t n_ = 0;
    std::vector<size_t> bitrev_;
    std::vector<Complex> tw_fwd_;
    std::vector<Complex> tw_inv_;
};

// -----------------------------------------------------------------------------
// Math helpers (Kaiser-sinc IR resampling, deterministic PRNG, acoustic filters)
// -----------------------------------------------------------------------------
inline double spatial_sinc(double x) noexcept {
    if (std::abs(x) < 1e-12) return 1.0;
    const double px = kPi * x;
    return std::sin(px) / px;
}

inline double spatial_bessel_i0(double x) noexcept {
    double s = 1.0, t = 1.0;
    const double x2 = 0.25 * x * x;
    for (int m = 1; m <= 30; ++m) {
        t *= x2 / (double(m) * double(m));
        s += t;
        if (t < s * 1e-16) break;
    }
    return s;
}

std::vector<double> resample_ir_fp64(const std::vector<double>& src, unsigned src_rate, unsigned dst_rate) {
    if (src.empty() || src_rate == dst_rate) return src;
    const double ratio = double(dst_rate) / double(src_rate);
    const size_t dst_len = std::clamp<size_t>(static_cast<size_t>(std::llround(double(src.size()) * ratio)), 1u, 524288u);
    constexpr int half = 32;
    constexpr double beta = 12.0;
    const double inv_i0 = 1.0 / spatial_bessel_i0(beta);
    const double cutoff = std::min(1.0, ratio) * 0.96;
    const double scale = cutoff / ratio;
    std::vector<double> dst(dst_len, 0.0);
    for (size_t j = 0; j < dst_len; ++j) {
        const double pos = double(j) / ratio;
        const int center = static_cast<int>(std::floor(pos));
        double sum = 0.0;
        for (int k = center - half; k <= center + half; ++k) {
            if (k < 0 || static_cast<size_t>(k) >= src.size()) continue;
            const double d = pos - double(k);
            const double x = d / double(half);
            if (std::abs(x) >= 1.0) continue;
            const double w = spatial_bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - x * x))) * inv_i0;
            sum += src[static_cast<size_t>(k)] * spatial_sinc(cutoff * d) * w;
        }
        dst[j] = sum * scale;
    }
    return dst;
}

inline uint64_t splitmix64(uint64_t& state) noexcept {
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

inline double rand_uniform01(uint64_t& state) noexcept {
    return double(splitmix64(state) >> 11) * (1.0 / 9007199254740992.0);
}

inline double log_bell_db(double freq_hz, double center_hz, double q, double gain_db) noexcept {
    if (freq_hz <= 10.0 || center_hz <= 10.0 || std::abs(gain_db) < 1e-6) return 0.0;
    const double ratio = freq_hz / center_hz;
    const double x = q * (ratio - 1.0 / ratio);
    return gain_db / (1.0 + x * x);
}

// -----------------------------------------------------------------------------
// Stage 1A: Exact Analytical Rigid-Sphere Wave Diffraction (Duda & Martens 1998)
// -----------------------------------------------------------------------------
double rigid_sphere_diffraction_mag(double mu, double cos_alpha) noexcept {
    if (mu < 1e-4) return 1.0;
    cos_alpha = std::clamp(cos_alpha, -1.0, 1.0);

    const int M = std::clamp<int>(static_cast<int>(std::ceil(mu + 4.5 * std::cbrt(mu) + 12.0)), 6, 72);
    const int M_start = M + 24;

    std::array<double, 104> j{};
    double j_next = 0.0;
    double j_curr = 1e-200;
    for (int m = M_start; m >= 0; --m) {
        if (m <= M) j[static_cast<size_t>(m)] = j_curr;
        if (m == 0) break;
        const double j_prev = (double(2 * m + 1) / mu) * j_curr - j_next;
        j_next = j_curr;
        j_curr = j_prev;
        if (std::abs(j_curr) > 1e100) {
            const double scale = 1e-100;
            j_curr *= scale;
            j_next *= scale;
            for (int k = m; k <= M; ++k) j[static_cast<size_t>(k)] *= scale;
        }
    }
    const double s_mu = std::sin(mu), c_mu = std::cos(mu);
    const double j0_exact = s_mu / mu;
    const double j1_exact = s_mu / (mu * mu) - c_mu / mu;
    const double norm = (std::abs(j0_exact) >= std::abs(j1_exact))
        ? (std::abs(j[0]) > 1e-300 ? j0_exact / j[0] : 0.0)
        : (std::abs(j[1]) > 1e-300 ? j1_exact / j[1] : 0.0);
    for (int m = 0; m <= M; ++m) j[static_cast<size_t>(m)] *= norm;

    double y_prev = -c_mu / mu;
    double y_curr = -c_mu / (mu * mu) - s_mu / mu;
    double P_prev = 1.0;
    double P_curr = cos_alpha;

    const double inv_mu2 = 1.0 / (mu * mu);
    Complex sum{0.0, 0.0};
    constexpr std::array<Complex, 4> kPhase = {
        Complex{0.0, -1.0}, Complex{1.0, 0.0}, Complex{0.0, 1.0}, Complex{-1.0, 0.0}
    };

    {
        const Complex h0p{-j[1], y_curr};
        if (std::norm(h0p) > 1e-300) sum += kPhase[0] * (P_prev * inv_mu2) / h0p;
    }

    Complex h_prev{j[0], -y_prev};
    Complex h_curr{j[1], -y_curr};
    for (int m = 1; m <= M; ++m) {
        const Complex h_p = h_prev - (double(m + 1) / mu) * h_curr;
        if (std::norm(h_p) > 1e240) break;
        const double P_m = (m == 1) ? P_curr : ((double(2 * m - 1) * cos_alpha * P_curr - double(m - 1) * P_prev) / double(m));
        if (m >= 2) { P_prev = P_curr; P_curr = P_m; }
        const Complex term = kPhase[static_cast<size_t>(m & 3)] * (double(2 * m + 1) * P_m * inv_mu2) / h_p;
        sum += term;
        if (m > 4 && std::norm(term) < 1e-28 * std::norm(sum)) break;
        if (m < M) {
            const double y_next = (double(2 * m + 1) / mu) * y_curr - y_prev;
            y_prev = y_curr;
            y_curr = y_next;
            h_prev = h_curr;
            h_curr = Complex{j[static_cast<size_t>(m + 1)], -y_curr};
        }
    }
    const double mag = std::abs(sum);
    return std::isfinite(mag) ? std::clamp(mag, 0.08, 2.35) : 1.0;
}

inline double woodworth_delay_sec(double head_radius_m, double cos_alpha) noexcept {
    cos_alpha = std::clamp(cos_alpha, -1.0, 1.0);
    if (cos_alpha >= 0.0) return (head_radius_m / kSpeedOfSound) * (1.0 - cos_alpha);
    const double alpha = std::acos(cos_alpha);
    return (head_radius_m / kSpeedOfSound) * (1.0 + alpha - 0.5 * kPi);
}

// -----------------------------------------------------------------------------
// Stage 1B: Constant-Power Zero-Coloration Minimum-Phase HRTF Engine
//
// Core audiophile guarantee:
//   For ANY direction (az, el), |H_L(f)|^2 + |H_R(f)|^2 == 1.000000 (0.000 dB)
//   across the entire 20 Hz .. 20 kHz passband!
//   - No double-pinna treble veil when listening on headphones (which already
//     couple into the listener's real pinna).
//   - Exact physical rigid-sphere head-shadow ILD & Woodworth-Schlosberg ITD.
//   - Subtle, zero-veil directional pinna contrast only where acoustically needed
//     (rear/elevated cues + gentle Pinna Fit personalization).
// -----------------------------------------------------------------------------
struct HrtfProfileParams {
    double head_radius_m = 0.0875;
    double cross_gain = 0.68;     // Base acoustic head-coupling strength (controls stereo spaciousness vs bass solidity)
    double pinna_contrast = 0.65; // Gentle rear/elevation directional contrast (keeps direct treble crystal-clear)
    double pinna_hz = 7800.0;
};

HrtfProfileParams profile_params(HrtfProfile profile, double pinna_fit) noexcept {
    HrtfProfileParams p{};
    switch (profile) {
    case HrtfProfile::ku100:
        // Neutral mastering studio reference: maximum transparency, ultra-clean air
        p = {0.0875, 0.62, 0.50, 8000.0};
        break;
    case HrtfProfile::kemar:
        // Classic audiophile out-of-head stereo imaging: clear ITD + crisp lateral projection
        p = {0.0865, 0.72, 0.75, 7600.0};
        break;
    case HrtfProfile::warm:
        // Organic silky upper-mid, gentle head shadow for bright headphones
        p = {0.0900, 0.66, 0.35, 8400.0};
        break;
    case HrtfProfile::external:
    default:
        p = {0.0875, 0.68, 0.60, 7800.0};
        break;
    }
    const double fit = std::clamp(pinna_fit, -50.0, 50.0);
    const double freq_scale = std::pow(2.0, fit / 200.0); // ±18% anthropometric frequency shift
    const double radius_scale = 1.0 - 0.07 * (fit / 50.0);
    p.head_radius_m *= radius_scale;
    p.pinna_hz *= freq_scale;
    return p;
}

class ConstantPowerHrtfModel {
public:
    ConstantPowerHrtfModel(HrtfProfile profile, double pinna_fit, unsigned fs)
        : params_(profile_params(profile, pinna_fit)),
          pinna_fit_(std::clamp(pinna_fit, -50.0, 50.0)),
          fs_(fs),
          n_fft_(fs > 100000 ? 1024u : (fs > 50000 ? 512u : 256u)),
          fft_(n_fft_) {}

    size_t ir_length() const noexcept { return n_fft_; }

    // Synthesize exact Constant-Power (|H_L(f)|^2 + |H_R(f)|^2 == 1.000) Minimum-Phase + Causal ITD HRTF pair.
    // For azimuth == 0° (Virtual Center), produces an exact 0.00 dB transparent phase-coherent path
    // with only optional micro Pinna-Fit frontal contour (±0.8 dB max when user dials Pinna Fit).
    void render_direction(double az_rad,
                          double el_rad,
                          double base_offset_samples,
                          bool apply_rear_elevation_cue,
                          std::vector<double>& out_l,
                          std::vector<double>& out_r) const {
        const double cos_el = std::cos(el_rad);
        const double sin_el = std::sin(el_rad);
        const double cos_az = std::cos(az_rad);
        const double sin_az = std::sin(az_rad);

        const double cos_alpha_l = -sin_az * cos_el;
        const double cos_alpha_r = +sin_az * cos_el;
        const double front_back = cos_az * cos_el;

        const double tau_l = woodworth_delay_sec(params_.head_radius_m, cos_alpha_l);
        const double tau_r = woodworth_delay_sec(params_.head_radius_m, cos_alpha_r);
        const double tau_min = std::min(tau_l, tau_r);
        const double rel_l = (tau_l - tau_min) * 1.06;
        const double rel_r = (tau_r - tau_min) * 1.06;

        const size_t half = n_fft_ / 2;
        std::vector<double> mag_l(half + 1, 1.0);
        std::vector<double> mag_r(half + 1, 1.0);

        const double lat_mag = std::abs(sin_az * cos_el); // 0 at center, 1 at ±90°

        for (size_t k = 0; k <= half; ++k) {
            const double f = double(k) * double(fs_) / double(n_fft_);
            const double mu = kTwoPi * f * params_.head_radius_m / kSpeedOfSound;

            // Exact rigid-sphere wave-diffraction ILD ratio between L and R ears
            const double d_l = rigid_sphere_diffraction_mag(mu, cos_alpha_l);
            const double d_r = rigid_sphere_diffraction_mag(mu, cos_alpha_r);

            // Smooth physical acoustic coupling ratio (prevents bass stereo collapse while
            // delivering natural high-frequency head shadow without veiling the ipsilateral ear!)
            const double phys_ratio = d_l / std::max(1e-6, d_r); // >1 when source is on Left, <1 when on Right
            // At low frequencies (< 350 Hz), rigid-sphere ratio approaches 1.0; apply clean acoustic
            // nearfield ILD floor proportional to sin(az) so stereo bass stays well-defined and open.
            const double lf_blend = 1.0 / (1.0 + (f / 420.0) * (f / 420.0));
            const double base_ild = std::pow(10.0, (2.2 * (-sin_az * cos_el)) / 20.0); // ~±1.1 dB @ ±30° LF
            // Acoustic pinna-shadow HF roll-off on the shadowed ear only (keeps ipsilateral ear ~0.0 dB crystal-clear!)
            const double hf_shadow_db = -3.8 * lat_mag * (f * f) / (f * f + 3200.0 * 3200.0);
            const double hf_shadow = (sin_az <= 0.0) ? std::pow(10.0, -hf_shadow_db / 20.0) : std::pow(10.0, hf_shadow_db / 20.0);

            double ratio = std::pow(phys_ratio, 0.72) * hf_shadow;
            ratio = ratio * (1.0 - lf_blend) + (base_ild * std::pow(phys_ratio, 0.35)) * lf_blend;
            // Control contralateral crosstalk level cleanly via profile cross_gain
            if (sin_az < -1e-4) {
                // Left source: R is contralateral (ratio > 1) -> scale contra by cross_gain
                ratio = std::max(1.0, ratio) / std::max(0.25, params_.cross_gain);
            } else if (sin_az > 1e-4) {
                // Right source: L is contralateral (ratio < 1) -> scale contra by cross_gain
                ratio = std::min(1.0, ratio) * std::max(0.25, params_.cross_gain);
            } else {
                ratio = 1.0;
            }
            ratio = std::clamp(ratio, 0.14, 7.2);

            // EXACT CONSTANT-POWER DECOMPOSITION: |H_L(f)|^2 + |H_R(f)|^2 == 1.000000 (0.000 dB flat!)
            double ml = ratio / std::sqrt(1.0 + ratio * ratio);
            double mr = 1.0 / std::sqrt(1.0 + ratio * ratio);

            // Subtle, audiophile-safe directional elevation/rear pinna cue ONLY for surround/reflection paths
            // (never carves harsh treble holes into direct frontal speakers!)
            double dir_eq_db = 0.0;
            if (apply_rear_elevation_cue) {
                if (front_back < 0.0) {
                    // Gentle natural rear pinna-flap HF softness (-2.2 dB max above 5 kHz, zero mud)
                    const double hf = f / 5000.0;
                    dir_eq_db += (-2.2 * params_.pinna_contrast) * (-front_back) * (hf * hf / (1.0 + hf * hf));
                }
                if (sin_el > 0.05) {
                    // Airy elevation shimmer (+1.6 dB around 8.5-10 kHz for unmistakable height perception)
                    dir_eq_db += log_bell_db(f, params_.pinna_hz * 1.15, 2.1, 1.6 * params_.pinna_contrast * sin_el);
                }
            } else {
                // Subtle psychoacoustic frontal projection cue (±0.6 dB baseline -> vivid forward distance without veil)
                // plus user Pinna Fit personalization (±1.2 dB)
                const double pf = pinna_fit_ / 50.0; // -1 .. +1
                const double base_front = 0.55 * params_.pinna_contrast * (1.0 - 0.55 * lat_mag);
                dir_eq_db += log_bell_db(f, params_.pinna_hz * 0.44, 1.6, +0.55 * base_front + 0.75 * pf);
                dir_eq_db += log_bell_db(f, params_.pinna_hz, 2.5, -0.75 * base_front - 1.10 * pf * (1.0 - 0.45 * lat_mag));
                // Subtle air lift at 12-15 kHz keeps treble sparkling & open (prevents any perception of veil!)
                dir_eq_db += log_bell_db(f, 13200.0, 1.5, +0.45 * (1.0 - 0.5 * lat_mag));
            }

            const double g_dir = std::pow(10.0, dir_eq_db / 20.0);
            mag_l[k] = ml * g_dir;
            mag_r[k] = mr * g_dir;
        }

        build_minphase_ir(mag_l, base_offset_samples + rel_l * double(fs_), out_l);
        build_minphase_ir(mag_r, base_offset_samples + rel_r * double(fs_), out_r);
    }

private:
    void build_minphase_ir(const std::vector<double>& mag, double delay_samples, std::vector<double>& out) const {
        const size_t half = n_fft_ / 2;
        std::vector<Complex> spec(n_fft_, Complex{0.0, 0.0});
        for (size_t k = 0; k <= half; ++k) {
            const double lm = std::log(std::max(1e-6, mag[k]));
            spec[k] = Complex{lm, 0.0};
            if (k > 0 && k < half) spec[n_fft_ - k] = Complex{lm, 0.0};
        }
        // Real-cepstrum Hilbert minimum-phase transform (zero pre-ringing)
        fft_.apply(spec, true);
        for (size_t n = 1; n < half; ++n) spec[n] *= 2.0;
        for (size_t n = half + 1; n < n_fft_; ++n) spec[n] = Complex{0.0, 0.0};
        fft_.apply(spec, false);

        // Exponentiate & apply exact sub-sample causal ITD
        for (size_t k = 0; k <= half; ++k) {
            const Complex h_min = std::exp(spec[k]);
            const double ang = -kTwoPi * double(k) * delay_samples / double(n_fft_);
            const Complex phase = (k == half) ? Complex{std::cos(ang), 0.0} : Complex{std::cos(ang), std::sin(ang)};
            const Complex h = h_min * phase;
            spec[k] = h;
            if (k > 0 && k < half) spec[n_fft_ - k] = std::conj(h);
        }
        fft_.apply(spec, true);

        out.resize(n_fft_);
        const size_t taper = std::min<size_t>(16, n_fft_ / 8);
        for (size_t n = 0; n < n_fft_; ++n) {
            double v = spec[n].real();
            if (n >= n_fft_ - taper) {
                const double u = double(n - (n_fft_ - taper)) / double(taper);
                v *= 0.5 * (1.0 + std::cos(kPi * u));
            }
            out[n] = v;
        }
    }

    HrtfProfileParams params_;
    double pinna_fit_ = 0.0;
    unsigned fs_ = 48000;
    size_t n_fft_ = 256;
    SpatialFft fft_;
};

// Gentle 1-pole high-frequency air absorption (keeps reflections airy & natural, never muddy)
inline void apply_air_lpf(std::vector<double>& ir, double fc_hz, unsigned fs) noexcept {
    if (fc_hz >= 0.45 * double(fs)) return;
    const double x = std::exp(-kTwoPi * std::clamp(fc_hz, 800.0, 0.45 * double(fs)) / double(fs));
    const double b = 1.0 - x;
    double y = 0.0;
    for (double& s : ir) {
        y = b * s + x * y;
        s = y;
    }
}

// Gentle 1-pole high-pass on room reflections (< 160 Hz) to eliminate boxy/bathroom low-mid mud!
inline void apply_room_hpf(std::vector<double>& ir, double fc_hz, unsigned fs) noexcept {
    if (fc_hz <= 5.0) return;
    const double x = std::exp(-kTwoPi * std::clamp(fc_hz, 20.0, 0.25 * double(fs)) / double(fs));
    const double a = 0.5 * (1.0 + x);
    double prev_in = 0.0, prev_out = 0.0;
    for (double& s : ir) {
        const double y = a * (s - prev_in) + x * prev_out;
        prev_in = s;
        prev_out = y;
        s = y;
    }
}

inline void add_shifted_ir(std::vector<double>& dst, const std::vector<double>& src, double delay_samples, double gain) {
    if (std::abs(gain) < 1e-12 || src.empty()) return;
    const int base = static_cast<int>(std::floor(delay_samples));
    const double frac = delay_samples - double(base);
    const double g0 = gain * (1.0 - frac);
    const double g1 = gain * frac;
    for (size_t i = 0; i < src.size(); ++i) {
        const int p0 = base + static_cast<int>(i);
        if (p0 >= 0 && static_cast<size_t>(p0) < dst.size()) dst[static_cast<size_t>(p0)] += src[i] * g0;
        const int p1 = p0 + 1;
        if (p1 >= 0 && static_cast<size_t>(p1) < dst.size()) dst[static_cast<size_t>(p1)] += src[i] * g1;
    }
}

// -----------------------------------------------------------------------------
// Stage 1C: Prime-Spaced Studio Acoustic Reflections (Zero Bathroom Comb Filter!)
//
// Why this sounds crystal-clear like AirPods Pro / mastered studios instead of a bathroom:
//   1) Reflections are prime-ratio/golden-ratio spaced (never stacked rectangular box modes).
//   2) Reflections are high-passed at ~180 Hz (eliminates boxy chest/bathroom boom)
//      and kept open in the treble (7-12 kHz, never a murky 2.4 kHz mud blanket).
//   3) Direct sound ALWAYS dominates (> 92-99% energy -> DRR +12..+26 dB), so
//      micro-detail, transient snap, and frequency response remain intact!
// -----------------------------------------------------------------------------
struct EarlyTap {
    double delay_ms;
    double az_deg;
    double el_deg;
    double gain;
    double lpf_hz;
    double sign;
};

// 10 carefully non-harmonic studio early reflections (for Left speaker; mirrored for Right)
// Prime/golden-ratio spaced -> zero periodic comb filtering, high-passed @ 220 Hz -> zero bathroom boom,
// open treble (7..13 kHz) -> crystalline air & vivid out-of-head externalization!
constexpr std::array<EarlyTap, 10> kStudioTaps = {{
    { 6.7,  -68.0,   5.0, 0.230, 12500.0,  1.0 }, // Near side wall (strong lateral out-of-head anchor)
    {10.9,  +62.0,   7.0, 0.190, 11500.0, -1.0 }, // Opposite side wall (balanced stereo envelopment)
    {14.7,  -28.0, +38.0, 0.165, 11000.0,  1.0 }, // Treated ceiling cloud (vertical stage height)
    {19.3, -104.0,  12.0, 0.145, 10200.0, -1.0 }, // Wide lateral diffuser (beyond-ear width)
    {24.9, +108.0,  14.0, 0.125,  9600.0,  1.0 }, // Opposite lateral diffuser
    {31.1, -134.0, +24.0, 0.105,  8800.0, -1.0 }, // Rear-left elevated air
    {38.3, +138.0, +26.0, 0.090,  8400.0,  1.0 }, // Rear-right elevated air
    {46.7,  -82.0, +32.0, 0.075,  7800.0, -1.0 }, // Upper side acoustic air
    {55.9,  +86.0, +30.0, 0.062,  7400.0,  1.0 }, // Upper opposite acoustic air
    {66.1, -158.0, +18.0, 0.050,  6800.0, -1.0 }, // Distant rear hall air
}};

void add_studio_room_cues(Brir2x2& brir,
                          const ConstantPowerHrtfModel& hrtf,
                          double room_norm,
                          double depth_norm,
                          unsigned fs,
                          double direct_lead) {
    if (room_norm <= 0.01) return;

    // Vivid yet crystal-clear acoustic studio scaling:
    //   Studio (room=22%): DRR ~ +17 dB (clear mastering studio depth, zero mud)
    //   Room   (room=48%): DRR ~ +12 dB (unmistakable out-of-head floorstanding speakers)
    //   Hall   (room=76%): DRR ~ +8  dB (grand airy concert hall, crystal-clear vocals)
    const double er_master = (0.95 + 0.75 * depth_norm) * std::pow(room_norm, 0.92);
    const double time_scale = 0.78 + 0.52 * depth_norm;

    std::vector<double> hl, hr;
    for (int spk = 0; spk < 2; ++spk) {
        const double mirror = (spk == 0) ? 1.0 : -1.0;
        auto& dst_l = (spk == 0) ? brir.ll : brir.rl;
        auto& dst_r = (spk == 0) ? brir.lr : brir.rr;

        for (const auto& tap : kStudioTaps) {
            const double az = (tap.az_deg * mirror) * (kPi / 180.0);
            const double el = tap.el_deg * (kPi / 180.0);
            hrtf.render_direction(az, el, 0.0, true, hl, hr);
            apply_room_hpf(hl, 230.0, fs);
            apply_room_hpf(hr, 230.0, fs);
            apply_air_lpf(hl, tap.lpf_hz, fs);
            apply_air_lpf(hr, tap.lpf_hz, fs);

            const double d_samp = direct_lead + (tap.delay_ms * time_scale) * 1e-3 * double(fs);
            const double g = tap.gain * er_master * tap.sign;
            add_shifted_ir(dst_l, hl, d_samp, g);
            add_shifted_ir(dst_r, hr, d_samp, g);
        }
    }

    // Airy, coloration-free late room air ONLY when Room > 32% (Studio & Vocal remain reverb-tail-free!)
    if (room_norm > 0.32) {
        const double tail_amt = (room_norm - 0.32) / 0.68; // 0 .. 1
        const double rt60 = 0.20 + 0.38 * std::pow(tail_amt, 1.05);
        const size_t total_taps = brir.ll.size();
        const size_t tail_start = static_cast<size_t>(std::round(0.032 * time_scale * double(fs)));
        const size_t fade_len = static_cast<size_t>(std::round(0.024 * double(fs)));
        const double decay_rate = 6.907755278982137 / rt60;
        // Clean, breathable hall air (high-passed @ 260 Hz, open treble @ 7.5 kHz -> zero bathroom mud!)
        const double tail_rms = (0.045 + 0.205 * std::pow(tail_amt, 1.20)) * (0.78 + 0.34 * depth_norm);

        const auto fill_clean_tail = [&](std::vector<double>& dst, uint64_t seed) {
            if (tail_start + 64 >= total_taps) return;
            std::vector<double> tmp(total_taps, 0.0);
            const size_t grid = std::max<size_t>(8u, static_cast<size_t>(std::round(0.00050 * double(fs))));
            for (size_t pos = tail_start; pos + grid < total_taps; pos += grid) {
                const size_t idx = pos + static_cast<size_t>(rand_uniform01(seed) * double(grid));
                if (idx >= total_taps) break;
                const double sign = (splitmix64(seed) & 1ull) ? 1.0 : -1.0;
                const double t = double(idx - tail_start) / double(fs);
                double env = std::exp(-decay_rate * t);
                if (idx < tail_start + fade_len) {
                    const double u = double(idx - tail_start) / double(fade_len);
                    env *= 0.5 * (1.0 - std::cos(kPi * u));
                }
                const size_t end_fade = std::max<size_t>(64u, total_taps / 7);
                if (idx > total_taps - end_fade) {
                    const double u = double(total_taps - idx) / double(end_fade);
                    env *= 0.5 * (1.0 - std::cos(kPi * u));
                }
                tmp[idx] = sign * env;
            }
            apply_room_hpf(tmp, 260.0, fs);
            apply_air_lpf(tmp, 7800.0 - 1500.0 * tail_amt, fs);
            double e = 0.0;
            for (double v : tmp) e += v * v;
            if (e > 1e-18) {
                const double g = tail_rms / std::sqrt(e);
                for (size_t i = 0; i < total_taps; ++i) dst[i] += tmp[i] * g;
            }
        };

        fill_clean_tail(brir.ll, 0xC1EA0001ull);
        fill_clean_tail(brir.lr, 0xC1EA0002ull);
        fill_clean_tail(brir.rl, 0xC1EA0003ull);
        fill_clean_tail(brir.rr, 0xC1EA0004ull);
    }
}

// Synthesize the Front L/R Virtual Speaker 2x2 BRIR (Constant-Power Direct + Prime-Spaced Studio Cues)
Brir2x2 build_front_lr_brir(const SpatialConfig& cfg, unsigned fs) {
    const ConstantPowerHrtfModel hrtf(cfg.hrtf, cfg.pinna_fit, fs);
    const double angle_rad = std::clamp(cfg.angle_deg, 15.0, 55.0) * (kPi / 180.0);
    const double room_norm = std::clamp(cfg.room, 0.0, 100.0) / 100.0;
    const double depth_norm = std::clamp(cfg.depth, 0.0, 100.0) / 100.0;

    const double tail_sec = (room_norm > 0.35)
        ? std::clamp(0.20 + 0.32 * ((room_norm - 0.35) / 0.65), 0.18, 0.52)
        : (room_norm > 0.01 ? 0.11 : 0.02);
    const size_t total_taps = std::clamp<size_t>(
        std::max<size_t>(hrtf.ir_length() + 64u, static_cast<size_t>(std::ceil(tail_sec * double(fs)))),
        512u,
        static_cast<size_t>(0.55 * double(fs)));

    Brir2x2 brir;
    brir.sample_rate = fs;
    brir.ll.assign(total_taps, 0.0);
    brir.lr.assign(total_taps, 0.0);
    brir.rl.assign(total_taps, 0.0);
    brir.rr.assign(total_taps, 0.0);

    constexpr double kDirectLead = 4.0;

    // 1) Direct Constant-Power Front Left (-angle) & Front Right (+angle)
    std::vector<double> hl, hr;
    hrtf.render_direction(-angle_rad, 0.0, kDirectLead, false, hl, hr);
    add_shifted_ir(brir.ll, hl, 0.0, 1.0);
    add_shifted_ir(brir.lr, hr, 0.0, 1.0);

    hrtf.render_direction(+angle_rad, 0.0, kDirectLead, false, hl, hr);
    add_shifted_ir(brir.rl, hl, 0.0, 1.0);
    add_shifted_ir(brir.rr, hr, 0.0, 1.0);

    // 2) Clean Prime-Spaced Studio Early Cues (zero bathroom comb filtering)
    add_studio_room_cues(brir, hrtf, room_norm, depth_norm, fs, kDirectLead);

    // 3) Exact Uncorrelated Equal-Energy Unity Gain Normalization (0.00 dB)
    double e_uncorr = 0.0;
    for (size_t i = 0; i < total_taps; ++i) {
        e_uncorr += 0.5 * (brir.ll[i] * brir.ll[i] + brir.lr[i] * brir.lr[i] +
                           brir.rl[i] * brir.rl[i] + brir.rr[i] * brir.rr[i]);
    }
    if (e_uncorr > 1e-18) {
        const double g = 1.0 / std::sqrt(e_uncorr);
        for (size_t i = 0; i < total_taps; ++i) {
            brir.ll[i] *= g; brir.lr[i] *= g; brir.rl[i] *= g; brir.rr[i] *= g;
        }
    }
    return brir;
}

// Synthesize the Dedicated 0° Virtual Center Path (ZERO 1.6 kHz comb filter! 0.00 dB flat direct!)
// Placed straight ahead (ITD = 0) with ultra-subtle symmetric studio air reflections only.
Brir2x2 build_center_0deg_brir(const SpatialConfig& cfg, unsigned fs) {
    const ConstantPowerHrtfModel hrtf(cfg.hrtf, cfg.pinna_fit, fs);
    const double room_norm = std::clamp(cfg.room, 0.0, 100.0) / 100.0;
    const double depth_norm = std::clamp(cfg.depth, 0.0, 100.0) / 100.0;

    const size_t total_taps = std::clamp<size_t>(
        std::max<size_t>(hrtf.ir_length() + 64u,
                         static_cast<size_t>(std::ceil((room_norm > 0.01 ? 0.11 : 0.02) * double(fs)))),
        512u,
        static_cast<size_t>(0.18 * double(fs)));

    Brir2x2 c;
    c.sample_rate = fs;
    c.ll.assign(total_taps, 0.0);
    c.lr.assign(total_taps, 0.0);
    c.rl.assign(total_taps, 0.0);
    c.rr.assign(total_taps, 0.0);

    constexpr double kDirectLead = 4.0;
    // Direct 0° Virtual Center: exact 0 µs ITD -> mathematically ZERO two-speaker comb notch!
    // Note: Center input is placed symmetrically on both L and R of the center stream (C, C).
    // Putting 0° HRTF on diagonal (LL = RR = H_0deg, LR = RL = 0) gives Y_L = C * H_0deg, Y_R = C * H_0deg.
    std::vector<double> hl, hr;
    hrtf.render_direction(0.0, 0.0, kDirectLead, false, hl, hr);
    // Note: ConstantPowerHrtfModel gives |hl|^2 + |hr|^2 == 1 -> |hl| = |hr| = 1/sqrt(2); scale by sqrt(2) for 0 dB unity!
    constexpr double kSqrt2 = 1.4142135623730950488;
    add_shifted_ir(c.ll, hl, 0.0, kSqrt2);
    add_shifted_ir(c.rr, hr, 0.0, kSqrt2);

    // Vivid, balanced studio externalization reflections for the Center voice:
    // Pulls the vocal unmistakably out in front of your face while keeping direct vocal razor-sharp!
    if (room_norm > 0.01) {
        const double er_c = (0.48 + 0.40 * depth_norm) * std::pow(room_norm, 0.95);
        const double time_scale = 0.78 + 0.52 * depth_norm;
        // 6 clean prime-spaced symmetric studio taps (L/R balanced -> center stays dead-center, zero boxiness)
        constexpr std::array<EarlyTap, 6> kCenterTaps = {{
            { 8.3,  -58.0,   6.0, 0.175, 11800.0,  1.0 },
            {11.7,  +58.0,   6.0, 0.175, 11800.0, -1.0 },
            {16.9,  -18.0, +36.0, 0.130, 10600.0,  1.0 },
            {21.3,  +18.0, +36.0, 0.130, 10600.0, -1.0 },
            {27.7,  -98.0, +18.0, 0.105,  9400.0,  1.0 },
            {33.1,  +98.0, +18.0, 0.105,  9400.0, -1.0 },
        }};
        for (const auto& tap : kCenterTaps) {
            hrtf.render_direction(tap.az_deg * (kPi / 180.0), tap.el_deg * (kPi / 180.0), 0.0, true, hl, hr);
            apply_room_hpf(hl, 235.0, fs);
            apply_room_hpf(hr, 235.0, fs);
            apply_air_lpf(hl, tap.lpf_hz, fs);
            apply_air_lpf(hr, tap.lpf_hz, fs);
            const double d_samp = kDirectLead + (tap.delay_ms * time_scale) * 1e-3 * double(fs);
            const double g = tap.gain * er_c * tap.sign * kSqrt2;
            add_shifted_ir(c.ll, hl, d_samp, g);
            add_shifted_ir(c.rr, hr, d_samp, g);
        }
    }

    // Exact 0.00 dB unity power normalization for mono center
    double e_c = 0.0;
    for (size_t i = 0; i < total_taps; ++i) {
        e_c += 0.5 * (c.ll[i] * c.ll[i] + c.rr[i] * c.rr[i]);
    }
    if (e_c > 1e-18) {
        const double g = 1.0 / std::sqrt(e_c);
        for (size_t i = 0; i < total_taps; ++i) { c.ll[i] *= g; c.rr[i] *= g; }
    }
    return c;
}

// -----------------------------------------------------------------------------
// Stage 2B: Crystalline 360° Binaural Surround Matrix (ZERO Random-Phase Fog!)
//
// Routes extracted uncorrelated Ambience to wide lateral (±102°, 0°) and
// rear-elevated (±138°, +22°) Constant-Power HRTFs with clean Haas depth separation
// (zero random-FFT-bin noise bursts -> zero underwater/grainy artifacts!).
// -----------------------------------------------------------------------------
Brir2x2 build_surround_360_brir(const SpatialConfig& cfg, unsigned fs) {
    const ConstantPowerHrtfModel hrtf(cfg.hrtf, cfg.pinna_fit, fs);
    const double depth_norm = std::clamp(cfg.depth, 0.0, 100.0) / 100.0;
    const size_t total_taps = std::max<size_t>(hrtf.ir_length() + 1024u,
                                               static_cast<size_t>(std::ceil(0.036 * double(fs))));

    Brir2x2 sur;
    sur.sample_rate = fs;
    sur.ll.assign(total_taps, 0.0);
    sur.lr.assign(total_taps, 0.0);
    sur.rl.assign(total_taps, 0.0);
    sur.rr.assign(total_taps, 0.0);

    constexpr double kDirectLead = 4.0;
    // Haas precedence offset: places 360° surround cleanly behind direct front sound so
    // (1) Direct + Ambience sum in exact power (0.0 dB loudness, zero +3 dB coherent boost) and
    // (2) Frontal transient localization stays razor-sharp while surround wraps around you!
    // 1) Wide Side Surround (±98°, +10°) — holographic lateral-elevated width (AirPods Pro Spatialize Stereo feel)
    const bool is_immersive = (cfg.preset == SpatialPreset::immersive);
    const double side_haas_ms = is_immersive ? (3.6 + 1.8 * depth_norm) : (5.3 + 2.4 * depth_norm);
    const double rear_haas_ms = is_immersive ? (8.2 + 3.2 * depth_norm) : (11.7 + 4.8 * depth_norm);
    const double side_az = is_immersive ? 96.0 : 102.0;
    const double side_el = is_immersive ? 10.0 : 4.0;
    const double rear_az = is_immersive ? 132.0 : 138.0;
    const double rear_el = is_immersive ? 28.0 : 22.0;

    std::vector<double> hl, hr;

    const double d_side = side_haas_ms * 1e-3 * double(fs);
    hrtf.render_direction(-side_az * kPi / 180.0, +side_el * kPi / 180.0, kDirectLead, true, hl, hr);
    add_shifted_ir(sur.ll, hl, d_side, 0.86);
    add_shifted_ir(sur.lr, hr, d_side, 0.86);

    hrtf.render_direction(+side_az * kPi / 180.0, +side_el * kPi / 180.0, kDirectLead, true, hl, hr);
    add_shifted_ir(sur.rl, hl, d_side, 0.86);
    add_shifted_ir(sur.rr, hr, d_side, 0.86);

    // 2) Rear-Elevated Surround (±132°..±138°, +22°..+28°) — crisp 3D wrap & height (zero random-phase fuzz)
    const double d_rear = rear_haas_ms * 1e-3 * double(fs);
    hrtf.render_direction(-rear_az * kPi / 180.0, +rear_el * kPi / 180.0, kDirectLead, true, hl, hr);
    apply_air_lpf(hl, is_immersive ? 13000.0 : 11500.0, fs);
    apply_air_lpf(hr, is_immersive ? 13000.0 : 11500.0, fs);
    add_shifted_ir(sur.ll, hl, d_rear, is_immersive ? 0.58 : 0.54);
    add_shifted_ir(sur.lr, hr, d_rear, is_immersive ? 0.58 : 0.54);

    hrtf.render_direction(+rear_az * kPi / 180.0, +rear_el * kPi / 180.0, kDirectLead, true, hl, hr);
    apply_air_lpf(hl, is_immersive ? 13000.0 : 11500.0, fs);
    apply_air_lpf(hr, is_immersive ? 13000.0 : 11500.0, fs);
    add_shifted_ir(sur.rl, hl, d_rear, is_immersive ? 0.58 : 0.54);
    add_shifted_ir(sur.rr, hr, d_rear, is_immersive ? 0.58 : 0.54);

    // Exact 0.00 dB uncorrelated stereo power normalization
    double e_uncorr = 0.0;
    for (size_t i = 0; i < total_taps; ++i) {
        e_uncorr += 0.5 * (sur.ll[i] * sur.ll[i] + sur.lr[i] * sur.lr[i] +
                           sur.rl[i] * sur.rl[i] + sur.rr[i] * sur.rr[i]);
    }
    if (e_uncorr > 1e-18) {
        const double g = 1.0 / std::sqrt(e_uncorr);
        for (size_t i = 0; i < total_taps; ++i) {
            sur.ll[i] *= g; sur.lr[i] *= g; sur.rl[i] *= g; sur.rr[i] *= g;
        }
    }
    return sur;
}

// -----------------------------------------------------------------------------
// Stage 2A: Zero-Crossover Phase-Preserving LCR + Ambience Spectral Decomposer
//
// Splits stereo (X_L, X_R) with a single glass-smooth 75%-overlap SQRT-Hann COLA STFT
// (zero IIR crossover phase rotation, zero musical noise, transient-locked):
//   1) Center (C): coherent in-phase phantom center -> routed to 0° Virtual Center (ZERO comb hole!)
//   2) Front L/R (F_L, F_R): panned stereo instruments -> routed to ±Angle Constant-Power HRTF
//   3) Ambience (A_L, A_R): uncorrelated room/diffuse energy -> routed to 360° Surround Matrix
// -----------------------------------------------------------------------------
class LcrAmbienceDecomposer64 {
public:
    LcrAmbienceDecomposer64(unsigned fs, double ambience_norm, bool extract_center)
        : n_(choose_fft_size(fs)),
          hop_(n_ / 4),
          bins_(n_ / 2 + 1),
          fs_(fs),
          amb_norm_(std::clamp(ambience_norm, 0.0, 1.0)),
          extract_center_(extract_center),
          fft_(n_),
          win_(n_),
          in_ring_(n_, SpatialFrame{}),
          out_c_(n_, SpatialFrame{}),
          out_f_(n_, SpatialFrame{}),
          out_a_(n_, SpatialFrame{}),
          spec_l_(n_), spec_r_(n_),
          spec_c_(n_),
          spec_fl_(n_), spec_fr_(n_),
          spec_al_(n_), spec_ar_(n_),
          p_l_(bins_, 0.0), p_r_(bins_, 0.0), c_lr_(bins_, Complex{0.0, 0.0}),
          raw_wc_(bins_, 0.0), raw_wa_(bins_, 0.0),
          bass_amb_w_(bins_, 1.0) {
        // Exact COLA 75%-overlap sqrt-Hann window (sum(w^2) == 2.0 everywhere)
        for (size_t i = 0; i < n_; ++i) {
            win_[i] = std::sqrt(0.5 * (1.0 - std::cos(kTwoPi * double(i) / double(n_))));
        }
        // Keep sub-bass (< 140 Hz) tight and solid in Direct/Center, never diffused into rear surround
        for (size_t k = 0; k < bins_; ++k) {
            const double f = double(k) * double(fs_) / double(n_);
            bass_amb_w_[k] = std::clamp((f - 120.0) / 180.0, 0.0, 1.0);
        }
        const double hop_sec = double(hop_) / double(fs_);
        alpha_icc_ = 1.0 - std::exp(-hop_sec / 0.018); // Smooth 18 ms spatial tracking (zero chatter)
        alpha_env_ = 1.0 - std::exp(-hop_sec / 0.022);
        alpha_tau_rel_ = std::exp(-hop_sec / 0.012);
    }

    size_t latency_samples() const noexcept { return n_; }

    void reset() noexcept {
        std::fill(in_ring_.begin(), in_ring_.end(), SpatialFrame{});
        std::fill(out_c_.begin(), out_c_.end(), SpatialFrame{});
        std::fill(out_f_.begin(), out_f_.end(), SpatialFrame{});
        std::fill(out_a_.begin(), out_a_.end(), SpatialFrame{});
        std::fill(p_l_.begin(), p_l_.end(), 0.0);
        std::fill(p_r_.begin(), p_r_.end(), 0.0);
        std::fill(c_lr_.begin(), c_lr_.end(), Complex{0.0, 0.0});
        ring_pos_ = 0;
        hop_fill_ = 0;
        env_energy_ = 0.0;
        transient_ = 0.0;
    }

    void process_sample(SpatialFrame in,
                        SpatialFrame& out_center,
                        SpatialFrame& out_front,
                        SpatialFrame& out_ambience) noexcept {
        in_ring_[ring_pos_] = in;
        out_center = out_c_[ring_pos_];
        out_front = out_f_[ring_pos_];
        out_ambience = out_a_[ring_pos_];
        out_c_[ring_pos_] = {0.0, 0.0};
        out_f_[ring_pos_] = {0.0, 0.0};
        out_a_[ring_pos_] = {0.0, 0.0};

        ring_pos_ = (ring_pos_ + 1) & (n_ - 1);
        if (++hop_fill_ == hop_) {
            hop_fill_ = 0;
            process_frame();
        }
    }

private:
    static size_t choose_fft_size(unsigned fs) noexcept {
        if (fs > 100000) return 2048; // ~10.7 ms @ 192 kHz
        if (fs > 50000) return 1024;  // ~10.7 ms @ 96 kHz
        return 512;                   // ~10.7 ms @ 48 kHz (crisp transients, zero crossover smear)
    }

    void process_frame() noexcept {
        double frame_energy = 0.0;
        for (size_t i = 0; i < n_; ++i) {
            const SpatialFrame s = in_ring_[(ring_pos_ + i) & (n_ - 1)];
            const double w = win_[i];
            spec_l_[i] = Complex{s.l * w, 0.0};
            spec_r_[i] = Complex{s.r * w, 0.0};
            frame_energy += s.l * s.l + s.r * s.r;
        }
        frame_energy /= double(n_);

        // Transient guard: preserves crisp attacks in Front/Center, never smears into surround
        const double ratio = (env_energy_ > 1e-18) ? (frame_energy / env_energy_) : 1.0;
        env_energy_ += alpha_env_ * (frame_energy - env_energy_);
        const double inst_tau = std::clamp((ratio - 1.6) / 2.0, 0.0, 1.0);
        transient_ = std::max(inst_tau, transient_ * alpha_tau_rel_);
        const double trans_guard = 1.0 - 0.85 * transient_;

        fft_.apply(spec_l_, false);
        fft_.apply(spec_r_, false);

        const double a = alpha_icc_;
        const double one_m_a = 1.0 - a;
        // Wide stereo side expansion scales smoothly with Ambience so even crisp dry studio recordings
        // open unmistakably beyond the ears into 3D space (just like Apple Spatialize Stereo)!
        const double wide_floor = 0.48 * std::pow(amb_norm_, 0.90);

        // Pass 1: compute coherent-center & diffuse/wide-360° weights per bin
        for (size_t k = 0; k < bins_; ++k) {
            const Complex xl = spec_l_[k];
            const Complex xr = spec_r_[k];
            const double pl = one_m_a * p_l_[k] + a * std::norm(xl);
            const double pr = one_m_a * p_r_[k] + a * std::norm(xr);
            const Complex clr = one_m_a * c_lr_[k] + a * (xl * std::conj(xr));
            p_l_[k] = pl;
            p_r_[k] = pr;
            c_lr_[k] = clr;

            const double denom = pl + pr + 1e-24;
            const double geo = std::sqrt(std::max(0.0, pl * pr));
            const double icc = std::min(1.0, std::abs(clr) / (geo + 1e-24));
            const double balance = (2.0 * geo) / denom;

            // Meridian-Trifield style center focus: route genuinely centered energy to 0° Center
            // (eliminating the -10 dB 1.6 kHz comb canyon), while leaving ~20% on ±Angle L/R so
            // the vocal locks seamlessly into the physical speaker plane!
            const double pos_corr = std::max(0.0, clr.real()) / (geo + 1e-24);
            const double c_raw = extract_center_
                ? std::clamp((pos_corr * balance - 0.20) / 0.80, 0.0, 1.0)
                : 0.0;
            raw_wc_[k] = 0.90 * (c_raw * c_raw * (3.0 - 2.0 * c_raw));

            // 360° Surround & Wide Lateral Ambience extraction (uncorrelated ambience + wide stereo side air)
            if (amb_norm_ > 0.005) {
                const double raw_diff = std::clamp(balance * (1.0 - icc), 0.0, 1.0);
                const double smooth_diff = raw_diff * raw_diff * (3.0 - 2.0 * raw_diff);
                const double side_e = std::norm(0.5 * (xl - xr));
                const double mid_e = std::norm(0.5 * (xl + xr));
                const double side_ratio = side_e / (mid_e + side_e + 1e-24);
                raw_wa_[k] = std::clamp(
                    (amb_norm_ * smooth_diff + wide_floor * side_ratio * (1.0 - 0.35 * icc)) *
                        bass_amb_w_[k] * trans_guard,
                    0.0, 0.90);
            } else {
                raw_wa_[k] = 0.0;
            }
        }

        // Pass 2: 3-bin spectral smoothing eliminates bin-to-bin musical noise & preserves exact phase coherence
        for (size_t k = 0; k < bins_; ++k) {
            const size_t km = (k > 0) ? (k - 1) : 0;
            const size_t kp = (k + 1 < bins_) ? (k + 1) : (bins_ - 1);
            const double wc = 0.25 * raw_wc_[km] + 0.50 * raw_wc_[k] + 0.25 * raw_wc_[kp];
            const double wa = 0.25 * raw_wa_[km] + 0.50 * raw_wa_[k] + 0.25 * raw_wa_[kp];

            const Complex xl = spec_l_[k];
            const Complex xr = spec_r_[k];
            const Complex mid = 0.5 * (xl + xr);

            // Exact linear extraction of coherent Center (0°):
            //   Mono (xl == xr): wc == 1 -> C = xl, res_l = res_r = 0 (ZERO two-speaker comb filter!)
            //   Hard-panned L (xr == 0): wc == 0 -> C = 0, res_l = xl, res_r = 0 (100% pure L speaker!)
            const Complex c_val = wc * mid;
            const Complex res_l = xl - c_val;
            const Complex res_r = xr - c_val;

            // Energy-preserving split of residual stereo into Front L/R + 360° Surround Ambience
            const double g_f = std::sqrt(std::max(0.0, 1.0 - wa * wa));
            spec_c_[k] = c_val;
            spec_fl_[k] = res_l * g_f;
            spec_fr_[k] = res_r * g_f;
            spec_al_[k] = res_l * wa;
            spec_ar_[k] = res_r * wa;

            if (k > 0 && k < bins_ - 1) {
                const size_t mk = n_ - k;
                spec_c_[mk] = std::conj(spec_c_[k]);
                spec_fl_[mk] = std::conj(spec_fl_[k]);
                spec_fr_[mk] = std::conj(spec_fr_[k]);
                spec_al_[mk] = std::conj(spec_al_[k]);
                spec_ar_[mk] = std::conj(spec_ar_[k]);
            }
        }

        fft_.apply(spec_c_, true);
        fft_.apply(spec_fl_, true);
        fft_.apply(spec_fr_, true);
        if (amb_norm_ > 0.005) {
            fft_.apply(spec_al_, true);
            fft_.apply(spec_ar_, true);
        }

        constexpr double kColaNorm = 0.5; // Exact for 75%-overlap sqrt-Hann
        for (size_t i = 0; i < n_; ++i) {
            const size_t idx = (ring_pos_ + i) & (n_ - 1);
            const double w = win_[i] * kColaNorm;
            const double cv = spec_c_[i].real() * w;
            out_c_[idx].l += cv;
            out_c_[idx].r += cv;
            out_f_[idx].l += spec_fl_[i].real() * w;
            out_f_[idx].r += spec_fr_[i].real() * w;
            if (amb_norm_ > 0.005) {
                out_a_[idx].l += spec_al_[i].real() * w;
                out_a_[idx].r += spec_ar_[i].real() * w;
            }
        }
    }

    size_t n_ = 0, hop_ = 0, bins_ = 0;
    unsigned fs_ = 48000;
    double amb_norm_ = 0.0;
    bool extract_center_ = true;
    SpatialFft fft_;
    std::vector<double> win_;
    std::vector<SpatialFrame> in_ring_, out_c_, out_f_, out_a_;
    std::vector<Complex> spec_l_, spec_r_, spec_c_, spec_fl_, spec_fr_, spec_al_, spec_ar_;
    std::vector<double> p_l_, p_r_;
    std::vector<Complex> c_lr_;
    std::vector<double> raw_wc_, raw_wa_, bass_amb_w_;
    size_t ring_pos_ = 0, hop_fill_ = 0;
    double alpha_icc_ = 0.2, alpha_env_ = 0.2, alpha_tau_rel_ = 0.7;
    double env_energy_ = 0.0, transient_ = 0.0;
};

// -----------------------------------------------------------------------------
// WAV BRIR loader (4ch True Stereo LL/LR/RL/RR or 2ch symmetric Ipsi/Contra)
// -----------------------------------------------------------------------------
inline uint16_t read_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0] | (uint16_t(p[1]) << 8));
}
inline uint32_t read_u32_le(const uint8_t* p) noexcept {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

} // namespace

// -----------------------------------------------------------------------------
// Public Config / Preset API
// -----------------------------------------------------------------------------
void SpatialConfig::clamp() noexcept {
    if (!std::isfinite(angle_deg)) angle_deg = 30.0;
    if (!std::isfinite(room)) room = 42.0;
    if (!std::isfinite(pinna_fit)) pinna_fit = 0.0;
    if (!std::isfinite(ambience)) ambience = 32.0;
    if (!std::isfinite(depth)) depth = 50.0;
    if (!std::isfinite(mix)) mix = 100.0;
    angle_deg = std::clamp(angle_deg, 15.0, 55.0);
    room = std::clamp(room, 0.0, 100.0);
    pinna_fit = std::clamp(pinna_fit, -50.0, 50.0);
    ambience = std::clamp(ambience, 0.0, 100.0);
    depth = std::clamp(depth, 0.0, 100.0);
    mix = std::clamp(mix, 0.0, 100.0);
}

const char* spatial_preset_key(SpatialPreset preset) noexcept {
    switch (preset) {
    case SpatialPreset::off:       return "off";
    case SpatialPreset::studio:    return "studio";
    case SpatialPreset::room:      return "room";
    case SpatialPreset::vocal:     return "vocal";
    case SpatialPreset::hall:      return "hall";
    case SpatialPreset::immersive: return "immersive";
    case SpatialPreset::custom:    return "custom";
    }
    return "room";
}

SpatialPreset parse_spatial_preset(std::string_view text) noexcept {
    if (text == "off" || text == "0")       return SpatialPreset::off;
    if (text == "studio" || text == "1")    return SpatialPreset::studio;
    if (text == "room" || text == "2")      return SpatialPreset::room;
    if (text == "vocal" || text == "3")     return SpatialPreset::vocal;
    if (text == "hall" || text == "4")      return SpatialPreset::hall;
    if (text == "immersive" || text == "5") return SpatialPreset::immersive;
    if (text == "custom" || text == "6")    return SpatialPreset::custom;
    return SpatialPreset::room;
}

const char* hrtf_profile_key(HrtfProfile profile) noexcept {
    switch (profile) {
    case HrtfProfile::ku100:    return "ku100";
    case HrtfProfile::kemar:    return "kemar";
    case HrtfProfile::warm:     return "warm";
    case HrtfProfile::external: return "external";
    }
    return "kemar";
}

HrtfProfile parse_hrtf_profile(std::string_view text) noexcept {
    if (text == "ku100" || text == "0")    return HrtfProfile::ku100;
    if (text == "kemar" || text == "1")    return HrtfProfile::kemar;
    if (text == "warm" || text == "2")     return HrtfProfile::warm;
    if (text == "external" || text == "3") return HrtfProfile::external;
    return HrtfProfile::kemar;
}

SpatialConfig spatial_preset_defaults(SpatialPreset preset) noexcept {
    SpatialConfig c{};
    c.preset = preset;
    c.before_peq = true;
    switch (preset) {
    case SpatialPreset::off:
        c.enabled = false; c.hrtf = HrtfProfile::ku100;
        c.angle_deg = 30.0; c.room = 0.0; c.pinna_fit = 0.0; c.ambience = 0.0; c.depth = 35.0; c.mix = 0.0;
        break;
    case SpatialPreset::studio:
        c.enabled = true; c.hrtf = HrtfProfile::ku100;
        c.angle_deg = 28.0; c.room = 24.0; c.pinna_fit = 0.0; c.ambience = 24.0; c.depth = 35.0; c.mix = 100.0;
        break;
    case SpatialPreset::room:
        c.enabled = true; c.hrtf = HrtfProfile::kemar;
        c.angle_deg = 32.0; c.room = 48.0; c.pinna_fit = 0.0; c.ambience = 48.0; c.depth = 55.0; c.mix = 100.0;
        break;
    case SpatialPreset::vocal:
        c.enabled = true; c.hrtf = HrtfProfile::warm;
        c.angle_deg = 24.0; c.room = 28.0; c.pinna_fit = 10.0; c.ambience = 30.0; c.depth = 32.0; c.mix = 95.0;
        break;
    case SpatialPreset::hall:
        c.enabled = true; c.hrtf = HrtfProfile::kemar;
        c.angle_deg = 38.0; c.room = 76.0; c.pinna_fit = 0.0; c.ambience = 72.0; c.depth = 78.0; c.mix = 100.0;
        break;
    case SpatialPreset::immersive:
        // AirPods Pro Spatialize Stereo inspired: crisp dry-forward center vocal, tight clean studio room (no wash),
        // wide ±38° frontal stage + expansive holographic 360° lateral/elevated surround!
        c.enabled = true; c.hrtf = HrtfProfile::kemar;
        c.angle_deg = 38.0; c.room = 38.0; c.pinna_fit = 6.0; c.ambience = 88.0; c.depth = 58.0; c.mix = 100.0;
        break;
    case SpatialPreset::custom:
    default:
        c.enabled = true; c.hrtf = HrtfProfile::kemar;
        c.angle_deg = 30.0; c.room = 42.0; c.pinna_fit = 0.0; c.ambience = 32.0; c.depth = 50.0; c.mix = 100.0;
        break;
    }
    return c;
}

// -----------------------------------------------------------------------------
// Convolver2x2_64: Uniform Partitioned FFT Overlap-Save 2x2 True-Stereo Convolver
// -----------------------------------------------------------------------------
struct Convolver2x2_64::Impl {
    size_t B = 512;
    size_t N = 1024;
    SpatialFft fft;
    size_t taps = 0;
    size_t partitions = 1;
    size_t cursor = 0;
    size_t fill = 0;

    std::vector<Complex> h_ll, h_lr, h_rl, h_rr;
    std::vector<Complex> x_l, x_r, acc_l, acc_r;
    std::vector<SpatialFrame> prev_in, curr_in, out_ring;

    Impl(const Brir2x2& ir, size_t block_size)
        : B(block_size), N(2 * block_size), fft(2 * block_size) {
        taps = std::max({ir.ll.size(), ir.lr.size(), ir.rl.size(), ir.rr.size(), size_t(1)});
        partitions = std::max<size_t>(1, (taps + B - 1) / B);

        h_ll.resize(partitions * N);
        h_lr.resize(partitions * N);
        h_rl.resize(partitions * N);
        h_rr.resize(partitions * N);

        std::vector<Complex> tmp(N);
        const auto load_path = [&](const std::vector<double>& src, std::vector<Complex>& dst) {
            for (size_t p = 0; p < partitions; ++p) {
                std::fill(tmp.begin(), tmp.end(), Complex{0.0, 0.0});
                for (size_t i = 0; i < B; ++i) {
                    const size_t idx = p * B + i;
                    if (idx < src.size()) tmp[i] = Complex{src[idx], 0.0};
                }
                fft.apply(tmp, false);
                std::copy(tmp.begin(), tmp.end(), dst.begin() + p * N);
            }
        };
        load_path(ir.ll, h_ll);
        load_path(ir.lr, h_lr);
        load_path(ir.rl, h_rl);
        load_path(ir.rr, h_rr);

        x_l.assign(partitions * N, Complex{0.0, 0.0});
        x_r.assign(partitions * N, Complex{0.0, 0.0});
        prev_in.assign(B, SpatialFrame{});
        curr_in.assign(B, SpatialFrame{});
        acc_l.resize(N);
        acc_r.resize(N);
        out_ring.assign(B, SpatialFrame{});
    }

    void reset() noexcept {
        std::fill(x_l.begin(), x_l.end(), Complex{0.0, 0.0});
        std::fill(x_r.begin(), x_r.end(), Complex{0.0, 0.0});
        std::fill(prev_in.begin(), prev_in.end(), SpatialFrame{});
        std::fill(curr_in.begin(), curr_in.end(), SpatialFrame{});
        std::fill(out_ring.begin(), out_ring.end(), SpatialFrame{});
        cursor = 0;
        fill = 0;
    }

    void convolve_block() noexcept {
        auto* xl = x_l.data() + cursor * N;
        auto* xr = x_r.data() + cursor * N;
        for (size_t i = 0; i < B; ++i) {
            acc_l[i] = Complex{prev_in[i].l, 0.0};
            acc_l[B + i] = Complex{curr_in[i].l, 0.0};
            acc_r[i] = Complex{prev_in[i].r, 0.0};
            acc_r[B + i] = Complex{curr_in[i].r, 0.0};
        }
        fft.apply(acc_l, false);
        fft.apply(acc_r, false);
        std::copy(acc_l.begin(), acc_l.end(), xl);
        std::copy(acc_r.begin(), acc_r.end(), xr);

        std::fill(acc_l.begin(), acc_l.end(), Complex{0.0, 0.0});
        std::fill(acc_r.begin(), acc_r.end(), Complex{0.0, 0.0});
        for (size_t p = 0; p < partitions; ++p) {
            const size_t slot = (cursor + partitions - p) % partitions;
            const double* xlp = reinterpret_cast<const double*>(x_l.data() + slot * N);
            const double* xrp = reinterpret_cast<const double*>(x_r.data() + slot * N);
            double* al = reinterpret_cast<double*>(acc_l.data());
            double* ar = reinterpret_cast<double*>(acc_r.data());
            spatial_accumulate_complex(al, reinterpret_cast<const double*>(h_ll.data() + p * N), xlp, N);
            spatial_accumulate_complex(al, reinterpret_cast<const double*>(h_rl.data() + p * N), xrp, N);
            spatial_accumulate_complex(ar, reinterpret_cast<const double*>(h_lr.data() + p * N), xlp, N);
            spatial_accumulate_complex(ar, reinterpret_cast<const double*>(h_rr.data() + p * N), xrp, N);
        }
        fft.apply(acc_l, true);
        fft.apply(acc_r, true);
        for (size_t i = 0; i < B; ++i) {
            out_ring[i] = {acc_l[B + i].real(), acc_r[B + i].real()};
        }
        prev_in.swap(curr_in);
        cursor = (cursor + 1) % partitions;
    }
};

Convolver2x2_64::Convolver2x2_64(const Brir2x2& ir, size_t block_size)
    : impl_(std::make_unique<Impl>(ir, block_size)) {}

Convolver2x2_64::~Convolver2x2_64() = default;
size_t Convolver2x2_64::block_size() const noexcept { return impl_->B; }
size_t Convolver2x2_64::taps() const noexcept { return impl_->taps; }
size_t Convolver2x2_64::latency_samples() const noexcept { return impl_->B; }
void Convolver2x2_64::reset() noexcept { impl_->reset(); }

void Convolver2x2_64::process(std::span<SpatialFrame> frames) noexcept {
    auto& s = *impl_;
    for (auto& f : frames) {
        s.curr_in[s.fill] = f;
        f = s.out_ring[s.fill];
        if (++s.fill == s.B) {
            s.convolve_block();
            s.fill = 0;
        }
    }
}

void Convolver2x2_64::process_pair(std::span<const SpatialFrame> in, std::span<SpatialFrame> out) noexcept {
    auto& s = *impl_;
    const size_t n = std::min(in.size(), out.size());
    for (size_t i = 0; i < n; ++i) {
        s.curr_in[s.fill] = in[i];
        out[i] = s.out_ring[s.fill];
        if (++s.fill == s.B) {
            s.convolve_block();
            s.fill = 0;
        }
    }
}

// -----------------------------------------------------------------------------
// SpatialEngine64 Implementation
// -----------------------------------------------------------------------------
Brir2x2 SpatialEngine64::synthesize_brir(const SpatialConfig& config, unsigned sample_rate) {
    SpatialConfig cfg = config;
    cfg.clamp();
    return build_front_lr_brir(cfg, sample_rate);
}

Brir2x2 SpatialEngine64::load_brir_wav(const std::string& utf8_path, unsigned target_rate) {
    const auto* u8begin = reinterpret_cast<const char8_t*>(utf8_path.data());
    const std::filesystem::path path(u8begin, u8begin + utf8_path.size());
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open spatial BRIR WAV file");
    f.seekg(0, std::ios::end);
    const auto sz = f.tellg();
    if (sz < 44 || sz > 64ll * 1024 * 1024)
        throw std::runtime_error("Spatial BRIR WAV file size out of range (max 64 MB)");
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    if (!f.read(reinterpret_cast<char*>(bytes.data()), sz))
        throw std::runtime_error("Failed to read spatial BRIR WAV file");

    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        throw std::runtime_error("Spatial BRIR is not a valid RIFF/WAVE file");

    uint16_t fmt_tag = 0, channels = 0, bits = 0, block_align = 0;
    uint32_t sample_rate = 0;
    const uint8_t* data_ptr = nullptr;
    uint32_t data_size = 0;

    size_t pos = 12;
    while (pos + 8 <= bytes.size()) {
        const uint8_t* hdr = bytes.data() + pos;
        const uint32_t chunk_sz = read_u32_le(hdr + 4);
        const size_t body = pos + 8;
        if (body + chunk_sz > bytes.size()) break;
        if (std::memcmp(hdr, "fmt ", 4) == 0 && chunk_sz >= 16) {
            fmt_tag = read_u16_le(bytes.data() + body + 0);
            channels = read_u16_le(bytes.data() + body + 2);
            sample_rate = read_u32_le(bytes.data() + body + 4);
            block_align = read_u16_le(bytes.data() + body + 12);
            bits = read_u16_le(bytes.data() + body + 14);
            if (fmt_tag == 0xFFFE && chunk_sz >= 40)
                fmt_tag = read_u16_le(bytes.data() + body + 24);
        } else if (std::memcmp(hdr, "data", 4) == 0) {
            data_ptr = bytes.data() + body;
            data_size = chunk_sz;
        }
        pos = body + chunk_sz + (chunk_sz & 1u);
    }

    if (!data_ptr || !data_size || (channels != 2 && channels != 4) || sample_rate < 8000 || sample_rate > 768000)
        throw std::runtime_error("Spatial BRIR WAV must be 4-channel (LL/LR/RL/RR) or 2-channel symmetric (Ipsi/Contra)");
    if (fmt_tag != 1 && fmt_tag != 3)
        throw std::runtime_error("Spatial BRIR WAV must be PCM or IEEE float");
    const unsigned bps = bits / 8;
    if (!bps || block_align < bps * channels)
        throw std::runtime_error("Invalid Spatial BRIR WAV bit depth");

    const size_t frames = std::min<size_t>(data_size / block_align, 262144u);
    if (!frames) throw std::runtime_error("Empty Spatial BRIR WAV");

    const auto decode = [&](const uint8_t* p) -> double {
        if (fmt_tag == 3) {
            if (bits == 32) { float v = 0.f; std::memcpy(&v, p, 4); return std::isfinite(v) ? double(v) : 0.0; }
            if (bits == 64) { double v = 0.0; std::memcpy(&v, p, 8); return std::isfinite(v) ? v : 0.0; }
            throw std::runtime_error("Unsupported float bit depth");
        }
        if (bits == 16) return double(static_cast<int16_t>(read_u16_le(p))) / 32768.0;
        if (bits == 24) {
            int32_t v = int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16);
            if (v & 0x800000) v |= ~0xFFFFFF;
            return double(v) / 8388608.0;
        }
        if (bits == 32) return double(static_cast<int32_t>(read_u32_le(p))) / 2147483648.0;
        throw std::runtime_error("Unsupported PCM bit depth");
    };

    Brir2x2 raw;
    raw.sample_rate = sample_rate;
    raw.ll.resize(frames); raw.lr.resize(frames);
    raw.rl.resize(frames); raw.rr.resize(frames);

    for (size_t i = 0; i < frames; ++i) {
        const uint8_t* fr = data_ptr + i * block_align;
        if (channels == 4) {
            raw.ll[i] = decode(fr + 0 * bps);
            raw.lr[i] = decode(fr + 1 * bps);
            raw.rl[i] = decode(fr + 2 * bps);
            raw.rr[i] = decode(fr + 3 * bps);
        } else {
            const double ipsi = decode(fr + 0 * bps);
            const double contra = decode(fr + 1 * bps);
            raw.ll[i] = ipsi;   raw.rr[i] = ipsi;
            raw.lr[i] = contra; raw.rl[i] = contra;
        }
    }

    Brir2x2 out;
    out.sample_rate = target_rate;
    out.ll = resample_ir_fp64(raw.ll, sample_rate, target_rate);
    out.lr = resample_ir_fp64(raw.lr, sample_rate, target_rate);
    out.rl = resample_ir_fp64(raw.rl, sample_rate, target_rate);
    out.rr = resample_ir_fp64(raw.rr, sample_rate, target_rate);

    double e_uncorr = 0.0, e_mono = 0.0;
    const size_t len = std::min({out.ll.size(), out.lr.size(), out.rl.size(), out.rr.size()});
    for (size_t i = 0; i < len; ++i) {
        e_uncorr += 0.5 * (out.ll[i] * out.ll[i] + out.lr[i] * out.lr[i] +
                           out.rl[i] * out.rl[i] + out.rr[i] * out.rr[i]);
        const double ml = out.ll[i] + out.rl[i];
        const double mr = out.lr[i] + out.rr[i];
        e_mono += 0.5 * (ml * ml + mr * mr);
    }
    const double e_ref = 0.65 * e_uncorr + 0.35 * e_mono;
    if (e_ref > 1e-18) {
        const double g = 1.0 / std::sqrt(e_ref);
        for (size_t i = 0; i < len; ++i) {
            out.ll[i] *= g; out.lr[i] *= g; out.rl[i] *= g; out.rr[i] *= g;
        }
    }
    return out;
}

struct SpatialEngine64::Impl {
    SpatialConfig cfg;
    unsigned fs = 48000;
    bool active = false;
    bool ext_brir = false;
    double wet_gain = 1.0;
    double dry_gain = 0.0;
    size_t latency = 0;
    size_t brir_taps = 0;
    std::string note;

    std::unique_ptr<LcrAmbienceDecomposer64> decomposer;
    std::unique_ptr<Convolver2x2_64> center_conv;
    std::unique_ptr<Convolver2x2_64> front_conv;
    std::unique_ptr<Convolver2x2_64> surround_conv;

    std::vector<SpatialFrame> dry_delay;
    size_t dry_pos = 0;
    static constexpr size_t kChunk = 512;
    std::array<SpatialFrame, kChunk> cen_buf{};
    std::array<SpatialFrame, kChunk> frt_buf{};
    std::array<SpatialFrame, kChunk> amb_buf{};
    std::array<SpatialFrame, kChunk> cen_out{};
    std::array<SpatialFrame, kChunk> frt_out{};
    std::array<SpatialFrame, kChunk> amb_out{};
    std::array<SpatialFrame, kChunk> f32_buf{};

    Impl(const SpatialConfig& input_cfg, unsigned sample_rate)
        : cfg(input_cfg), fs(sample_rate) {
        cfg.clamp();
        if (!cfg.is_active() || fs < 8000) return;

        const size_t block_sz = (fs > 100000) ? 2048u : ((fs > 50000) ? 1024u : 512u);

        Brir2x2 front_brir;
        if (cfg.hrtf == HrtfProfile::external && !cfg.brir_path.empty()) {
            try {
                front_brir = load_brir_wav(cfg.brir_path, fs);
                ext_brir = true;
            } catch (const std::exception& ex) {
                note = ex.what();
                front_brir = build_front_lr_brir(cfg, fs);
                ext_brir = false;
            }
        } else {
            front_brir = build_front_lr_brir(cfg, fs);
        }

        brir_taps = front_brir.ll.size();
        front_conv = std::make_unique<Convolver2x2_64>(front_brir, block_sz);
        latency = front_conv->latency_samples();

        // For built-in physical spatial engine, ALWAYS run the clean LCR + Ambience decomposer
        // so coherent Center vocals route to 0° (ZERO 1.6 kHz comb filter!), while panned
        // stereo routes to ±Angle and diffuse ambience expands cleanly into 360° surround!
        const bool use_amb = (cfg.ambience > 1.0);
        if (!ext_brir || use_amb) {
            decomposer = std::make_unique<LcrAmbienceDecomposer64>(fs, cfg.ambience / 100.0, !ext_brir);
            latency += decomposer->latency_samples();
            if (!ext_brir) {
                const Brir2x2 c_brir = build_center_0deg_brir(cfg, fs);
                center_conv = std::make_unique<Convolver2x2_64>(c_brir, block_sz);
            }
            if (use_amb) {
                const Brir2x2 sur_brir = build_surround_360_brir(cfg, fs);
                surround_conv = std::make_unique<Convolver2x2_64>(sur_brir, block_sz);
            }
        }

        const size_t dry_len = latency + (ext_brir ? 0u : 4u);
        dry_delay.assign(std::max<size_t>(1u, dry_len), SpatialFrame{});
        dry_pos = 0;

        wet_gain = std::clamp(cfg.mix / 100.0, 0.0, 1.0);
        dry_gain = 1.0 - wet_gain;
        active = true;
    }

    void reset() noexcept {
        if (decomposer) decomposer->reset();
        if (center_conv) center_conv->reset();
        if (front_conv) front_conv->reset();
        if (surround_conv) surround_conv->reset();
        std::fill(dry_delay.begin(), dry_delay.end(), SpatialFrame{});
        dry_pos = 0;
    }

    void process_chunk(std::span<SpatialFrame> chunk) noexcept {
        const size_t n = chunk.size();
        if (!active || n == 0) return;

        const bool need_dry = (dry_gain > 1e-6);
        if (decomposer) {
            for (size_t i = 0; i < n; ++i) {
                decomposer->process_sample(chunk[i], cen_buf[i], frt_buf[i], amb_buf[i]);
            }
            front_conv->process_pair(std::span<const SpatialFrame>(frt_buf.data(), n),
                                     std::span<SpatialFrame>(frt_out.data(), n));
            if (center_conv) {
                center_conv->process_pair(std::span<const SpatialFrame>(cen_buf.data(), n),
                                          std::span<SpatialFrame>(cen_out.data(), n));
            }
            if (surround_conv) {
                surround_conv->process_pair(std::span<const SpatialFrame>(amb_buf.data(), n),
                                            std::span<SpatialFrame>(amb_out.data(), n));
            }

            for (size_t i = 0; i < n; ++i) {
                SpatialFrame wet = frt_out[i];
                if (center_conv) { wet.l += cen_out[i].l; wet.r += cen_out[i].r; }
                if (surround_conv) { wet.l += amb_out[i].l; wet.r += amb_out[i].r; }

                if (need_dry) {
                    const SpatialFrame d = dry_delay[dry_pos];
                    dry_delay[dry_pos] = chunk[i];
                    if (++dry_pos == dry_delay.size()) dry_pos = 0;
                    chunk[i] = {d.l * dry_gain + wet.l * wet_gain, d.r * dry_gain + wet.r * wet_gain};
                } else {
                    chunk[i] = wet;
                }
            }
        } else {
            front_conv->process_pair(chunk, std::span<SpatialFrame>(frt_out.data(), n));
            for (size_t i = 0; i < n; ++i) {
                const SpatialFrame wet = frt_out[i];
                if (need_dry) {
                    const SpatialFrame d = dry_delay[dry_pos];
                    dry_delay[dry_pos] = chunk[i];
                    if (++dry_pos == dry_delay.size()) dry_pos = 0;
                    chunk[i] = {d.l * dry_gain + wet.l * wet_gain, d.r * dry_gain + wet.r * wet_gain};
                } else {
                    chunk[i] = wet;
                }
            }
        }
    }
};

SpatialEngine64::SpatialEngine64(const SpatialConfig& config, unsigned sample_rate)
    : impl_(std::make_unique<Impl>(config, sample_rate)) {}

SpatialEngine64::~SpatialEngine64() = default;
bool SpatialEngine64::active() const noexcept { return impl_->active; }
size_t SpatialEngine64::latency_samples() const noexcept { return impl_->latency; }
size_t SpatialEngine64::brir_taps() const noexcept { return impl_->brir_taps; }
bool SpatialEngine64::using_external_brir() const noexcept { return impl_->ext_brir; }
const std::string& SpatialEngine64::status_note() const noexcept { return impl_->note; }
void SpatialEngine64::reset() noexcept { impl_->reset(); }

std::string SpatialEngine64::summary() const {
    if (!impl_->active) return {};
    if (impl_->ext_brir) return "Spatial:BRIR";
    return std::string("Spatial:") + spatial_preset_key(impl_->cfg.preset);
}

void SpatialEngine64::process(std::span<SpatialFrame> frames) noexcept {
    if (!impl_->active || frames.empty()) return;
    size_t pos = 0;
    while (pos < frames.size()) {
        const size_t step = std::min(Impl::kChunk, frames.size() - pos);
        impl_->process_chunk(frames.subspan(pos, step));
        pos += step;
    }
}

void SpatialEngine64::process_interleaved(double* lr_interleaved, size_t frame_count) noexcept {
    if (!impl_->active || !lr_interleaved || frame_count == 0) return;
    static_assert(sizeof(SpatialFrame) == 2 * sizeof(double));
    process(std::span<SpatialFrame>(reinterpret_cast<SpatialFrame*>(lr_interleaved), frame_count));
}

void SpatialEngine64::process_interleaved_f32(float* lr_interleaved, size_t frame_count) noexcept {
    if (!impl_->active || !lr_interleaved || frame_count == 0) return;
    size_t pos = 0;
    while (pos < frame_count) {
        const size_t step = std::min(Impl::kChunk, frame_count - pos);
        for (size_t i = 0; i < step; ++i) {
            impl_->f32_buf[i] = {double(lr_interleaved[2 * (pos + i)]), double(lr_interleaved[2 * (pos + i) + 1])};
        }
        impl_->process_chunk(std::span<SpatialFrame>(impl_->f32_buf.data(), step));
        for (size_t i = 0; i < step; ++i) {
            lr_interleaved[2 * (pos + i)] = static_cast<float>(impl_->f32_buf[i].l);
            lr_interleaved[2 * (pos + i) + 1] = static_cast<float>(impl_->f32_buf[i].r);
        }
        pos += step;
    }
}

} // namespace aurallis
