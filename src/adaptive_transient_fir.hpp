#pragma once
#include "nonuniform_fir.hpp"
#include "reference_fir.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <vector>

namespace dsd {

// Design 4 (aura-analog-adaptive-transient): Zero-phase, stereo-linked, block-size-invariant
// Transient-Adaptive Dual-Path 2x FIR with Lightweight Zero-Phase HPSS Tonal Protection.
// - Steady-state path: aura-dpss-gauss-long (1537 taps, anchor 768, -220 dB stopband, 1e-13 dB ripple)
// - Transient path:    aura-analog-nonring-gauss (129 taps, anchor 64 -> aligned to exact anchor 768, 5.47% overshoot, -135 dB)
// - Zero-phase HPSS tonal protection (inside the existing 384-sample look-ahead window, ZERO extra latency):
//     Uses an absolute-grid 64-pt STFT (hop=16, 75% Hann overlap) -> 128-pt zero-padded 2x IFFT
//     to separate sustained HF tonal lines (cymbals, strings, harmonics >= 4 kHz) from localized
//     percussive/step transients. Sustained HF tones are compensated back to the flat steady-state
//     passband response S(w) even during drum hits / step attacks, preventing HF pumping while
//     preserving exact 0-diff identity on stationary signals and < 6% overshoot on transients.
class AdaptiveTransientFir {
public:
    AdaptiveTransientFir(ReferenceKernel steady, ReferenceKernel transient)
        : steady_fir_(steady.taps, 2, steady.anchor, 256),
          anchor_(steady.anchor),
          tr_half_(static_cast<unsigned>(transient.taps.size() / 2)),
          tr_in_half_(tr_half_ / 2),
          tr_even_(tr_in_half_ * 2 + 1),
          tr_odd_(tr_in_half_ * 2),
          t_emit_(steady.anchor) {
        for (size_t p = 0; p < tr_even_.size(); ++p) tr_even_[p] = transient.taps[2 * p];
        for (size_t p = 0; p < tr_odd_.size(); ++p) tr_odd_[p] = transient.taps[2 * p + 1];
        double sum = 0.;
        for (int d = -smooth_r; d <= smooth_r; ++d) {
            const double w = std::exp(-0.5 * (double(d) / smooth_sigma) * (double(d) / smooth_sigma));
            gauss_[static_cast<size_t>(d + smooth_r)] = w;
            sum += w;
        }
        for (auto& w : gauss_) w /= sum;

        // Precompute periodic Hann windows for exact COLA (sum w^2 == 1.5 for both even and odd 2x samples).
        constexpr double pi = std::numbers::pi;
        for (size_t n = 0; n < stft_n; ++n)
            win_in_[n] = 0.5 * (1.0 - std::cos(2.0 * pi * double(n) / double(stft_n)));
        for (size_t p = 0; p < stft_n2; ++p)
            win_out_[p] = 0.5 * (1.0 - std::cos(2.0 * pi * double(p) / double(stft_n2)));

        // Precompute exact zero-phase frequency-response delta: S(w_f) - T(w_f) for f = 0..stft_n/2.
        // Force bins f < hpss_min_bin (~3.4 kHz @ 44.1 kHz) to 0 so DC / low-mid step edges stay 100% transient.
        for (size_t f = 0; f <= stft_n / 2; ++f) {
            if (f < hpss_min_bin) {
                delta_resp_[f] = 0.0;
                continue;
            }
            const double w2x = pi * double(f) / double(stft_n); // 2*pi*(f/64)/(2) = pi*f/64
            double s_gain = 0.0;
            for (size_t i = 0; i < steady.taps.size(); ++i)
                s_gain += steady.taps[i] * std::cos(w2x * (double(i) - double(steady.anchor)));
            double t_gain = 0.0;
            for (size_t i = 0; i < transient.taps.size(); ++i)
                t_gain += transient.taps[i] * std::cos(w2x * (double(i) - double(tr_half_)));
            delta_resp_[f] = 0.5 * (s_gain - t_gain);
        }
    }

