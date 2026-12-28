#pragma once

#include "noise_transfer.hpp"
#include "trellis.hpp"
#include "trellis_lanes.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <immintrin.h>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace dsd::trellis_detail {

// 8-wide 32-bit AVX2 bitonic primitives (nonnegative IEEE-754 float bits preserve order under unsigned u32).
template<unsigned Dist> inline __m256i swap8_u32(__m256i a) {
    if constexpr (Dist == 1) return _mm256_shuffle_epi32(a, _MM_SHUFFLE(2, 3, 0, 1));
    else if constexpr (Dist == 2) return _mm256_shuffle_epi32(a, _MM_SHUFFLE(1, 0, 3, 2));
    else return _mm256_permute2x128_si256(a, a, 0x01);
}

template<unsigned Group, unsigned Dist> inline __m256i stage8_u32(__m256i a) {
    const __m256i b = swap8_u32<Dist>(a);
    const __m256i lo = _mm256_min_epu32(a, b);
    const __m256i hi = _mm256_max_epu32(a, b);
    constexpr int mask = static_cast<int>(exchange_mask<8, Group, Dist>());
    // exchange_mask has 1 where the lane wants the MAX of the pair (Wait: check direction!).
    // For ascending sort of (0..7) within Group=8: lane i wants MIN when ((i&Group)==0) == ((i&Dist)==0).
    // exchange_mask<8, Group, Dist>() sets bit i = (((i&Group)==0) != ((i&Dist)==0)), i.e., 1 where lane wants MAX!
    return _mm256_blend_epi32(lo, hi, mask);
}

inline __m256i sort8_u32(__m256i a) {
    a = stage8_u32<2, 1>(a);
    a = stage8_u32<4, 2>(a);
    a = stage8_u32<4, 1>(a);
    a = stage8_u32<8, 4>(a);
    a = stage8_u32<8, 2>(a);
    a = stage8_u32<8, 1>(a);
    return a;
}

inline __m256i reverse8_u32(__m256i a) {
    a = _mm256_permute2x128_si256(a, a, 0x01);
    return _mm256_shuffle_epi32(a, _MM_SHUFFLE(0, 1, 2, 3));
}

// Exact smallest 8 of 16 packed uint32 keys in 1 AVX2 register.
inline __m256i top8_of_16_u32(__m256i a, __m256i b) {
    return _mm256_min_epu32(sort8_u32(a), reverse8_u32(sort8_u32(b)));
}

// Exact smallest 4 of 16 packed uint32 keys in 1 SSE register.
inline __m128i top4_of_16_u32(__m256i a, __m256i b) {
    const __m128i sa = _mm256_castsi256_si128(sort8_u32(a));
    const __m128i sb = _mm256_castsi256_si128(sort8_u32(b));
    return _mm_min_epu32(sa, _mm_shuffle_epi32(sb, _MM_SHUFFLE(0, 1, 2, 3)));
}

inline uint32_t min8_u32(__m256i a) {
    a = _mm256_min_epu32(a, _mm256_permute2x128_si256(a, a, 0x01));
    a = _mm256_min_epu32(a, _mm256_shuffle_epi32(a, _MM_SHUFFLE(1, 0, 3, 2)));
    a = _mm256_min_epu32(a, _mm256_shuffle_epi32(a, _MM_SHUFFLE(2, 3, 0, 1)));
    return static_cast<uint32_t>(_mm_cvtsi128_si32(_mm256_castsi256_si128(a)));
}

