#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "bridge.hpp"

namespace dsd {

// Lightweight, zero-allocation real-time 32-band FFT spectrum & stereo peak analyzer.
// Designed to run on the stream() polling thread so it never touches the hardware
// ASIO callback or blocks DspWorker.
class RealtimeSpectrum {
public:
    static constexpr size_t kFftSize = 2048;
    static constexpr size_t kBands = 32;
    static constexpr double kMinFreq = 24.0;
    static constexpr double kMaxFreq = 20000.0;
    static constexpr double kFloorDb = -78.0;

    RealtimeSpectrum() {
        constexpr double two_pi = 6.28318530717958647692;
        for (size_t i = 0; i < kFftSize; ++i) {
            window_[i] = static_cast<float>(0.5 * (1.0 - std::cos(two_pi * double(i) / double(kFftSize - 1))));
        }
        // Precompute bit-reversal table and twiddle factors for radix-2 DIT FFT
        for (size_t i = 0; i < kFftSize; ++i) {
            size_t x = i, r = 0;
            for (size_t b = 1; b < kFftSize; b <<= 1) {
                r = (r << 1) | (x & 1u);
                x >>= 1;
            }
            bitrev_[i] = static_cast<uint16_t>(r);
        }
        for (size_t i = 0; i < kFftSize / 2; ++i) {
            const double angle = -two_pi * double(i) / double(kFftSize);
            twiddle_re_[i] = static_cast<float>(std::cos(angle));
            twiddle_im_[i] = static_cast<float>(std::sin(angle));
        }
        // Precompute logarithmic band edge frequencies (32 bands from 24 Hz to 20 kHz)
        const double ratio = kMaxFreq / kMinFreq;
        for (size_t b = 0; b <= kBands; ++b) {
            band_edges_[b] = kMinFreq * std::pow(ratio, double(b) / double(kBands));
        }
        last_emit_ = Clock::now();
    }

    void reset() {
        ring_.fill(0.0f);
        write_pos_ = 0;
        filled_ = 0;
        dec_acc_ = 0.0;
        dec_count_ = 0;
        peak_l_ = 0.0;
        peak_r_ = 0.0;
        ovr_l_ = false;
        ovr_r_ = false;
        eff_rate_ = 0.0;
        active_ = false;
    }

    void push(unsigned sample_rate, std::span<const Frame> frames, double out_gain = 1.0) {
        if (!sample_rate || frames.empty()) return;
        const unsigned dec = std::max(1u, sample_rate / 48000u);
        const double next_eff = double(sample_rate) / double(dec);
        if (std::abs(next_eff - eff_rate_) > 1.0) {
            reset();
            eff_rate_ = next_eff;
        }
        active_ = true;
        last_audio_ = Clock::now();
        const double g = std::max(0.0, out_gain);

        for (const auto& f : frames) {
            const double al = std::abs(f.l) * g;
            const double ar = std::abs(f.r) * g;
            if (al > peak_l_) peak_l_ = al;
            if (ar > peak_r_) peak_r_ = ar;
            if (al >= 0.9999) ovr_l_ = true;
            if (ar >= 0.9999) ovr_r_ = true;

            const double mono = g > 0.0 ? (0.5 * (f.l + f.r)) : 0.0;
            if (dec == 1u) {
                ring_[write_pos_] = static_cast<float>(mono);
                write_pos_ = (write_pos_ + 1u) & (kFftSize - 1u);
                if (filled_ < kFftSize) ++filled_;
            } else {
                dec_acc_ += mono;
                if (++dec_count_ >= dec) {
                    ring_[write_pos_] = static_cast<float>(dec_acc_ / double(dec));
                    write_pos_ = (write_pos_ + 1u) & (kFftSize - 1u);
                    if (filled_ < kFftSize) ++filled_;
                    dec_acc_ = 0.0;
                    dec_count_ = 0;
                }
            }
        }
    }

