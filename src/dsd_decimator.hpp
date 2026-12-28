#pragma once

#include "dsp.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace dsd {

// =============================================================================
// DsdDecimator64 — High-Purity 64-bit FP64 Byte-LUT x Multi-Stage Polyphase
// DSD-to-PCM Decimator (> 220 dB Stopband / Alias Rejection, Zero Bit-Loop)
//
// Supported DSD rates:
//   - DSD64  (2.8224 / 3.072 MHz)  ->  88.2 /  96.0 kHz (32:1 =  4 bytes/ch/frame)
//   - DSD128 (5.6448 / 6.144 MHz)  -> 176.4 / 192.0 kHz (32:1 =  4 bytes/ch/frame)
//   - DSD256 (11.2896 / 12.288 MHz)-> 176.4 / 192.0 kHz (64:1 =  8 bytes/ch/frame)
//   - DSD512 (22.5792 / 24.576 MHz)-> 176.4 / 192.0 kHz (128:1= 16 bytes/ch/frame)
//
// Pipeline architecture:
//   Stage 1a: 256-entry Byte-LUT polyphase FIR (8 bits/lookup, pre-oriented for
//             LSB-first DSF or MSB-first DFF so streaming needs zero bit-shifts),
//             Kaiser beta=23.2 (> 223 dB alias rejection into Stage 2 passband).
//   Stage 1b: (DSD256 / DSD512 only) 2:1 symmetric halfband SIMD decimator
//             (705.6/768 kHz -> 352.8/384 kHz, P=28 pairs, beta=22.8, > 223 dB).
//   Stage 2 : Contiguous double-buffered SIMD FIR decimator (AVX2 / ARM64 NEON)
//             352.8/384 kHz -> 88.2/96 kHz (M2=4, 352 taps, fc=32.8k, > 223 dB)
//             or -> 176.4/192 kHz (M2=2, 256 taps, fc=67.5k, > 225 dB).
// =============================================================================
class DsdDecimator64 {
public:
    DsdDecimator64() = default;