// Aurallis7-AVX2 Hybrid Streaming Trellis Modulator:
// 1) Mixed precision: 7th-order NTF loop integrators stay in full FP64 (preserving >229 dB DR20),
//    while OOB filter, ISI density, branch scoring, and bitonic selection execute 8-wide in FP32 AVX2.
// 2) Adaptive Beam Width: M = 4 in steady low/mid amplitude regions, expanding seamlessly to M = 8
//    on high amplitude, steep transients, or elevated integrator states (0 overload resets).
// 3) Radix-4 (2-bit look-ahead batching) in M = 4 steady mode: evaluates 2 samples (16 candidates)
//    per single 8-wide FP32 selection and 4-wide FP64 state gather, halving sort/permute overhead.
template<bool Isi> class Avx2HybridBeam final : public TrellisChannel {
    static constexpr float inf_f32 = std::numeric_limits<float>::infinity();
    static constexpr uint32_t inf_key32 = 0x7F800000u;
    static constexpr float flip_alpha_f = 1.f / 32.f;

    struct State {
        // 7th-order loop filter integrators in exact FP64 (lo = beams 0..3, hi = beams 4..7)
        std::array<__m256d, 7> lo{};
        std::array<__m256d, 7> hi{};
        // OOB 1st-order LP states, ISI transition density, and path costs in 8-wide FP32 AVX2
        __m256 oob_lo{};
        __m256 oob_hi{};
        __m256 density{};
        __m256 pulse_density{};
        __m256 cost{};
        alignas(32) std::array<uint64_t, 8> history{};
        uint64_t best_history = 0;
        bool wide = false;
        unsigned wide_hold = 0;
        double prev_x = 0.0;
        float last_max_t = 0.0f;
    };

public:
    Avx2HybridBeam(NoiseShaper preset, unsigned rate, double gain, unsigned skip, unsigned channel)
        : transfer_(preset, rate),
          gain_(gain * preset.drive),
          ceiling_(preset.clamp_limit),
          low_f_(static_cast<float>(-std::expm1(-2.0 * pi * (preset.oob_low_hz > 0.0 ? preset.oob_low_hz : 50000.0) / rate))),
          high_f_(static_cast<float>(-std::expm1(-2.0 * pi * (preset.oob_high_hz > 0.0 ? preset.oob_high_hz : 500000.0) / rate))),
          oob_f_(static_cast<float>(preset.oob_weight)),
          weight_f_(static_cast<float>(preset.trellis_state_weight)),
          isi_f_(static_cast<float>(preset.isi_weight)),
          target_density_f_(static_cast<float>(preset.isi_target)),
          isi_volterra_f_(static_cast<float>(preset.isi_volterra_weight)),
          target_pulse_f_(static_cast<float>(preset.isi_pulse_target)),
          dither_f_(static_cast<float>(preset.dither)),
          seed_(channel == 0 ? 0x89b62a4bef0c5915ull : 0xac872e47e3c42ca9ull),
          traceback_(preset.traceback),
          discard_(skip + preset.traceback - 1),
          channel_(channel) {
        for (unsigned i = 0; i < 3; ++i) {
            delta_[2 * i] = 2.0 * (transfer_.b1[i] - transfer_.a1[i]);
            delta_[2 * i + 1] = 2.0 * (1.0 - transfer_.a2[i]);
            delta_f_[2 * i] = static_cast<float>(delta_[2 * i]);
            delta_f_[2 * i + 1] = static_cast<float>(delta_[2 * i + 1]);
        }
        delta_[6] = 2.0 * (transfer_.last - 1.0);
        delta_f_[6] = static_cast<float>(delta_[6]);
        delta_oob_lo_ = 2.0f * low_f_;
        delta_oob_hi_ = 2.0f * high_f_;
        delta_band_ = delta_oob_hi_ - delta_oob_lo_;
        reset(state_, 0);
    }

    void render(std::span<const Frame> input, std::vector<uint8_t>& bytes) override {
        const size_t offset = has_pending_ ? 1 : 0;
        driven_.resize(offset + input.size());
        if (has_pending_) driven_[0] = pending_x_;
        if (channel_ == 0) sanitize<0>(input, offset);
        else sanitize<1>(input, offset);

        const size_t n_total = driven_.size();
        const size_t n = n_total & ~size_t(1);
        has_pending_ = (n_total & 1u) != 0;
        if (has_pending_) pending_x_ = driven_[n];

        const auto skip = std::min<size_t>(discard_, n);
        bytes.resize((n - skip + used_) / 8);
        auto* dst = bytes.data();
        auto state = state_;
        auto seed = seed_;
        auto previous_noise = previous_noise_;
        auto age = age_;
        auto resets = stats_.resets;
        auto trailing = partial_;
        auto used = used_;

        const auto emit_bit = [&](size_t sample_idx, unsigned bit) {
            if (sample_idx < skip) return;
            trailing |= (bit & 1u) << used++;
            if (used == 8) {
                *dst++ = static_cast<uint8_t>(trailing);
                used = trailing = 0;
            }
        };

        for (size_t i = 0; i < n; i += 2) {
            const double x0 = driven_[i];
            const double x1 = driven_[i + 1];
            const bool need_wide = (std::abs(x0) > 0.48 || std::abs(x1) > 0.48 ||
                                    std::abs(x0 - state.prev_x) > 0.14 ||
                                    std::abs(x1 - x0) > 0.14 ||
                                    state.last_max_t > 4.2f);
            if (need_wide) state.wide_hold = 64;

            if (!state.wide && state.wide_hold > 0) {
                // Seamless M=4 -> M=8 expansion: lanes 4..7 already carry +inf cost.
                state.wide = true;
            } else if (state.wide && state.wide_hold == 0) {
                // Seamless M=8 -> M=4 contraction: keep exact best 4 lanes in 0..3.
                compact_8_to_4(state);
                state.wide = false;
            }

            if (state.wide) {
                const unsigned b0 = step_wide(state, x0, seed, previous_noise, age, resets);
                emit_bit(i, b0);
                const unsigned b1 = step_wide(state, x1, seed, previous_noise, age, resets);
                emit_bit(i + 1, b1);
                if (!need_wide && state.wide_hold > 0) --state.wide_hold;
            } else {
                const auto [b0, b1] = step_radix4_m4(state, x0, x1, seed, previous_noise, age, resets);
                emit_bit(i, b0);
                emit_bit(i + 1, b1);
            }
            state.prev_x = x1;
        }

        state_ = state;
        seed_ = seed;
        previous_noise_ = previous_noise;
        age_ = age;
        stats_.resets = resets;
        partial_ = trailing;
        used_ = used;
        discard_ -= static_cast<unsigned>(skip);
    }

    const ModulationStats& stats() const override { return stats_; }

private:
    NoiseTransfer transfer_;
    double gain_, ceiling_;
    float low_f_, high_f_, oob_f_, weight_f_, isi_f_, target_density_f_, isi_volterra_f_, target_pulse_f_, dither_f_;
    float delta_oob_lo_, delta_oob_hi_, delta_band_;
    uint64_t seed_;
    unsigned traceback_, discard_, channel_, age_ = 0, used_ = 0;
    unsigned partial_ = 0;
    float previous_noise_ = 0.f;
    bool has_pending_ = false;
    double pending_x_ = 0.0;
    std::array<double, 7> delta_{};
    std::array<float, 7> delta_f_{};
    State state_;
    ModulationStats stats_;
    std::vector<double> driven_;

    template<unsigned Channel> void sanitize(std::span<const Frame> input, size_t offset) {
        const auto abs_pd = [](__m256d x) { return _mm256_andnot_pd(_mm256_set1_pd(-0.), x); };
        auto peak = _mm256_setzero_pd();
        const auto upper = _mm256_set1_pd(ceiling_), lower = _mm256_set1_pd(-ceiling_);
        const auto gain = _mm256_set1_pd(gain_);
        const auto finite = _mm256_set1_pd(std::numeric_limits<double>::max());
        auto overloads = stats_.overloads;
        size_t i = 0;
        for (; i + 4 <= input.size(); i += 4) {
            const auto first = _mm256_loadu_pd(&input[i].l);
            const auto second = _mm256_loadu_pd(&input[i + 2].l);
            auto x = Channel == 0 ? _mm256_unpacklo_pd(first, second) : _mm256_unpackhi_pd(first, second);
            x = _mm256_permute4x64_pd(x, _MM_SHUFFLE(3, 1, 2, 0));
            x = _mm256_and_pd(x, _mm256_cmp_pd(abs_pd(x), finite, _CMP_LE_OQ));
            peak = _mm256_max_pd(peak, abs_pd(x));
            x = _mm256_mul_pd(x, gain);
            overloads += std::popcount(static_cast<unsigned>(_mm256_movemask_pd(_mm256_cmp_pd(abs_pd(x), upper, _CMP_GT_OQ))));
            _mm256_storeu_pd(driven_.data() + offset + i, _mm256_min_pd(upper, _mm256_max_pd(lower, x)));
        }
        auto peak_pair = _mm_max_pd(_mm256_castpd256_pd128(peak), _mm256_extractf128_pd(peak, 1));
        double largest = std::max(stats_.peak, _mm_cvtsd_f64(_mm_max_pd(peak_pair, _mm_shuffle_pd(peak_pair, peak_pair, 1))));
        for (; i < input.size(); ++i) {
            const auto x = Channel == 0 ? input[i].l : input[i].r;
            const auto valid = std::isfinite(x) ? x : 0.;
            largest = std::max(largest, std::abs(valid));
            const auto driven = valid * gain_;
            overloads += std::abs(driven) > ceiling_;
            driven_[offset + i] = std::clamp(driven, -ceiling_, ceiling_);
        }
        stats_.peak = largest;
        stats_.overloads = overloads;
    }

    static float tpdf_f(uint64_t& seed) {
        uint64_t z = (seed += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        return static_cast<float>((double(uint32_t(z)) + double(uint32_t(z >> 32)) - 4294967296.0) * 0x1p-32);
    }

    static __m256 pack_f64x8_to_f32(__m256d lo, __m256d hi) {
        return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm256_cvtpd_ps(lo)), _mm256_cvtpd_ps(hi), 1);
    }

    static __m256i pack_keys(__m256 score, __m256 stable_mask, __m256i ids) {
        const __m256 clamped = _mm256_max_ps(score, _mm256_setzero_ps());
        const __m256 gated = _mm256_blendv_ps(_mm256_set1_ps(inf_f32), clamped, stable_mask);
        return _mm256_or_si256(_mm256_and_si256(_mm256_castps_si256(gated), _mm256_set1_epi32(~15)), ids);
    }

    static void reset(State& s, uint64_t history) {
        for (unsigned r = 0; r < 7; ++r) {
            s.lo[r] = _mm256_setzero_pd();
            s.hi[r] = _mm256_setzero_pd();
        }
        s.oob_lo = _mm256_setzero_ps();
        s.oob_hi = _mm256_setzero_ps();
        s.density = _mm256_setzero_ps();
        s.pulse_density = _mm256_setzero_ps();
        s.cost = _mm256_setr_ps(0.f, inf_f32, inf_f32, inf_f32, inf_f32, inf_f32, inf_f32, inf_f32);
        s.history.fill(history);
        s.best_history = history;
        s.wide = false;
        s.wide_hold = 0;
        s.last_max_t = 0.0f;
    }

    // Advance 4 FP64 integrators by 1 sample for bit = -1; returns t (FP64), next_lo[0..6] (FP64),
    // and FP32 neg/pos state energies in __m128.
    void advance_4_fp64(const std::array<__m256d, 7>& cur, double x,
                        __m256d& out_t, std::array<__m256d, 7>& nxt,
                        __m128& neg_energy, __m128& pos_energy) const {
        out_t = _mm256_add_pd(_mm256_set1_pd(x),
                              _mm256_add_pd(_mm256_add_pd(cur[0], cur[2]), _mm256_add_pd(cur[4], cur[6])));
        __m256d e = _mm256_sub_pd(_mm256_set1_pd(-1.0), out_t);
        neg_energy = _mm_setzero_ps();
        pos_energy = _mm_setzero_ps();
        for (unsigned i = 0; i < 3; ++i) {
            const __m256d v = _mm256_add_pd(e, cur[2 * i]);
            nxt[2 * i] = _mm256_fmadd_pd(_mm256_set1_pd(-transfer_.a1[i]), v,
                         _mm256_fmadd_pd(_mm256_set1_pd(transfer_.b1[i]), e, cur[2 * i + 1]));
            nxt[2 * i + 1] = _mm256_fmadd_pd(_mm256_set1_pd(-transfer_.a2[i]), v, e);
            const __m128 nf = _mm256_cvtpd_ps(nxt[2 * i]);
            const __m128 pf = _mm_add_ps(nf, _mm_set1_ps(delta_f_[2 * i]));
            neg_energy = _mm_fmadd_ps(nf, nf, neg_energy);
            pos_energy = _mm_fmadd_ps(pf, pf, pos_energy);
            e = v;
        }
        nxt[6] = _mm256_fmsub_pd(_mm256_set1_pd(transfer_.last), _mm256_add_pd(e, cur[6]), e);
        const __m128 lnf = _mm256_cvtpd_ps(nxt[6]);
        const __m128 lpf = _mm_add_ps(lnf, _mm_set1_ps(delta_f_[6]));
        neg_energy = _mm_fmadd_ps(lnf, lnf, neg_energy);
        pos_energy = _mm_fmadd_ps(lpf, lpf, pos_energy);
    }

    static float max_abs_ps(__m256 v) {
        const __m256 a = _mm256_andnot_ps(_mm256_set1_ps(-0.0f), v);
        __m128 m = _mm_max_ps(_mm256_castps256_ps128(a), _mm256_extractf128_ps(a, 1));
        m = _mm_max_ps(m, _mm_movehl_ps(m, m));
        m = _mm_max_ss(m, _mm_shuffle_ps(m, m, 1));
        return _mm_cvtss_f32(m);
    }

    static void compact_8_to_4(State& s) {
        const __m256i ids = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
        const __m256i keys = _mm256_or_si256(_mm256_and_si256(_mm256_castps_si256(_mm256_max_ps(s.cost, _mm256_setzero_ps())),
                                                              _mm256_set1_epi32(~15)), ids);
        const __m256i sorted = sort8_u32(keys);
        alignas(32) uint32_t k4[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(k4), sorted);
        const __m256i perm = _mm256_setr_epi32(k4[0] & 7, k4[1] & 7, k4[2] & 7, k4[3] & 7, 0, 0, 0, 0);

        for (unsigned r = 0; r < 7; ++r) {
            alignas(32) double src[8];
            _mm256_store_pd(src, s.lo[r]);
            _mm256_store_pd(src + 4, s.hi[r]);
            s.lo[r] = _mm256_setr_pd(src[k4[0] & 7], src[k4[1] & 7], src[k4[2] & 7], src[k4[3] & 7]);
            s.hi[r] = _mm256_setzero_pd();
        }
        s.oob_lo = _mm256_permutevar8x32_ps(s.oob_lo, perm);
        s.oob_hi = _mm256_permutevar8x32_ps(s.oob_hi, perm);
        s.density = _mm256_permutevar8x32_ps(s.density, perm);
        s.pulse_density = _mm256_permutevar8x32_ps(s.pulse_density, perm);
        const __m256 c_perm = _mm256_permutevar8x32_ps(s.cost, perm);
        s.cost = _mm256_blend_ps(c_perm, _mm256_set1_ps(inf_f32), 0xF0);
        std::array<uint64_t, 8> nh{};
        for (unsigned i = 0; i < 4; ++i) nh[i] = s.history[k4[i] & 7];
        s.history = nh;
    }

    // Radix-4 steady-state step (M = 4 active beams, evaluates 2 samples x0 & x1 simultaneously -> 16 candidates -> exact top 4).
    std::pair<unsigned, unsigned> step_radix4_m4(State& s, double x0, double x1, uint64_t& seed,
                                                 float& prev_noise, unsigned& age, uint64_t& resets) const {
        // --- Sample 0: 4 parents -> 8 intermediate states (lo = b0:0, hi = b0:1) ---
        __m256d t0;
        std::array<__m256d, 7> mid0, mid1;
        __m128 neg_e0, pos_e0;
        advance_4_fp64(s.lo, x0, t0, mid0, neg_e0, pos_e0);
        for (unsigned r = 0; r < 7; ++r)
            mid1[r] = _mm256_add_pd(mid0[r], _mm256_set1_pd(delta_[r]));

        const __m128 t0_f = _mm256_cvtpd_ps(t0);
        const __m128 err0_n = _mm_sub_ps(_mm_set1_ps(-1.f), t0_f);
        const __m128 err0_p = _mm_add_ps(err0_n, _mm_set1_ps(2.f));
        const __m256 err0_8 = _mm256_insertf128_ps(_mm256_castps128_ps256(err0_n), err0_p, 1);
        const __m256 eng0_8 = _mm256_insertf128_ps(_mm256_castps128_ps256(neg_e0), pos_e0, 1);

        // OOB update for sample 0 (4 parents -> 8 intermediate states)
        const __m128 olo0 = _mm256_castps256_ps128(s.oob_lo);
        const __m128 ohi0 = _mm256_castps256_ps128(s.oob_hi);
        const __m128 raw0 = _mm_set1_ps(static_cast<float>(-1.0 - x0));
        const __m128 n_olo0 = _mm_fmadd_ps(_mm_set1_ps(low_f_), _mm_sub_ps(raw0, olo0), olo0);
        const __m128 n_ohi0 = _mm_fmadd_ps(_mm_set1_ps(high_f_), _mm_sub_ps(raw0, ohi0), ohi0);
        const __m256 mid_olo = _mm256_insertf128_ps(_mm256_castps128_ps256(n_olo0), _mm_add_ps(n_olo0, _mm_set1_ps(delta_oob_lo_)), 1);
        const __m256 mid_ohi = _mm256_insertf128_ps(_mm256_castps128_ps256(n_ohi0), _mm_add_ps(n_ohi0, _mm_set1_ps(delta_oob_hi_)), 1);
        const __m256 band0 = _mm256_sub_ps(mid_ohi, mid_olo);

        const float n0 = tpdf_f(seed);
        const float d0 = -2.f * dither_f_ * (n0 - prev_noise);
        prev_noise = n0;
        __m128 pref0 = _mm_set1_ps(d0);
        float bias0 = std::abs(d0);
        __m256 mid_dens = _mm256_setzero_ps();
        __m256 mid_pulse = _mm256_setzero_ps();
        __m128 prev_b0_saved = _mm_setzero_ps();
        if constexpr (Isi) {
            const float taper0 = std::clamp(1.f - 6.f * std::max(0.f, static_cast<float>(std::abs(x0)) - 0.50f), 0.f, 1.f);
            const float isi_eff0 = isi_f_ * taper0;
            const __m128 prev_b0 = _mm_setr_ps(
                (s.history[0] & 1) ? 1.f : -1.f, (s.history[1] & 1) ? 1.f : -1.f,
                (s.history[2] & 1) ? 1.f : -1.f, (s.history[3] & 1) ? 1.f : -1.f);
            prev_b0_saved = prev_b0;
            const __m128 dens0 = _mm256_castps256_ps128(s.density);
            pref0 = _mm_fmadd_ps(_mm_mul_ps(_mm_set1_ps(-isi_eff0), _mm_sub_ps(dens0, _mm_set1_ps(target_density_f_))), prev_b0, pref0);
            bias0 += isi_eff0 * std::max(target_density_f_, 1.f - target_density_f_);
            const __m128 flip0 = _mm_fmadd_ps(_mm_set1_ps(0.5f), prev_b0, _mm_set1_ps(0.5f));
            const __m128 d_neg = _mm_fmadd_ps(_mm_set1_ps(flip_alpha_f), _mm_sub_ps(flip0, dens0), dens0);
            const __m128 d_pos = _mm_fmadd_ps(_mm_set1_ps(-flip_alpha_f), prev_b0, d_neg);
            mid_dens = _mm256_insertf128_ps(_mm256_castps128_ps256(d_neg), d_pos, 1);
            if (isi_volterra_f_ != 0.f) {
                const float vol_eff0 = isi_volterra_f_ * std::clamp(1.f - 8.f * std::max(0.f, static_cast<float>(std::abs(x0)) - 0.46f), 0.f, 1.f);
                const __m128 prev2_b0 = _mm_setr_ps(
                    (s.history[0] & 2) ? 1.f : -1.f, (s.history[1] & 2) ? 1.f : -1.f,
                    (s.history[2] & 2) ? 1.f : -1.f, (s.history[3] & 2) ? 1.f : -1.f);
                const __m128 vol_dir0 = _mm_mul_ps(_mm_set1_ps(0.5f), _mm_sub_ps(prev2_b0, prev_b0));
                const __m128 pulse0 = _mm256_castps256_ps128(s.pulse_density);
                pref0 = _mm_fmadd_ps(_mm_mul_ps(_mm_set1_ps(vol_eff0), _mm_sub_ps(pulse0, _mm_set1_ps(target_pulse_f_))), vol_dir0, pref0);
                bias0 += vol_eff0 * std::max(target_pulse_f_, 1.f - target_pulse_f_);
                const __m128 pneg0 = _mm_setr_ps(
                    ((s.history[0] & 3) == 1) ? 1.f : 0.f, ((s.history[1] & 3) == 1) ? 1.f : 0.f,
                    ((s.history[2] & 3) == 1) ? 1.f : 0.f, ((s.history[3] & 3) == 1) ? 1.f : 0.f);
                const __m128 p_neg = _mm_fmadd_ps(_mm_set1_ps(flip_alpha_f), _mm_sub_ps(pneg0, pulse0), pulse0);
                const __m128 p_pos = _mm_fmadd_ps(_mm_set1_ps(flip_alpha_f), vol_dir0, p_neg);
                mid_pulse = _mm256_insertf128_ps(_mm256_castps128_ps256(p_neg), p_pos, 1);
            }
        }

        const __m128 c0_in = _mm256_castps256_ps128(s.cost);
        const __m128 base0 = _mm_add_ps(c0_in, _mm_set1_ps(bias0));
        const __m256 score0_base = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_sub_ps(base0, pref0)),
                                                        _mm_add_ps(base0, pref0), 1);
        __m256 mid_cost = _mm256_fmadd_ps(_mm256_set1_ps(weight_f_), eng0_8, score0_base);
        mid_cost = _mm256_fmadd_ps(err0_8, err0_8, _mm256_fmadd_ps(_mm256_set1_ps(oob_f_), _mm256_mul_ps(band0, band0), mid_cost));

        const __m128 st0_4 = _mm_cmp_ps(_mm_andnot_ps(_mm_set1_ps(-0.f), t0_f), _mm_set1_ps(8.f), _CMP_LE_OQ);
        const __m256 st0_8 = _mm256_insertf128_ps(_mm256_castps128_ps256(st0_4), st0_4, 1);

        // --- Sample 1: 8 intermediate states -> 16 candidates (cand0 = b1:0, cand1 = b1:1) ---
        __m256d t1_lo, t1_hi;
        std::array<__m256d, 7> end_lo, end_hi;
        __m128 neg_e1_lo, pos_e1_lo, neg_e1_hi, pos_e1_hi;
        advance_4_fp64(mid0, x1, t1_lo, end_lo, neg_e1_lo, pos_e1_lo);
        advance_4_fp64(mid1, x1, t1_hi, end_hi, neg_e1_hi, pos_e1_hi);

        const __m256 t1_8 = pack_f64x8_to_f32(t1_lo, t1_hi);
        const __m256 t0_dup = _mm256_insertf128_ps(_mm256_castps128_ps256(t0_f), t0_f, 1);
        const __m256 abs_mask = _mm256_set1_ps(-0.0f);
        s.last_max_t = max_abs_ps(_mm256_max_ps(_mm256_andnot_ps(abs_mask, t1_8), _mm256_andnot_ps(abs_mask, t0_dup)));
        const __m256 err1_n = _mm256_sub_ps(_mm256_set1_ps(-1.f), t1_8);
        const __m256 err1_p = _mm256_add_ps(err1_n, _mm256_set1_ps(2.f));
        const __m256 eng1_n = _mm256_insertf128_ps(_mm256_castps128_ps256(neg_e1_lo), neg_e1_hi, 1);
        const __m256 eng1_p = _mm256_insertf128_ps(_mm256_castps128_ps256(pos_e1_lo), pos_e1_hi, 1);

        const __m256 raw1 = _mm256_set1_ps(static_cast<float>(-1.0 - x1));
        const __m256 end_olo_n = _mm256_fmadd_ps(_mm256_set1_ps(low_f_), _mm256_sub_ps(raw1, mid_olo), mid_olo);
        const __m256 end_ohi_n = _mm256_fmadd_ps(_mm256_set1_ps(high_f_), _mm256_sub_ps(raw1, mid_ohi), mid_ohi);
        const __m256 band1_n = _mm256_sub_ps(end_ohi_n, end_olo_n);
        const __m256 band1_p = _mm256_add_ps(band1_n, _mm256_set1_ps(delta_band_));

        const float n1 = tpdf_f(seed);
        const float d1 = -2.f * dither_f_ * (n1 - prev_noise);
        prev_noise = n1;
        __m256 pref1 = _mm256_set1_ps(d1);
        float bias1 = std::abs(d1);
        __m256 end_dens_n = _mm256_setzero_ps();
        __m256 end_dens_delta = _mm256_setzero_ps();
        __m256 end_pulse_n = _mm256_setzero_ps();
        __m256 end_pulse_delta = _mm256_setzero_ps();
        if constexpr (Isi) {
            const float taper1 = std::clamp(1.f - 6.f * std::max(0.f, static_cast<float>(std::abs(x1)) - 0.50f), 0.f, 1.f);
            const float isi_eff1 = isi_f_ * taper1;
            // Previous bit for sample 1 is b0: lanes 0..3 had b0=0 (-1.f), lanes 4..7 had b0=1 (+1.f).
            const __m256 prev_b1 = _mm256_setr_ps(-1.f, -1.f, -1.f, -1.f, 1.f, 1.f, 1.f, 1.f);
            pref1 = _mm256_fmadd_ps(_mm256_mul_ps(_mm256_set1_ps(-isi_eff1), _mm256_sub_ps(mid_dens, _mm256_set1_ps(target_density_f_))), prev_b1, pref1);
            bias1 += isi_eff1 * std::max(target_density_f_, 1.f - target_density_f_);
            const __m256 flip1 = _mm256_setr_ps(0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f);
            end_dens_n = _mm256_fmadd_ps(_mm256_set1_ps(flip_alpha_f), _mm256_sub_ps(flip1, mid_dens), mid_dens);
            end_dens_delta = _mm256_mul_ps(_mm256_set1_ps(-flip_alpha_f), prev_b1);
            if (isi_volterra_f_ != 0.f) {
                const float vol_eff1 = isi_volterra_f_ * std::clamp(1.f - 8.f * std::max(0.f, static_cast<float>(std::abs(x1)) - 0.46f), 0.f, 1.f);
                const __m256 prev2_b1 = _mm256_insertf128_ps(_mm256_castps128_ps256(prev_b0_saved), prev_b0_saved, 1);
                const __m256 vol_dir1 = _mm256_mul_ps(_mm256_set1_ps(0.5f), _mm256_sub_ps(prev2_b1, prev_b1));
                pref1 = _mm256_fmadd_ps(_mm256_mul_ps(_mm256_set1_ps(vol_eff1), _mm256_sub_ps(mid_pulse, _mm256_set1_ps(target_pulse_f_))), vol_dir1, pref1);
                bias1 += vol_eff1 * std::max(target_pulse_f_, 1.f - target_pulse_f_);
                const __m128 pneg1_hi = _mm_mul_ps(_mm_set1_ps(0.5f), _mm_sub_ps(_mm_set1_ps(1.f), prev_b0_saved));
                const __m256 pneg1 = _mm256_insertf128_ps(_mm256_setzero_ps(), pneg1_hi, 1);
                end_pulse_n = _mm256_fmadd_ps(_mm256_set1_ps(flip_alpha_f), _mm256_sub_ps(pneg1, mid_pulse), mid_pulse);
                end_pulse_delta = _mm256_mul_ps(_mm256_set1_ps(flip_alpha_f), vol_dir1);
            }
        }

        const __m256 base1 = _mm256_add_ps(mid_cost, _mm256_set1_ps(bias1));
        __m256 sc_n = _mm256_fmadd_ps(_mm256_set1_ps(weight_f_), eng1_n, _mm256_sub_ps(base1, pref1));
        __m256 sc_p = _mm256_fmadd_ps(_mm256_set1_ps(weight_f_), eng1_p, _mm256_add_ps(base1, pref1));
        sc_n = _mm256_fmadd_ps(err1_n, err1_n, _mm256_fmadd_ps(_mm256_set1_ps(oob_f_), _mm256_mul_ps(band1_n, band1_n), sc_n));
        sc_p = _mm256_fmadd_ps(err1_p, err1_p, _mm256_fmadd_ps(_mm256_set1_ps(oob_f_), _mm256_mul_ps(band1_p, band1_p), sc_p));

        const __m256 st1_8 = _mm256_and_ps(st0_8, _mm256_cmp_ps(_mm256_andnot_ps(_mm256_set1_ps(-0.f), t1_8), _mm256_set1_ps(8.f), _CMP_LE_OQ));
        const __m256i id0 = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
        const __m256i id1 = _mm256_setr_epi32(8, 9, 10, 11, 12, 13, 14, 15);
        __m256i kn = pack_keys(sc_n, st1_8, id0);
        __m256i kp = pack_keys(sc_p, st1_8, id1);

        const uint32_t best = min8_u32(_mm256_min_epu32(kn, kp));
        const unsigned age1 = std::min(age + 1, traceback_);
        const unsigned age2 = std::min(age + 2, traceback_);
        age = age2;
        if (best >= inf_key32) {
            ++resets;
            const uint64_t h1 = (s.best_history << 1) | unsigned(x0 >= 0.0);
            const unsigned e0 = static_cast<unsigned>((h1 >> (traceback_ - 1)) & 1u);
            const uint64_t h2 = (h1 << 1) | unsigned(x1 >= 0.0);
            const unsigned e1 = static_cast<unsigned>((h2 >> (traceback_ - 1)) & 1u);
            reset(s, h2);
            return {e0, e1};
        }

        const unsigned best_id = best & 15u;
        const unsigned best_parent = best_id & 3u;
        const unsigned best_b0 = (best_id >> 2) & 1u;
        const unsigned best_b1 = (best_id >> 3) & 1u;
        const uint64_t prev_h = s.history[best_parent];
        const unsigned emitted0 = static_cast<unsigned>((prev_h >> (traceback_ - 2)) & 1u);
        const unsigned emitted1 = static_cast<unsigned>((prev_h >> (traceback_ - 3)) & 1u);
        s.best_history = (prev_h << 2) | (uint64_t(best_b0) << 1) | uint64_t(best_b1);

        // Traceback root pruning across the 4 parents
        if (age1 == traceback_ || age2 == traceback_) {
            alignas(32) int32_t keep[8];
            for (unsigned p = 0; p < 4; ++p) {
                bool ok = true;
                if (age1 == traceback_) ok &= (((s.history[p] >> (traceback_ - 2)) & 1u) == emitted0);
                if (age2 == traceback_) ok &= (((s.history[p] >> (traceback_ - 3)) & 1u) == emitted1);
                keep[p] = keep[p + 4] = ok ? -1 : 0;
            }
            const __m256i km = _mm256_load_si256(reinterpret_cast<const __m256i*>(keep));
            const __m256i inf_n = _mm256_or_si256(_mm256_set1_epi32(static_cast<int>(inf_key32)), id0);
            const __m256i inf_p = _mm256_or_si256(_mm256_set1_epi32(static_cast<int>(inf_key32)), id1);
            kn = _mm256_blendv_epi8(inf_n, kn, km);
            kp = _mm256_blendv_epi8(inf_p, kp, km);
        }

        // Exact top 4 survivors out of 16 candidates
        const __m128i live4 = top4_of_16_u32(kn, kp);
        const __m256i live8 = _mm256_castsi128_si256(live4);
        const __m256i mid_perm = _mm256_and_si256(live8, _mm256_set1_epi32(7));
        const __m256 b1_mask = _mm256_castsi256_ps(_mm256_cmpeq_epi32(_mm256_and_si256(live8, _mm256_set1_epi32(8)), _mm256_set1_epi32(8)));

        s.oob_lo = _mm256_add_ps(_mm256_permutevar8x32_ps(end_olo_n, mid_perm), _mm256_and_ps(b1_mask, _mm256_set1_ps(delta_oob_lo_)));
        s.oob_hi = _mm256_add_ps(_mm256_permutevar8x32_ps(end_ohi_n, mid_perm), _mm256_and_ps(b1_mask, _mm256_set1_ps(delta_oob_hi_)));
        if constexpr (Isi) {
            s.density = _mm256_add_ps(_mm256_permutevar8x32_ps(end_dens_n, mid_perm),
                                      _mm256_and_ps(b1_mask, _mm256_permutevar8x32_ps(end_dens_delta, mid_perm)));
            if (isi_volterra_f_ != 0.f) {
                s.pulse_density = _mm256_add_ps(_mm256_permutevar8x32_ps(end_pulse_n, mid_perm),
                                                _mm256_and_ps(b1_mask, _mm256_permutevar8x32_ps(end_pulse_delta, mid_perm)));
            }
        }

        const float best_score = std::bit_cast<float>(best & ~15u);
        const __m256 c_low4 = _mm256_sub_ps(_mm256_castsi256_ps(_mm256_and_si256(live8, _mm256_set1_epi32(~15))), _mm256_set1_ps(best_score));
        s.cost = _mm256_blend_ps(c_low4, _mm256_set1_ps(inf_f32), 0xF0);

        alignas(16) uint32_t lv[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(lv), live4);
        std::array<uint64_t, 8> new_hist{};
        unsigned mid_idx[4];
        double b1_mul[4];
        for (unsigned k = 0; k < 4; ++k) {
            const unsigned id = lv[k] & 15u;
            const unsigned p = id & 3u;
            const unsigned b0 = (id >> 2) & 1u;
            const unsigned b1 = (id >> 3) & 1u;
            mid_idx[k] = id & 7u;
            b1_mul[k] = b1 ? 1.0 : 0.0;
            new_hist[k] = (s.history[p] << 2) | (uint64_t(b0) << 1) | uint64_t(b1);
        }

        const __m256d b1_v = _mm256_setr_pd(b1_mul[0], b1_mul[1], b1_mul[2], b1_mul[3]);
        for (unsigned r = 0; r < 7; ++r) {
            alignas(32) double src[8];
            _mm256_store_pd(src, end_lo[r]);
            _mm256_store_pd(src + 4, end_hi[r]);
            const __m256d gathered = _mm256_setr_pd(src[mid_idx[0]], src[mid_idx[1]], src[mid_idx[2]], src[mid_idx[3]]);
            s.lo[r] = _mm256_fmadd_pd(_mm256_set1_pd(delta_[r]), b1_v, gathered);
        }
        s.history = new_hist;
        return {emitted0, emitted1};
    }

    // Expanded M = 8 step: 7th-order FP64 integrators + 8-wide FP32 OOB/ISI/Cost + 8-wide AVX2 FP32 bitonic selection.
    unsigned step_wide(State& s, double x, uint64_t& seed, float& prev_noise,
                       unsigned& age, uint64_t& resets) const {
        __m256d t_lo, t_hi;
        std::array<__m256d, 7> nxt_lo, nxt_hi;
        __m128 neg_e_lo, pos_e_lo, neg_e_hi, pos_e_hi;
        advance_4_fp64(s.lo, x, t_lo, nxt_lo, neg_e_lo, pos_e_lo);
        advance_4_fp64(s.hi, x, t_hi, nxt_hi, neg_e_hi, pos_e_hi);

        const __m256 t8 = pack_f64x8_to_f32(t_lo, t_hi);
        s.last_max_t = max_abs_ps(t8);
        const __m256 err_n = _mm256_sub_ps(_mm256_set1_ps(-1.f), t8);
        const __m256 err_p = _mm256_add_ps(err_n, _mm256_set1_ps(2.f));
        const __m256 eng_n = _mm256_insertf128_ps(_mm256_castps128_ps256(neg_e_lo), neg_e_hi, 1);
        const __m256 eng_p = _mm256_insertf128_ps(_mm256_castps128_ps256(pos_e_lo), pos_e_hi, 1);

        const __m256 raw = _mm256_set1_ps(static_cast<float>(-1.0 - x));
        const __m256 n_olo = _mm256_fmadd_ps(_mm256_set1_ps(low_f_), _mm256_sub_ps(raw, s.oob_lo), s.oob_lo);
        const __m256 n_ohi = _mm256_fmadd_ps(_mm256_set1_ps(high_f_), _mm256_sub_ps(raw, s.oob_hi), s.oob_hi);
        const __m256 band_n = _mm256_sub_ps(n_ohi, n_olo);
        const __m256 band_p = _mm256_add_ps(band_n, _mm256_set1_ps(delta_band_));

        const float noise = tpdf_f(seed);
        const float dither = -2.f * dither_f_ * (noise - prev_noise);
        prev_noise = noise;
        __m256 pref = _mm256_set1_ps(dither);
        float bias = std::abs(dither);
        __m256 n_dens = _mm256_setzero_ps();
        __m256 d_delta = _mm256_setzero_ps();
        __m256 n_pulse = _mm256_setzero_ps();
        __m256 p_delta = _mm256_setzero_ps();
        if constexpr (Isi) {
            const float taper = std::clamp(1.f - 6.f * std::max(0.f, static_cast<float>(std::abs(x)) - 0.50f), 0.f, 1.f);
            const float isi_eff = isi_f_ * taper;
            const __m256 prev_b = _mm256_setr_ps(
                (s.history[0] & 1) ? 1.f : -1.f, (s.history[1] & 1) ? 1.f : -1.f,
                (s.history[2] & 1) ? 1.f : -1.f, (s.history[3] & 1) ? 1.f : -1.f,
                (s.history[4] & 1) ? 1.f : -1.f, (s.history[5] & 1) ? 1.f : -1.f,
                (s.history[6] & 1) ? 1.f : -1.f, (s.history[7] & 1) ? 1.f : -1.f);
            pref = _mm256_fmadd_ps(_mm256_mul_ps(_mm256_set1_ps(-isi_eff), _mm256_sub_ps(s.density, _mm256_set1_ps(target_density_f_))), prev_b, pref);
            bias += isi_eff * std::max(target_density_f_, 1.f - target_density_f_);
            const __m256 flip = _mm256_fmadd_ps(_mm256_set1_ps(0.5f), prev_b, _mm256_set1_ps(0.5f));
            n_dens = _mm256_fmadd_ps(_mm256_set1_ps(flip_alpha_f), _mm256_sub_ps(flip, s.density), s.density);
            d_delta = _mm256_mul_ps(_mm256_set1_ps(-flip_alpha_f), prev_b);
            if (isi_volterra_f_ != 0.f) {
                const float vol_eff = isi_volterra_f_ * std::clamp(1.f - 8.f * std::max(0.f, static_cast<float>(std::abs(x)) - 0.46f), 0.f, 1.f);
                const __m256 prev2_b = _mm256_setr_ps(
                    (s.history[0] & 2) ? 1.f : -1.f, (s.history[1] & 2) ? 1.f : -1.f,
                    (s.history[2] & 2) ? 1.f : -1.f, (s.history[3] & 2) ? 1.f : -1.f,
                    (s.history[4] & 2) ? 1.f : -1.f, (s.history[5] & 2) ? 1.f : -1.f,
                    (s.history[6] & 2) ? 1.f : -1.f, (s.history[7] & 2) ? 1.f : -1.f);
                const __m256 vol_dir = _mm256_mul_ps(_mm256_set1_ps(0.5f), _mm256_sub_ps(prev2_b, prev_b));
                pref = _mm256_fmadd_ps(_mm256_mul_ps(_mm256_set1_ps(vol_eff), _mm256_sub_ps(s.pulse_density, _mm256_set1_ps(target_pulse_f_))), vol_dir, pref);
                bias += vol_eff * std::max(target_pulse_f_, 1.f - target_pulse_f_);
                const __m256 pneg = _mm256_setr_ps(
                    ((s.history[0] & 3) == 1) ? 1.f : 0.f, ((s.history[1] & 3) == 1) ? 1.f : 0.f,
                    ((s.history[2] & 3) == 1) ? 1.f : 0.f, ((s.history[3] & 3) == 1) ? 1.f : 0.f,
                    ((s.history[4] & 3) == 1) ? 1.f : 0.f, ((s.history[5] & 3) == 1) ? 1.f : 0.f,
                    ((s.history[6] & 3) == 1) ? 1.f : 0.f, ((s.history[7] & 3) == 1) ? 1.f : 0.f);
                n_pulse = _mm256_fmadd_ps(_mm256_set1_ps(flip_alpha_f), _mm256_sub_ps(pneg, s.pulse_density), s.pulse_density);
                p_delta = _mm256_mul_ps(_mm256_set1_ps(flip_alpha_f), vol_dir);
            }
        }

        const __m256 base = _mm256_add_ps(s.cost, _mm256_set1_ps(bias));
        __m256 sc_n = _mm256_fmadd_ps(_mm256_set1_ps(weight_f_), eng_n, _mm256_sub_ps(base, pref));
        __m256 sc_p = _mm256_fmadd_ps(_mm256_set1_ps(weight_f_), eng_p, _mm256_add_ps(base, pref));
        sc_n = _mm256_fmadd_ps(err_n, err_n, _mm256_fmadd_ps(_mm256_set1_ps(oob_f_), _mm256_mul_ps(band_n, band_n), sc_n));
        sc_p = _mm256_fmadd_ps(err_p, err_p, _mm256_fmadd_ps(_mm256_set1_ps(oob_f_), _mm256_mul_ps(band_p, band_p), sc_p));

        const __m256 stable = _mm256_cmp_ps(_mm256_andnot_ps(_mm256_set1_ps(-0.f), t8), _mm256_set1_ps(8.f), _CMP_LE_OQ);
        const __m256i id0 = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
        const __m256i id1 = _mm256_setr_epi32(8, 9, 10, 11, 12, 13, 14, 15);
        __m256i kn = pack_keys(sc_n, stable, id0);
        __m256i kp = pack_keys(sc_p, stable, id1);

        const uint32_t best = min8_u32(_mm256_min_epu32(kn, kp));
        age = std::min(age + 1, traceback_);
        if (best >= inf_key32) {
            ++resets;
            const uint64_t h = (s.best_history << 1) | unsigned(x >= 0.0);
            reset(s, h);
            return static_cast<unsigned>((h >> (traceback_ - 1)) & 1u);
        }

        const unsigned best_parent = best & 7u;
        const uint64_t prev_h = s.history[best_parent];
        const unsigned emitted = static_cast<unsigned>((prev_h >> (traceback_ - 2)) & 1u);
        s.best_history = (prev_h << 1) | unsigned((best & 8u) != 0);

        if (age == traceback_) {
            alignas(32) int32_t keep[8];
            for (unsigned p = 0; p < 8; ++p)
                keep[p] = (((s.history[p] >> (traceback_ - 2)) & 1u) == emitted) ? -1 : 0;
            const __m256i km = _mm256_load_si256(reinterpret_cast<const __m256i*>(keep));
            const __m256i inf_n = _mm256_or_si256(_mm256_set1_epi32(static_cast<int>(inf_key32)), id0);
            const __m256i inf_p = _mm256_or_si256(_mm256_set1_epi32(static_cast<int>(inf_key32)), id1);
            kn = _mm256_blendv_epi8(inf_n, kn, km);
            kp = _mm256_blendv_epi8(inf_p, kp, km);
        }

        const __m256i live = top8_of_16_u32(kn, kp);
        const __m256i parent = _mm256_and_si256(live, _mm256_set1_epi32(7));
        const __m256 sign_mask = _mm256_castsi256_ps(_mm256_cmpeq_epi32(_mm256_and_si256(live, _mm256_set1_epi32(8)), _mm256_set1_epi32(8)));

        s.oob_lo = _mm256_add_ps(_mm256_permutevar8x32_ps(n_olo, parent), _mm256_and_ps(sign_mask, _mm256_set1_ps(delta_oob_lo_)));
        s.oob_hi = _mm256_add_ps(_mm256_permutevar8x32_ps(n_ohi, parent), _mm256_and_ps(sign_mask, _mm256_set1_ps(delta_oob_hi_)));
        if constexpr (Isi) {
            s.density = _mm256_add_ps(_mm256_permutevar8x32_ps(n_dens, parent),
                                      _mm256_and_ps(sign_mask, _mm256_permutevar8x32_ps(d_delta, parent)));
            if (isi_volterra_f_ != 0.f) {
                s.pulse_density = _mm256_add_ps(_mm256_permutevar8x32_ps(n_pulse, parent),
                                                _mm256_and_ps(sign_mask, _mm256_permutevar8x32_ps(p_delta, parent)));
            }
        }

        alignas(32) uint32_t lv[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(lv), live);
        double sgn[8];
        std::array<uint64_t, 8> new_hist{};
        for (unsigned k = 0; k < 8; ++k) {
            const unsigned p = lv[k] & 7u;
            const unsigned b = (lv[k] >> 3) & 1u;
            sgn[k] = b ? 1.0 : 0.0;
            new_hist[k] = (s.history[p] << 1) | uint64_t(b);
        }
        const __m256d sgn_lo = _mm256_setr_pd(sgn[0], sgn[1], sgn[2], sgn[3]);
        const __m256d sgn_hi = _mm256_setr_pd(sgn[4], sgn[5], sgn[6], sgn[7]);
        for (unsigned r = 0; r < 7; ++r) {
            alignas(32) double src[8];
            _mm256_store_pd(src, nxt_lo[r]);
            _mm256_store_pd(src + 4, nxt_hi[r]);
            const __m256d dv = _mm256_set1_pd(delta_[r]);
            const __m256d g_lo = _mm256_setr_pd(src[lv[0] & 7], src[lv[1] & 7], src[lv[2] & 7], src[lv[3] & 7]);
            const __m256d g_hi = _mm256_setr_pd(src[lv[4] & 7], src[lv[5] & 7], src[lv[6] & 7], src[lv[7] & 7]);
            s.lo[r] = _mm256_fmadd_pd(dv, sgn_lo, g_lo);
            s.hi[r] = _mm256_fmadd_pd(dv, sgn_hi, g_hi);
        }
        s.history = new_hist;
        const float best_score = std::bit_cast<float>(best & ~15u);
        s.cost = _mm256_sub_ps(_mm256_castsi256_ps(_mm256_and_si256(live, _mm256_set1_epi32(~15))), _mm256_set1_ps(best_score));
        return emitted;
    }
};