    const std::vector<Frame>& run(std::span<const Frame> input) {
        // Append incoming input frames to our history buffer before running steady_fir_.
        hist_.insert(hist_.end(), input.begin(), input.end());
        const auto& steady_out = steady_fir_.run(input);
        output_.resize(steady_out.size());
        if (steady_out.empty()) return output_;

        const uint64_t u_first = t_emit_ - anchor_;
        const uint64_t u_last = u_first + steady_out.size() - 1;
        const int64_t k_min = static_cast<int64_t>(u_first / 2);
        const int64_t k_max = static_cast<int64_t>(u_last / 2) + 1;

        // Precompute stereo-linked transient energy e_inst over the exact required window.
        constexpr int64_t pad_raw = dilate_r + smooth_r;
        const int64_t e_lo = k_min - pad_raw - slow_r;
        const int64_t e_hi = k_max + pad_raw + slow_r;
        const size_t e_len = static_cast<size_t>(e_hi - e_lo + 1);
        prefix_.resize(e_len + 1);
        prefix_[0] = 0.;
        for (size_t i = 0; i < e_len; ++i) {
            const int64_t j = e_lo + static_cast<int64_t>(i);
            const Frame xm = at(j - 1);
            const Frame x0 = at(j);
            const Frame xp = at(j + 1);
            const double hpl = xp.l - 2. * x0.l + xm.l;
            const double hpr = xp.r - 2. * x0.r + xm.r;
            const double d1l = 0.5 * (xp.l - xm.l);
            const double d1r = 0.5 * (xp.r - xm.r);
            const double el = hpl * hpl + 0.25 * d1l * d1l;
            const double er = hpr * hpr + 0.25 * d1r * d1r;
            prefix_[i + 1] = prefix_[i] + std::max(el, er);
        }

        // Compute raw transientness over [k_min - pad_raw .. k_max + pad_raw]
        const int64_t r_lo = k_min - pad_raw;
        const int64_t r_hi = k_max + pad_raw;
        const size_t r_len = static_cast<size_t>(r_hi - r_lo + 1);
        raw_.resize(r_len);
        constexpr double inv_fast = 1. / double(2 * fast_r + 1);
        constexpr double inv_slow = 1. / double(2 * slow_r + 1);
        for (size_t i = 0; i < r_len; ++i) {
            const int64_t m = r_lo + static_cast<int64_t>(i);
            const size_t idx = static_cast<size_t>(m - e_lo);
            const double e_fast = (prefix_[idx + fast_r + 1] - prefix_[idx - fast_r]) * inv_fast;
            const double e_slow = (prefix_[idx + slow_r + 1] - prefix_[idx - slow_r]) * inv_slow;
            const double ratio = e_fast / (e_slow + 1e-16);
            const double t = std::clamp((ratio - 3.2) / (8.5 - 3.2), 0., 1.);
            raw_[i] = t * t * (3. - 2. * t);
        }

        // Symmetric max-dilation over +-dilate_r (preserves exact 0.0 on stationary signals!)
        const int64_t d_lo = k_min - smooth_r;
        const int64_t d_hi = k_max + smooth_r;
        const size_t d_len = static_cast<size_t>(d_hi - d_lo + 1);
        dilated_.resize(d_len);
        for (size_t i = 0; i < d_len; ++i) {
            const size_t center = static_cast<size_t>((d_lo + static_cast<int64_t>(i)) - r_lo);
            double mx = 0.;
            for (int64_t o = -dilate_r; o <= dilate_r; ++o)
                mx = std::max(mx, raw_[center + static_cast<size_t>(o)]);
            dilated_[i] = mx;
        }

        // Zero-phase Gaussian smooth over +-smooth_r -> alpha_[k - k_min]
        const size_t a_len = static_cast<size_t>(k_max - k_min + 1);
        alpha_.resize(a_len);
        bool any_active = false;
        for (size_t i = 0; i < a_len; ++i) {
            const size_t center = static_cast<size_t>((k_min + static_cast<int64_t>(i)) - d_lo);
            double s = 0.;
            for (int d = -smooth_r; d <= smooth_r; ++d)
                s += gauss_[static_cast<size_t>(d + smooth_r)] * dilated_[center + static_cast<size_t>(d)];
            alpha_[i] = s;
            any_active |= (s > 0.);
        }

        if (!any_active) {
            std::copy(steady_out.begin(), steady_out.end(), output_.begin());
        } else {
            // Synthesize zero-phase tonal HF compensation c[u] = (S - T)(x_tonal)[u] strictly for active frames.
            // Exact absolute-grid framing ensures 100% block-size invariance and zero extra latency.
            synthesize_tonal_comp(u_first, u_last, steady_out.size());
            for (size_t idx = 0; idx < steady_out.size(); ++idx) {
                const uint64_t u = u_first + idx;
                const int64_t k = static_cast<int64_t>(u / 2);
                const bool odd = (u & 1u) != 0;
                const double a = odd
                    ? 0.5 * (alpha_[static_cast<size_t>(k - k_min)] + alpha_[static_cast<size_t>(k + 1 - k_min)])
                    : alpha_[static_cast<size_t>(k - k_min)];
                if (a <= 0.) {
                    output_[idx] = steady_out[idx];
                    continue;
                }
                const Frame tr = odd ? eval_odd(k) : eval_even(k);
                const Frame st = steady_out[idx];
                const Frame cp = tonal_comp_[idx];
                output_[idx] = {st.l + a * (tr.l - st.l + cp.l), st.r + a * (tr.r - st.r + cp.r)};
            }
        }

        t_emit_ += steady_out.size();

        // Trim input history no longer needed by future blocks (preserve margin for both alpha & HPSS STFT).
        constexpr int64_t keep_margin = std::max<int64_t>(pad_raw + slow_r, 176) + 8;
        const int64_t keep_from = k_max - keep_margin;
        if (keep_from > hist_base_) {
            const size_t drop = std::min<size_t>(hist_.size(), static_cast<size_t>(keep_from - hist_base_));
            hist_.erase(hist_.begin(), hist_.begin() + static_cast<std::ptrdiff_t>(drop));
            hist_base_ += static_cast<int64_t>(drop);
        }
        return output_;
    }

private:
    static constexpr int64_t fast_r = 4;
    static constexpr int64_t slow_r = 96;
    static constexpr int64_t dilate_r = 24;
    static constexpr int smooth_r = 12;
    static constexpr double smooth_sigma = 4.0;