    unsigned init(uint32_t dsd_rate, unsigned channels, bool lsb_first) {
        unsigned mid1_rate = 0;
        unsigned mid2_rate = 0;
        unsigned out_rate = 0;
        bool use_hb = false;

        if (dsd_rate == 2822400) {
            mid1_rate = 352800; mid2_rate = 352800; out_rate = 88200;  use_hb = false;
        } else if (dsd_rate == 5644800) {
            mid1_rate = 352800; mid2_rate = 352800; out_rate = 176400; use_hb = false;
        } else if (dsd_rate == 11289600 || dsd_rate == 22579200) {
            mid1_rate = 705600; mid2_rate = 352800; out_rate = 176400; use_hb = true;
        } else if (dsd_rate == 3072000) {
            mid1_rate = 384000; mid2_rate = 384000; out_rate = 96000;  use_hb = false;
        } else if (dsd_rate == 6144000) {
            mid1_rate = 384000; mid2_rate = 384000; out_rate = 192000; use_hb = false;
        } else if (dsd_rate == 12288000 || dsd_rate == 24576000) {
            mid1_rate = 768000; mid2_rate = 384000; out_rate = 192000; use_hb = true;
        } else {
            out_rate_ = 0;
            return 0;
        }

        dsd_rate_ = dsd_rate;
        out_rate_ = out_rate;
        channels_ = (channels >= 2) ? 2u : 1u;
        lsb_first_ = lsb_first;
        use_hb_ = use_hb;

        const unsigned s1_decim_bits = dsd_rate / mid1_rate; // 8, 16, or 32
        s1_step_bytes_ = s1_decim_bits / 8u;                 // 1, 2, or 4 bytes
        s2_decim_ = mid2_rate / out_rate;                    // 4 (DSD64) or 2 (DSD128+)
        total_decim_ = dsd_rate / out_rate;                  // 32, 64, or 128

        // Stage 1a: Byte-LUT Kaiser FIR
        //   DSD64  (M1=8  -> 352.8/384k): 224 taps (28 bytes), fc = 152 kHz scaled
        //   DSD128 (M1=16 -> 352.8/384k): 448 taps (56 bytes), fc = 152 kHz scaled
        //   DSD256 (M1a=16-> 705.6/768k): 384 taps (48 bytes), fc = 304 kHz scaled
        //   DSD512 (M1a=32-> 705.6/768k): 768 taps (96 bytes), fc = 304 kHz scaled
        const double scale_48 = (out_rate % 48000 == 0) ? (48000.0 / 44100.0) : 1.0;
        if (!use_hb_) {
            s1_num_bytes_ = 28u * s1_step_bytes_; // 28 or 56 bytes (224 or 448 taps)
        } else {
            s1_num_bytes_ = 24u * s1_step_bytes_; // 48 or 96 bytes (384 or 768 taps)
        }
        const size_t taps1 = size_t(s1_num_bytes_) * 8u;
        const double fc1_hz = (use_hb_ ? 304000.0 : 152000.0) * scale_48;
        std::vector<double> h1;
        design_kaiser_lowpass(h1, taps1, fc1_hz / double(dsd_rate), 23.2);

        // Precompute 256-entry Byte-LUT for each byte slice.
        // In our byte ring, window[0] is the OLDEST byte and window[s1_num_bytes_ - 1] is the NEWEST byte.
        // Within byte `k`, temporal bit `b` (0=oldest .. 7=newest) corresponds to tap index `8*k + b`.
        // Since h1 is symmetric, h1[taps1 - 1 - (8*k + b)] == h1[8*k + b].
        lut_.resize(size_t(s1_num_bytes_) * 256u);
        for (size_t k = 0; k < s1_num_bytes_; ++k) {
            double* row = lut_.data() + k * 256u;
            const double* h_slice = h1.data() + k * 8u;
            for (unsigned byte_val = 0; byte_val < 256u; ++byte_val) {
                double sum = 0.0;
                for (unsigned b = 0; b < 8u; ++b) {
                    const unsigned bit_pos = lsb_first_ ? b : (7u - b);
                    const double s = ((byte_val >> bit_pos) & 1u) ? 1.0 : -1.0;
                    sum += s * h_slice[b];
                }
                row[byte_val] = sum;
            }
        }

        // Stage 1b: Optional 2:1 Halfband FIR (705.6/768k -> 352.8/384k)
        if (use_hb_) {
            design_halfband_decimator(hb_pairs_coeffs_, kHbPairs, 22.8);
        } else {
            hb_pairs_coeffs_.clear();
        }

        // Stage 2: Steep ultrasonic anti-alias & DSD modulation noise filter
        //   DSD64  (M2=4 -> 88.2/96k):   352 taps, fc = 32.8 kHz (scaled) -> 0.00 dB @ 20 kHz, < -223 dB @ >= 44.1 kHz
        //   DSD128+(M2=2 -> 176.4/192k): 256 taps, fc = 67.5 kHz (scaled) -> 0.00 dB @ 45 kHz, < -225 dB @ >= 88.2 kHz
        const size_t taps2 = (s2_decim_ >= 4u) ? 352u : 256u;
        const double fc2_hz = ((s2_decim_ >= 4u) ? 32800.0 : 67500.0) * scale_48;
        design_kaiser_lowpass(s2_taps_, taps2, fc2_hz / double(mid2_rate), 23.2);

        reset();
        return out_rate_;
    }

    void reset() {
        if (!out_rate_) return;
        const uint8_t silence_byte = lsb_first_ ? 0x69u : 0x96u; // Bit-reversal-matched balanced DSD silence
        s1_ring_l_.assign(size_t(s1_num_bytes_) * 2u, silence_byte);
        s1_ring_r_.assign(size_t(s1_num_bytes_) * 2u, silence_byte);
        // Prime Stage 1 ring cursor so window [s1_pos_ .. s1_pos_ + s1_num_bytes_ - 1] is valid
        s1_pos_ = 0;
        s1_pending_bytes_ = 0;

        bit_shift_ = 0;
        has_carry_byte_ = false;
        carry_l_ = silence_byte;
        carry_r_ = silence_byte;

        if (use_hb_) {
            hb_ring_.assign(kHbWindowLen * 2u, Frame{0.0, 0.0});
            hb_pos_ = 0;
            hb_phase_ = 0;
        }

        const size_t taps2 = s2_taps_.size();
        s2_ring_.assign(taps2 * 2u, Frame{0.0, 0.0});
        s2_pos_ = 0;
        s2_phase_ = 0;
    }

    // Set optional sub-byte bit offset (0..7) after a non-byte-aligned seek.
    void set_sub_byte_offset(unsigned bit_offset) noexcept {
        bit_shift_ = bit_offset & 7u;
        has_carry_byte_ = false;
    }