    // Call periodically from stream() loop; emits compact @spec line at ~25 Hz.
    // Format: @spec\t<delay_ms>,<L>,<R>,<b0>,...,<b31>
    void maybe_emit(std::ostream& out, int delay_ms = 0) {
        const auto now = Clock::now();
        if (now - last_emit_ < std::chrono::milliseconds(40)) return;
        last_emit_ = now;
        const int clamped_delay = std::clamp(delay_ms, 0, 7000);

        if (!active_) return;
        // Stop emitting once input has been silent/absent for > 600 ms
        if (now - last_audio_ > std::chrono::milliseconds(600)) {
            if (!sent_zero_) {
                out << "@spec\t" << clamped_delay << ",0,0";
                for (size_t b = 0; b < kBands; ++b) out << ",0";
                out << ",-999,-999,0\n";
                sent_zero_ = true;
            }
            peak_l_ = 0.0;
            peak_r_ = 0.0;
            ovr_l_ = false;
            ovr_r_ = false;
            return;
        }
        sent_zero_ = false;
        if (filled_ < 256 || eff_rate_ <= 0.0) return;

        // Copy latest kFftSize samples with Hann window into bit-reversed FFT buffer
        const size_t start = write_pos_;
        for (size_t i = 0; i < kFftSize; ++i) {
            const float sample = ring_[(start + i) & (kFftSize - 1u)] * window_[i];
            const uint16_t rev = bitrev_[i];
            re_[rev] = sample;
            im_[rev] = 0.0f;
        }

        // Iterative radix-2 Cooley-Tukey FFT
        for (size_t len = 2; len <= kFftSize; len <<= 1) {
            const size_t half = len >> 1;
            const size_t step = kFftSize / len;
            for (size_t i = 0; i < kFftSize; i += len) {
                for (size_t j = 0; j < half; ++j) {
                    const float wr = twiddle_re_[j * step];
                    const float wi = twiddle_im_[j * step];
                    const size_t u = i + j;
                    const size_t v = u + half;
                    const float tr = re_[v] * wr - im_[v] * wi;
                    const float ti = re_[v] * wi + im_[v] * wr;
                    re_[v] = re_[u] - tr;
                    im_[v] = im_[u] - ti;
                    re_[u] += tr;
                    im_[u] += ti;
                }
            }
        }

        // Hann coherent gain normalization: 2 / (0.5 * N) = 4 / N
        const double norm = 4.0 / double(kFftSize);
        const double bin_hz = eff_rate_ / double(kFftSize);
        const size_t max_bin = kFftSize / 2 - 1;

        const int lvl_l = to_level(peak_l_);
        const int lvl_r = to_level(peak_r_);
        const int db_l_x10 = to_db_x10(peak_l_);
        const int db_r_x10 = to_db_x10(peak_r_);
        const int ovr_mask = (ovr_l_ ? 1 : 0) | (ovr_r_ ? 2 : 0);
        peak_l_ = 0.0;
        peak_r_ = 0.0;
        ovr_l_ = false;
        ovr_r_ = false;

        line_.clear();
        line_ += "@spec\t";
        line_ += std::to_string(clamped_delay);
        line_ += ',';
        line_ += std::to_string(lvl_l);
        line_ += ',';
        line_ += std::to_string(lvl_r);

        for (size_t b = 0; b < kBands; ++b) {
            const double f0 = band_edges_[b];
            const double f1 = band_edges_[b + 1];
            const double fc = std::sqrt(f0 * f1);
            size_t k0 = static_cast<size_t>(std::floor(f0 / bin_hz));
            size_t k1 = static_cast<size_t>(std::ceil(f1 / bin_hz));
            k0 = std::clamp<size_t>(k0, 1u, max_bin);
            k1 = std::clamp<size_t>(k1, k0, max_bin);

            // Peak-weighted RMS blend gives crisp transients without noisy jitter
            double sum_sq = 0.0;
            double max_mag = 0.0;
            for (size_t k = k0; k <= k1; ++k) {
                const double mag = std::hypot(double(re_[k]), double(im_[k])) * norm;
                sum_sq += mag * mag;
                if (mag > max_mag) max_mag = mag;
            }
            const double rms = std::sqrt(sum_sq / double(k1 - k0 + 1u));
            const double mag = 0.65 * max_mag + 0.35 * rms;
            // Subtle +2.5 dB/decade perceptual tilt above 250 Hz (classic audiophile RTA visual balance)
            const double tilt_db = fc > 250.0 ? 2.8 * std::log10(fc / 250.0) : 0.0;
            const double db = (mag > 1e-12 ? 20.0 * std::log10(mag) : -120.0) + tilt_db;
            const int pct = std::clamp<int>(static_cast<int>(std::lround((db - kFloorDb) / (-kFloorDb) * 99.0)), 0, 99);
            line_ += ',';
            line_ += std::to_string(pct);
        }
        line_ += ',';
        line_ += std::to_string(db_l_x10);
        line_ += ',';
        line_ += std::to_string(db_r_x10);
        line_ += ',';
        line_ += std::to_string(ovr_mask);
        line_ += '\n';
        out << line_;
    }

private:
    using Clock = std::chrono::steady_clock;

    static int to_level(double peak) {
        if (peak <= 1e-12) return 0;
        const double db = 20.0 * std::log10(peak);
        return std::clamp<int>(static_cast<int>(std::lround((db + 60.0) / 60.0 * 99.0)), 0, 99);
    }

    static int to_db_x10(double peak) {
        if (peak <= 1e-5) return -999;
        return std::clamp<int>(static_cast<int>(std::lround(200.0 * std::log10(peak))), -960, 240);
    }

    std::array<float, kFftSize> window_{};
    std::array<uint16_t, kFftSize> bitrev_{};
    std::array<float, kFftSize / 2> twiddle_re_{};
    std::array<float, kFftSize / 2> twiddle_im_{};
    std::array<double, kBands + 1> band_edges_{};

    std::array<float, kFftSize> ring_{};
    std::array<float, kFftSize> re_{};
    std::array<float, kFftSize> im_{};

    size_t write_pos_ = 0;
    size_t filled_ = 0;
    double dec_acc_ = 0.0;
    unsigned dec_count_ = 0;
    double eff_rate_ = 0.0;
    double peak_l_ = 0.0;
    double peak_r_ = 0.0;
    bool ovr_l_ = false;
    bool ovr_r_ = false;
    bool active_ = false;
    bool sent_zero_ = true;
    Clock::time_point last_emit_{};
    Clock::time_point last_audio_{};
    std::string line_;
};

} // namespace dsd