    static constexpr size_t stft_n = 64;
    static constexpr size_t stft_n2 = 128;
    static constexpr int64_t stft_hop = 16;
    static constexpr int64_t stft_hop2 = 32;
    static constexpr int64_t hpss_t_rad = 4; // 9 temporal frames (+-64 input samples)
    static constexpr int hpss_f_rad = 3;     // 7 frequency bins (+-2.1 kHz @ 44.1 kHz)
    static constexpr size_t hpss_min_bin = 5;

    using Cpx = std::complex<double>;

    // Minimal deterministic in-place radix-2 Cooley-Tukey FFT (N = 64 or 128).
    template<size_t N, bool Inverse>
    static void small_fft(std::array<Cpx, N>& a) {
        size_t j = 0;
        for (size_t i = 1; i < N; ++i) {
            size_t bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        constexpr double sign = Inverse ? 1.0 : -1.0;
        for (size_t len = 2; len <= N; len <<= 1) {
            const double ang = sign * 2.0 * std::numbers::pi / double(len);
            const Cpx wlen(std::cos(ang), std::sin(ang));
            for (size_t i = 0; i < N; i += len) {
                Cpx w(1.0, 0.0);
                const size_t half = len >> 1;
                for (size_t k = 0; k < half; ++k) {
                    const Cpx u = a[i + k];
                    const Cpx v = a[i + k + half] * w;
                    a[i + k] = u + v;
                    a[i + k + half] = u - v;
                    w *= wlen;
                }
            }
        }
    }

    static double median9(std::array<double, 9>& v) {
        std::nth_element(v.begin(), v.begin() + 4, v.end());
        return v[4];
    }

    static double median_small(double* data, size_t n) {
        std::nth_element(data, data + n / 2, data + n);
        return data[n / 2];
    }

    static int64_t floor_div(int64_t a, int64_t b) {
        int64_t q = a / b;
        int64_t r = a % b;
        if (r != 0 && ((r < 0) != (b < 0))) --q;
        return q;
    }

    void synthesize_tonal_comp(uint64_t u_first, uint64_t u_last, size_t out_len) {
        tonal_comp_.assign(out_len, Frame{0.0, 0.0});
        // Find exact synthesis frame range [m_lo .. m_hi] overlapping [u_first .. u_last]
        // Frame m covers 2x output indices [32*m .. 32*m + 127].
        const int64_t uf = static_cast<int64_t>(u_first);
        const int64_t ul = static_cast<int64_t>(u_last);
        const int64_t m_lo = floor_div(uf - static_cast<int64_t>(stft_n2 - 1), stft_hop2);
        const int64_t m_hi = floor_div(ul, stft_hop2);

        const int64_t a_lo = m_lo - hpss_t_rad;
        const int64_t a_hi = m_hi + hpss_t_rad;
        const size_t n_frames = static_cast<size_t>(a_hi - a_lo + 1);
        constexpr size_t bins = stft_n / 2 + 1;

        stft_spec_l_.resize(n_frames * bins);
        stft_spec_r_.resize(n_frames * bins);
        stft_mag_l_.resize(n_frames * bins);
        stft_mag_r_.resize(n_frames * bins);

        std::array<Cpx, stft_n> buf_l{}, buf_r{};
        for (size_t fi = 0; fi < n_frames; ++fi) {
            const int64_t j0 = (a_lo + static_cast<int64_t>(fi)) * stft_hop;
            for (size_t n = 0; n < stft_n; ++n) {
                const Frame x = at(j0 + static_cast<int64_t>(n));
                const double w = win_in_[n];
                buf_l[n] = Cpx(x.l * w, 0.0);
                buf_r[n] = Cpx(x.r * w, 0.0);
            }
            small_fft<stft_n, false>(buf_l);
            small_fft<stft_n, false>(buf_r);
            const size_t base = fi * bins;
            for (size_t f = 0; f < bins; ++f) {
                stft_spec_l_[base + f] = buf_l[f];
                stft_spec_r_[base + f] = buf_r[f];
                stft_mag_l_[base + f] = std::abs(buf_l[f]);
                stft_mag_r_[base + f] = std::abs(buf_r[f]);
            }
        }

        // Exact COLA normalization: sum_r w^2 = 1.5, and 128-pt IFFT scaled by 1/64 -> inv = 1 / 96.0.
        constexpr double ola_scale = 1.0 / (1.5 * double(stft_n));
        std::array<Cpx, stft_n2> syn_l{}, syn_r{};
        std::array<double, 9> tbuf{};
        std::array<double, 2 * hpss_f_rad + 1> fbuf{};

        for (int64_t m = m_lo; m <= m_hi; ++m) {
            const size_t fi = static_cast<size_t>(m - a_lo);
            const size_t base = fi * bins;
            syn_l.fill(Cpx(0.0, 0.0));
            syn_r.fill(Cpx(0.0, 0.0));

            for (size_t f = hpss_min_bin; f < bins; ++f) {
                const double dr = delta_resp_[f];
                if (dr == 0.0) continue;

                // Per-channel harmonic (temporal median) vs percussive (spectral median) Wiener mask
                const auto tonal_weight = [&](const std::vector<double>& mag) -> double {
                    for (int64_t dt = -hpss_t_rad; dt <= hpss_t_rad; ++dt)
                        tbuf[static_cast<size_t>(dt + hpss_t_rad)] = mag[(fi + static_cast<size_t>(dt)) * bins + f];
                    const double h = median9(tbuf);
                    size_t fn = 0;
                    const int f_lo = std::max<int>(1, static_cast<int>(f) - hpss_f_rad);
                    const int f_hi = std::min<int>(static_cast<int>(bins - 1), static_cast<int>(f) + hpss_f_rad);
                    for (int fk = f_lo; fk <= f_hi; ++fk) fbuf[fn++] = mag[base + static_cast<size_t>(fk)];
                    const double p = median_small(fbuf.data(), fn);
                    const double h2 = h * h, p2 = p * p;
                    const double h4 = h2 * h2, p4 = p2 * p2;
                    return h4 / (h4 + p4 + 1e-30);
                };

                const double wl = tonal_weight(stft_mag_l_) * dr;
                const double wr = tonal_weight(stft_mag_r_) * dr;
                const Cpx cl = stft_spec_l_[base + f] * wl;
                const Cpx cr = stft_spec_r_[base + f] * wr;
                if (f == stft_n / 2) {
                    syn_l[f] = cl * 0.5;
                    syn_l[stft_n2 - f] = std::conj(cl) * 0.5;
                    syn_r[f] = cr * 0.5;
                    syn_r[stft_n2 - f] = std::conj(cr) * 0.5;
                } else {
                    syn_l[f] = cl;
                    syn_l[stft_n2 - f] = std::conj(cl);
                    syn_r[f] = cr;
                    syn_r[stft_n2 - f] = std::conj(cr);
                }
            }

            small_fft<stft_n2, true>(syn_l);
            small_fft<stft_n2, true>(syn_r);

            const int64_t u0 = m * stft_hop2;
            const int64_t p_lo = std::max<int64_t>(0, uf - u0);
            const int64_t p_hi = std::min<int64_t>(static_cast<int64_t>(stft_n2 - 1), ul - u0);
            for (int64_t p = p_lo; p <= p_hi; ++p) {
                const size_t out_idx = static_cast<size_t>((u0 + p) - uf);
                const double w = win_out_[static_cast<size_t>(p)] * ola_scale;
                tonal_comp_[out_idx].l += syn_l[static_cast<size_t>(p)].real() * w;
                tonal_comp_[out_idx].r += syn_r[static_cast<size_t>(p)].real() * w;
            }
        }
    }

    Frame at(int64_t j) const {
        if (j < hist_base_) return {0., 0.};
        const size_t idx = static_cast<size_t>(j - hist_base_);
        return idx < hist_.size() ? hist_[idx] : Frame{0., 0.};
    }

    Frame eval_even(int64_t k) const {
        double sl = 0., sr = 0.;
        const int64_t top = k + static_cast<int64_t>(tr_in_half_);
        for (size_t p = 0; p < tr_even_.size(); ++p) {
            const Frame f = at(top - static_cast<int64_t>(p));
            const double w = tr_even_[p];
            sl += w * f.l;
            sr += w * f.r;
        }
        return {sl, sr};
    }

    Frame eval_odd(int64_t k) const {
        double sl = 0., sr = 0.;
        const int64_t top = k + static_cast<int64_t>(tr_in_half_);
        for (size_t p = 0; p < tr_odd_.size(); ++p) {
            const Frame f = at(top - static_cast<int64_t>(p));
            const double w = tr_odd_[p];
            sl += w * f.l;
            sr += w * f.r;
        }
        return {sl, sr};
    }

    NonuniformFir steady_fir_;
    unsigned anchor_, tr_half_, tr_in_half_;
    std::vector<double> tr_even_, tr_odd_;
    std::array<double, 2 * smooth_r + 1> gauss_{};
    std::array<double, stft_n> win_in_{};
    std::array<double, stft_n2> win_out_{};
    std::array<double, stft_n / 2 + 1> delta_resp_{};
    std::vector<Frame> hist_, output_, tonal_comp_;
    int64_t hist_base_ = 0;
    uint64_t t_emit_ = 0;
    std::vector<double> prefix_, raw_, dilated_, alpha_;
    std::vector<Cpx> stft_spec_l_, stft_spec_r_;
    std::vector<double> stft_mag_l_, stft_mag_r_;
};

} // namespace dsd