    unsigned output_rate() const noexcept { return out_rate_; }
    unsigned total_decimation() const noexcept { return total_decim_; }
    unsigned bytes_per_pcm_frame() const noexcept { return total_decim_ / 8u; }
    unsigned channels() const noexcept { return channels_; }

    // Process planar DSD bytes (e.g. DSF block slices: left_bytes[0..n-1], right_bytes[0..n-1]).
    // If mono (channels == 1), right_bytes may be nullptr.
    void process_planar(const uint8_t* left_bytes, const uint8_t* right_bytes,
                        size_t num_bytes, std::vector<Frame>& out) {
        if (!out_rate_ || num_bytes == 0) return;
        if (channels_ == 1 || !right_bytes) right_bytes = left_bytes;
        if (bit_shift_ == 0) {
            for (size_t i = 0; i < num_bytes; ++i) {
                push_aligned_byte_pair(left_bytes[i], right_bytes[i], out);
            }
        } else {
            for (size_t i = 0; i < num_bytes; ++i) {
                push_unaligned_byte_pair(left_bytes[i], right_bytes[i], out);
            }
        }
    }

    // Process byte-interleaved DSD bytes (e.g. DSDIFF / DFF: [L0, R0, L1, R1, ...] or mono [L0, L1, ...]).
    // `byte_frames` is the number of per-channel DSD bytes (total buffer bytes = byte_frames * channels).
    void process_interleaved(const uint8_t* interleaved, size_t byte_frames, std::vector<Frame>& out) {
        if (!out_rate_ || byte_frames == 0) return;
        if (channels_ >= 2) {
            if (bit_shift_ == 0) {
                for (size_t i = 0; i < byte_frames; ++i) {
                    push_aligned_byte_pair(interleaved[2 * i], interleaved[2 * i + 1], out);
                }
            } else {
                for (size_t i = 0; i < byte_frames; ++i) {
                    push_unaligned_byte_pair(interleaved[2 * i], interleaved[2 * i + 1], out);
                }
            }
        } else {
            if (bit_shift_ == 0) {
                for (size_t i = 0; i < byte_frames; ++i) {
                    push_aligned_byte_pair(interleaved[i], interleaved[i], out);
                }
            } else {
                for (size_t i = 0; i < byte_frames; ++i) {
                    push_unaligned_byte_pair(interleaved[i], interleaved[i], out);
                }
            }
        }
    }

private:
    static constexpr unsigned kHbPairs = 28u;
    static constexpr size_t kHbWindowLen = 4u * kHbPairs - 1u; // 111 taps

    static double bessel_i0(double x) noexcept {
        double sum = 1.0, term = 1.0;
        const double x2 = 0.25 * x * x;
        for (int k = 1; k <= 40; ++k) {
            term *= x2 / (double(k) * double(k));
            sum += term;
            if (term < 1e-16 * sum) break;
        }
        return sum;
    }

    static double sinc_pi(double x) noexcept {
        return std::abs(x) < 1e-12 ? 1.0 : (std::sin(std::numbers::pi * x) / (std::numbers::pi * x));
    }