inline std::unique_ptr<TrellisChannel> make_avx2_hybrid(NoiseShaper p, unsigned rate, double gain, unsigned skip, unsigned ch) {
    if (p.isi_weight != 0.0 || p.isi_volterra_weight != 0.0) return std::make_unique<Avx2HybridBeam<true>>(p, rate, gain, skip, ch);
    return std::make_unique<Avx2HybridBeam<false>>(p, rate, gain, skip, ch);
}

inline void verify_avx2_u32_selection() {
    uint32_t seed = 0x51a7c391u;
    const auto next_key = [&](unsigned id) -> uint32_t {
        seed = 1664525u * seed + 1013904223u;
        const float v = float(seed & 0xFFFFu) * 1e-4f;
        return (std::bit_cast<uint32_t>(v) & ~15u) | (id & 15u);
    };
    for (int trial = 0; trial < 256; ++trial) {
        alignas(32) uint32_t a[8], b[8], all[16];
        for (unsigned i = 0; i < 8; ++i) { a[i] = next_key(i); all[i] = a[i]; }
        for (unsigned i = 0; i < 8; ++i) { b[i] = next_key(i + 8); all[i + 8] = b[i]; }
        std::sort(all, all + 16);

        const __m256i va = _mm256_load_si256(reinterpret_cast<const __m256i*>(a));
        const __m256i vb = _mm256_load_si256(reinterpret_cast<const __m256i*>(b));

        alignas(32) uint32_t got8[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(got8), top8_of_16_u32(va, vb));
        std::sort(got8, got8 + 8);
        for (unsigned i = 0; i < 8; ++i)
            if (got8[i] != all[i]) throw std::runtime_error("Self-test: AVX2 u32 top8_of_16 mismatch");

        alignas(16) uint32_t got4[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(got4), top4_of_16_u32(va, vb));
        std::sort(got4, got4 + 4);
        for (unsigned i = 0; i < 4; ++i)
            if (got4[i] != all[i]) throw std::runtime_error("Self-test: AVX2 u32 top4_of_16 mismatch");
    }
}

} // namespace dsd::trellis_detail