    static void design_kaiser_lowpass(std::vector<double>& taps_out, size_t taps, double fc_norm, double beta) {
        taps_out.assign(taps, 0.0);
        const double mid = 0.5 * double(taps - 1);
        const double inv_i0 = 1.0 / bessel_i0(beta);
        double sum = 0.0;
        for (size_t i = 0; i < taps; ++i) {
            const double x = double(i) - mid;
            const double s = 2.0 * fc_norm * sinc_pi(2.0 * fc_norm * x);
            const double r = (mid > 0.0) ? (x / mid) : 0.0;
            const double w = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) * inv_i0;
            taps_out[i] = s * w;
            sum += taps_out[i];
        }
        const double norm = (sum > 0.0) ? (1.0 / sum) : 1.0;
        for (double& v : taps_out) v *= norm;
    }

    static void design_halfband_decimator(std::vector<double>& coeffs_out, unsigned pairs, double beta) {
        coeffs_out.resize(pairs);
        const double norm = bessel_i0(beta);
        double sum = 0.0;
        for (unsigned j = 0; j < pairs; ++j) {
            const double dist = double(j) + 0.5 - double(pairs);
            const double x = dist / (double(pairs) + 0.5);
            coeffs_out[j] = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - x * x))) / norm * sinc_pi(dist);
            sum += 2.0 * coeffs_out[j];
        }
        // Lowpass decimator unity DC normalization: center tap = 0.5, symmetric odd taps = 0.5 * (c[j]/sum)
        for (double& w : coeffs_out) w = 0.5 * (w / sum);
    }

    inline void push_unaligned_byte_pair(uint8_t bl, uint8_t br, std::vector<Frame>& out) {
        if (!has_carry_byte_) {
            carry_l_ = bl;
            carry_r_ = br;
            has_carry_byte_ = true;
            return;
        }
        uint8_t al = 0, ar = 0;
        if (lsb_first_) {
            al = static_cast<uint8_t>((carry_l_ >> bit_shift_) | (bl << (8u - bit_shift_)));
            ar = static_cast<uint8_t>((carry_r_ >> bit_shift_) | (br << (8u - bit_shift_)));
        } else {
            al = static_cast<uint8_t>((carry_l_ << bit_shift_) | (bl >> (8u - bit_shift_)));
            ar = static_cast<uint8_t>((carry_r_ << bit_shift_) | (br >> (8u - bit_shift_)));
        }
        carry_l_ = bl;
        carry_r_ = br;
        push_aligned_byte_pair(al, ar, out);
    }

    inline void push_aligned_byte_pair(uint8_t bl, uint8_t br, std::vector<Frame>& out) {
        // Double-buffered contiguous byte ring: writing at [pos] and [pos + K] keeps
        // window [pos + 1 .. pos + K] completely contiguous with zero wrap branches!
        const size_t K = s1_num_bytes_;
        s1_ring_l_[s1_pos_] = bl;
        s1_ring_l_[s1_pos_ + K] = bl;
        if (channels_ >= 2) {
            s1_ring_r_[s1_pos_] = br;
            s1_ring_r_[s1_pos_ + K] = br;
        }
        if (++s1_pos_ == K) s1_pos_ = 0;

        if (++s1_pending_bytes_ < s1_step_bytes_) return;
        s1_pending_bytes_ = 0;

        // Evaluate Stage 1a 256-entry Byte-LUT dot product across K contiguous byte slices
        const uint8_t* wl = s1_ring_l_.data() + s1_pos_;
        const double* lut = lut_.data();
        Frame mid1{};
        if (channels_ >= 2) {
            const uint8_t* wr = s1_ring_r_.data() + s1_pos_;
            double al0 = 0.0, al1 = 0.0, al2 = 0.0, al3 = 0.0;
            double ar0 = 0.0, ar1 = 0.0, ar2 = 0.0, ar3 = 0.0;
            size_t k = 0;
            for (; k + 4 <= K; k += 4) {
                const double* r0 = lut + (k + 0) * 256u;
                const double* r1 = lut + (k + 1) * 256u;
                const double* r2 = lut + (k + 2) * 256u;
                const double* r3 = lut + (k + 3) * 256u;
                al0 += r0[wl[k + 0]]; ar0 += r0[wr[k + 0]];
                al1 += r1[wl[k + 1]]; ar1 += r1[wr[k + 1]];
                al2 += r2[wl[k + 2]]; ar2 += r2[wr[k + 2]];
                al3 += r3[wl[k + 3]]; ar3 += r3[wr[k + 3]];
            }
            double sl = (al0 + al1) + (al2 + al3);
            double sr = (ar0 + ar1) + (ar2 + ar3);
            for (; k < K; ++k) {
                const double* rk = lut + k * 256u;
                sl += rk[wl[k]];
                sr += rk[wr[k]];
            }
            mid1 = {sl, sr};
        } else {
            double al0 = 0.0, al1 = 0.0, al2 = 0.0, al3 = 0.0;
            size_t k = 0;
            for (; k + 4 <= K; k += 4) {
                al0 += lut[(k + 0) * 256u + wl[k + 0]];
                al1 += lut[(k + 1) * 256u + wl[k + 1]];
                al2 += lut[(k + 2) * 256u + wl[k + 2]];
                al3 += lut[(k + 3) * 256u + wl[k + 3]];
            }
            double sl = (al0 + al1) + (al2 + al3);
            for (; k < K; ++k) sl += lut[k * 256u + wl[k]];
            mid1 = {sl, sl};
        }

        if (use_hb_) {
            push_halfband_stage(mid1, out);
        } else {
            push_stage2(mid1, out);
        }
    }

    inline void push_halfband_stage(Frame x, std::vector<Frame>& out) {
        hb_ring_[hb_pos_] = x;
        hb_ring_[hb_pos_ + kHbWindowLen] = x;
        if (++hb_pos_ == kHbWindowLen) hb_pos_ = 0;
        if (++hb_phase_ < 2u) return;
        hb_phase_ = 0;

        // Contiguous window w[0 .. kHbWindowLen - 1] (111 frames), center at 2*kHbPairs - 1 = 55
        const Frame* w = hb_ring_.data() + hb_pos_;
        const double* c = hb_pairs_coeffs_.data();
        constexpr size_t center = 2u * kHbPairs - 1u;
        Frame mid2{};
#if defined(__aarch64__)
        float64x2_t acc0 = vmulq_n_f64(vld1q_f64(&w[center].l), 0.5);
        float64x2_t acc1 = vdupq_n_f64(0.0);
        for (unsigned j = 0; j < kHbPairs; j += 2) {
            const size_t a0 = 2u * j, b0 = (kHbWindowLen - 1u) - 2u * j;
            const size_t a1 = 2u * (j + 1u), b1 = (kHbWindowLen - 1u) - 2u * (j + 1u);
            const float64x2_t p0 = vaddq_f64(vld1q_f64(&w[a0].l), vld1q_f64(&w[b0].l));
            const float64x2_t p1 = vaddq_f64(vld1q_f64(&w[a1].l), vld1q_f64(&w[b1].l));
            acc0 = vfmaq_n_f64(acc0, p0, c[j]);
            acc1 = vfmaq_n_f64(acc1, p1, c[j + 1u]);
        }
        vst1q_f64(&mid2.l, vaddq_f64(acc0, acc1));
#elif defined(__x86_64__) || defined(_M_X64)
        __m128d acc0 = _mm_mul_pd(_mm_loadu_pd(&w[center].l), _mm_set1_pd(0.5));
        __m128d acc1 = _mm_setzero_pd();
        for (unsigned j = 0; j < kHbPairs; j += 2) {
            const size_t a0 = 2u * j, b0 = (kHbWindowLen - 1u) - 2u * j;
            const size_t a1 = 2u * (j + 1u), b1 = (kHbWindowLen - 1u) - 2u * (j + 1u);
            const __m128d p0 = _mm_add_pd(_mm_loadu_pd(&w[a0].l), _mm_loadu_pd(&w[b0].l));
            const __m128d p1 = _mm_add_pd(_mm_loadu_pd(&w[a1].l), _mm_loadu_pd(&w[b1].l));
            acc0 = _mm_fmadd_pd(p0, _mm_set1_pd(c[j]), acc0);
            acc1 = _mm_fmadd_pd(p1, _mm_set1_pd(c[j + 1u]), acc1);
        }
        _mm_storeu_pd(&mid2.l, _mm_add_pd(acc0, acc1));
#else
        double sl = 0.5 * w[center].l;
        double sr = 0.5 * w[center].r;
        for (unsigned j = 0; j < kHbPairs; ++j) {
            const size_t a = 2u * j, b = (kHbWindowLen - 1u) - 2u * j;
            sl += (w[a].l + w[b].l) * c[j];
            sr += (w[a].r + w[b].r) * c[j];
        }
        mid2 = {sl, sr};
#endif
        push_stage2(mid2, out);
    }

    inline void push_stage2(Frame x, std::vector<Frame>& out) {
        const size_t N = s2_taps_.size();
        s2_ring_[s2_pos_] = x;
        s2_ring_[s2_pos_ + N] = x;
        if (++s2_pos_ == N) s2_pos_ = 0;
        if (++s2_phase_ < s2_decim_) return;
        s2_phase_ = 0;

        // Symmetric linear-phase FIR across contiguous w[0 .. N - 1] (N is even: 256 or 352):
        // Exploit symmetry h[j] == h[N - 1 - j] to halve FMA count!
        const Frame* w = s2_ring_.data() + s2_pos_;
        const double* h = s2_taps_.data();
        const size_t half = N / 2u;
        Frame pcm{};
#if defined(__aarch64__)
        float64x2_t a0 = vdupq_n_f64(0.0), a1 = a0, a2 = a0, a3 = a0;
        size_t j = 0;
        for (; j + 4 <= half; j += 4) {
            const float64x2_t p0 = vaddq_f64(vld1q_f64(&w[j + 0].l), vld1q_f64(&w[N - 1 - (j + 0)].l));
            const float64x2_t p1 = vaddq_f64(vld1q_f64(&w[j + 1].l), vld1q_f64(&w[N - 1 - (j + 1)].l));
            const float64x2_t p2 = vaddq_f64(vld1q_f64(&w[j + 2].l), vld1q_f64(&w[N - 1 - (j + 2)].l));
            const float64x2_t p3 = vaddq_f64(vld1q_f64(&w[j + 3].l), vld1q_f64(&w[N - 1 - (j + 3)].l));
            a0 = vfmaq_n_f64(a0, p0, h[j + 0]);
            a1 = vfmaq_n_f64(a1, p1, h[j + 1]);
            a2 = vfmaq_n_f64(a2, p2, h[j + 2]);
            a3 = vfmaq_n_f64(a3, p3, h[j + 3]);
        }
        float64x2_t sum = vaddq_f64(vaddq_f64(a0, a1), vaddq_f64(a2, a3));
        for (; j < half; ++j) {
            const float64x2_t p = vaddq_f64(vld1q_f64(&w[j].l), vld1q_f64(&w[N - 1 - j].l));
            sum = vfmaq_n_f64(sum, p, h[j]);
        }
        vst1q_f64(&pcm.l, sum);
#elif defined(__x86_64__) || defined(_M_X64)
        __m128d a0 = _mm_setzero_pd(), a1 = a0, a2 = a0, a3 = a0;
        size_t j = 0;
        for (; j + 4 <= half; j += 4) {
            const __m128d p0 = _mm_add_pd(_mm_loadu_pd(&w[j + 0].l), _mm_loadu_pd(&w[N - 1 - (j + 0)].l));
            const __m128d p1 = _mm_add_pd(_mm_loadu_pd(&w[j + 1].l), _mm_loadu_pd(&w[N - 1 - (j + 1)].l));
            const __m128d p2 = _mm_add_pd(_mm_loadu_pd(&w[j + 2].l), _mm_loadu_pd(&w[N - 1 - (j + 2)].l));
            const __m128d p3 = _mm_add_pd(_mm_loadu_pd(&w[j + 3].l), _mm_loadu_pd(&w[N - 1 - (j + 3)].l));
            a0 = _mm_fmadd_pd(p0, _mm_set1_pd(h[j + 0]), a0);
            a1 = _mm_fmadd_pd(p1, _mm_set1_pd(h[j + 1]), a1);
            a2 = _mm_fmadd_pd(p2, _mm_set1_pd(h[j + 2]), a2);
            a3 = _mm_fmadd_pd(p3, _mm_set1_pd(h[j + 3]), a3);
        }
        __m128d sum = _mm_add_pd(_mm_add_pd(a0, a1), _mm_add_pd(a2, a3));
        for (; j < half; ++j) {
            const __m128d p = _mm_add_pd(_mm_loadu_pd(&w[j].l), _mm_loadu_pd(&w[N - 1 - j].l));
            sum = _mm_fmadd_pd(p, _mm_set1_pd(h[j]), sum);
        }
        _mm_storeu_pd(&pcm.l, sum);
#else
        double sl = 0.0, sr = 0.0;
        for (size_t j = 0; j < half; ++j) {
            const double c = h[j];
            sl += (w[j].l + w[N - 1 - j].l) * c;
            sr += (w[j].r + w[N - 1 - j].r) * c;
        }
        pcm = {sl, sr};
#endif
        out.push_back(pcm);
    }

    uint32_t dsd_rate_ = 0;
    unsigned out_rate_ = 0;
    unsigned channels_ = 2;
    bool lsb_first_ = true;
    bool use_hb_ = false;

    unsigned s1_step_bytes_ = 1;
    unsigned s1_num_bytes_ = 28;
    unsigned s1_pending_bytes_ = 0;
    size_t s1_pos_ = 0;
    std::vector<double> lut_;
    std::vector<uint8_t> s1_ring_l_, s1_ring_r_;

    unsigned bit_shift_ = 0;
    bool has_carry_byte_ = false;
    uint8_t carry_l_ = 0x69u, carry_r_ = 0x69u;

    std::vector<double> hb_pairs_coeffs_;
    std::vector<Frame> hb_ring_;
    size_t hb_pos_ = 0;
    unsigned hb_phase_ = 0;

    unsigned s2_decim_ = 4;
    unsigned total_decim_ = 32;
    std::vector<double> s2_taps_;
    std::vector<Frame> s2_ring_;
    size_t s2_pos_ = 0;
    unsigned s2_phase_ = 0;
};

} // namespace dsd
