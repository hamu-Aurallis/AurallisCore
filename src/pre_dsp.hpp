#pragma once

#include "dd_math.hpp"
#include "dsp.hpp"
#include "fft_fir.hpp"
#include "spatial_engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dsd {

enum class PeqType { peak, low_shelf, high_shelf, low_pass, high_pass };

struct PeqBand {
    bool enabled = false;
    PeqType type = PeqType::peak;
    double freq_hz = 1000.0;
    double gain_db = 0.0;
    double q = 1.0;
};

struct PreDspConfig {
    bool peq_enabled = false;
    double peq_preamp_db = 0.0;
    std::vector<PeqBand> peq_bands;

    bool conv_enabled = false;
    std::string conv_path; // UTF-8 path to WAV impulse response
    double conv_gain_db = 0.0;

    int crossfeed_level = 0; // 0 (OFF) .. 10 (Max), 5 = Standard
    int crossfeed_mode = 0;  // 0 = BS2B Standard, 1 = Advanced ITD (head-shadow + fractional interaural time delay)
    bool nos_sinc_comp = false; // Linear-phase FP64 inverse-sinc roll-off compensation for NOS DACs
    double balance_db = 0.0; // -6.0 .. +6.0 dB (<0 shifts left by attenuating R, >0 shifts right by attenuating L)
    bool invert_polarity = false;

    // ISO 226 Dynamic Loudness Compensation (coupled to main FP64 volume dial over a 20 dB ramp below vol_ref_db)
    bool loudness_enabled = false;
    double loudness_bass_db = 6.0;    // 0.0 .. 10.0 dB max bass boost at vol_ref - 20 dB (95 Hz low-shelf, Q=0.55)
    double loudness_treble_db = 4.0;  // 0.0 .. 10.0 dB max treble boost at vol_ref - 20 dB (9.5 kHz high-shelf, Q=0.55)
    double loudness_vol_ref_db = -5.0; // -60.0 .. 0.0 dB reference level where loudness boost is 0 dB

    // ITU-R BS.1770-4 / EBU R128 K-Weighted Loudness Normalization (64-bit FP64, peak-safe)
    bool loudness_norm_enabled = false;
    int loudness_norm_mode = 0; // 0 = Per-Track constant gain (Player only), 1 = Always dynamic real-time adaptive
    double loudness_norm_target_lufs = -16.0; // -23.0 .. -10.0 LUFS
    double loudness_norm_track_gain_db = 0.0; // Pre-computed constant track gain (-18.0 .. +6.0 dB)

    // Aurallis Spatial Engine (64-bit FP64 2-stage binaural room + 360° Direct/Ambience)
    aurallis::SpatialConfig spatial{};

    // Selectable Pre-DSP math precision: fp64 (standard 64-bit) or dd106 (106-bit Double-Double)
    Precision dsp_precision = Precision::fp64;

    double loudness_factor(double volume_db) const {
        if (!loudness_enabled) return 0.0;
        const double drop = loudness_vol_ref_db - volume_db;
        if (drop <= 0.0) return 0.0;
        return std::clamp(drop / 20.0, 0.0, 1.0);
    }

    bool has_active_loudness(double volume_db) const {
        const double f = loudness_factor(volume_db);
        return f > 1e-4 && (loudness_bass_db * f > 0.01 || loudness_treble_db * f > 0.01);
    }

    bool has_active_peq() const {
        if (!peq_enabled) return false;
        if (std::abs(peq_preamp_db) > 1e-6) return true;
        for (const auto& b : peq_bands) {
            if (!b.enabled) continue;
            if (b.type == PeqType::low_pass || b.type == PeqType::high_pass || std::abs(b.gain_db) > 1e-6)
                return true;
        }
        return false;
    }

    bool has_active_conv() const {
        return conv_enabled && !conv_path.empty();
    }

    bool has_active_spatial() const {
        return spatial.is_active();
    }

    bool is_bypass(double volume_db = -3.0) const {
        return !has_active_peq() && !has_active_conv() &&
               !has_active_loudness(volume_db) &&
               !loudness_norm_enabled &&
               !has_active_spatial() &&
               crossfeed_level <= 0 &&
               !nos_sinc_comp &&
               std::abs(balance_db) <= 1e-6 &&
               !invert_polarity;
    }

    std::string summary(double volume_db = -3.0) const {
        std::string s;
        const auto add = [&](const std::string& tag) {
            if (!s.empty()) s += " · ";
            s += tag;
        };
        if (loudness_norm_enabled) {
            add(std::string(loudness_norm_mode == 1 ? "Norm-Dyn " : "Norm ") +
                std::to_string(static_cast<int>(std::llround(loudness_norm_target_lufs))) + "LUFS");
        }
        if (has_active_spatial() && spatial.before_peq) {
            std::string sp = (spatial.hrtf == aurallis::HrtfProfile::external && !spatial.brir_path.empty())
                ? std::string("Spatial:BRIR")
                : (std::string("Spatial:") + aurallis::spatial_preset_key(spatial.preset));
            add(sp);
        }
        if (has_active_peq()) add("PEQ");
        if (has_active_conv()) add("Conv");
        if (loudness_enabled) add(has_active_loudness(volume_db) ? "Loud" : "Loud(0dB)");
        if (has_active_spatial() && !spatial.before_peq) {
            std::string sp = (spatial.hrtf == aurallis::HrtfProfile::external && !spatial.brir_path.empty())
                ? std::string("Spatial:BRIR")
                : (std::string("Spatial:") + aurallis::spatial_preset_key(spatial.preset));
            add(sp);
        }
        if (crossfeed_level > 0 && !has_active_spatial())
            add((crossfeed_mode == 1 ? "XFeed-ITD " : "XFeed ") + std::to_string(crossfeed_level));
        if (nos_sinc_comp) add("NOS-Sinc");
        if (std::abs(balance_db) > 1e-6) add("Bal");
        if (invert_polarity) add("Inv180");
        return s;
    }

    static PreDspConfig load_file(const std::filesystem::path& path) {
        PreDspConfig cfg;
        std::ifstream in(path, std::ios::binary);
        if (!in) return cfg;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // Strip UTF-8 BOM on first line if present
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
            if (line.empty() || line[0] == '#') continue;
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq);
            const std::string val = line.substr(eq + 1);
            try {
                if (key == "peq_enabled") cfg.peq_enabled = (val == "1" || val == "true");
                else if (key == "peq_preamp_db") cfg.peq_preamp_db = std::clamp(std::stod(val), -24.0, 12.0);
                else if (key == "conv_enabled") cfg.conv_enabled = (val == "1" || val == "true");
                else if (key == "conv_path") cfg.conv_path = val;
                else if (key == "conv_gain_db") cfg.conv_gain_db = std::clamp(std::stod(val), -24.0, 12.0);
                else if (key == "crossfeed") {
                    if (val == "natural") cfg.crossfeed_level = 5;
                    else if (val == "gentle") cfg.crossfeed_level = 3;
                    else if (val == "warm") cfg.crossfeed_level = 1;
                    else if (val == "off") cfg.crossfeed_level = 0;
                    else cfg.crossfeed_level = std::clamp(std::stoi(val), 0, 10);
                } else if (key == "crossfeed_mode") {
                    cfg.crossfeed_mode = (val == "itd" || val == "1") ? 1 : 0;
                } else if (key == "nos_sinc_comp") {
                    cfg.nos_sinc_comp = (val == "1" || val == "true");
                } else if (key == "balance_db") cfg.balance_db = std::clamp(std::stod(val), -6.0, 6.0);
                else if (key == "invert_polarity") cfg.invert_polarity = (val == "1" || val == "true");
                else if (key == "loudness_enabled") cfg.loudness_enabled = (val == "1" || val == "true");
                else if (key == "loudness_bass_db") cfg.loudness_bass_db = std::clamp(std::stod(val), 0.0, 10.0);
                else if (key == "loudness_treble_db") cfg.loudness_treble_db = std::clamp(std::stod(val), 0.0, 10.0);
                else if (key == "loudness_vol_ref_db") cfg.loudness_vol_ref_db = std::clamp(std::stod(val), -60.0, 0.0);
                else if (key == "loudness_norm_enabled") cfg.loudness_norm_enabled = (val == "1" || val == "true");
                else if (key == "loudness_norm_mode") cfg.loudness_norm_mode = (val == "1" || val == "dynamic") ? 1 : 0;
                else if (key == "loudness_norm_target_lufs") cfg.loudness_norm_target_lufs = std::clamp(std::stod(val), -23.0, -10.0);
                else if (key == "loudness_norm_track_gain_db") cfg.loudness_norm_track_gain_db = std::clamp(std::stod(val), -18.0, 6.0);
                else if (key == "spatial_enabled") cfg.spatial.enabled = (val == "1" || val == "true");
                else if (key == "spatial_preset") cfg.spatial.preset = aurallis::parse_spatial_preset(val);
                else if (key == "spatial_hrtf") cfg.spatial.hrtf = aurallis::parse_hrtf_profile(val);
                else if (key == "spatial_brir_path") cfg.spatial.brir_path = val;
                else if (key == "spatial_angle_deg") cfg.spatial.angle_deg = std::clamp(std::stod(val), 15.0, 55.0);
                else if (key == "spatial_room") cfg.spatial.room = std::clamp(std::stod(val), 0.0, 100.0);
                else if (key == "spatial_pinna_fit") cfg.spatial.pinna_fit = std::clamp(std::stod(val), -50.0, 50.0);
                else if (key == "spatial_ambience") cfg.spatial.ambience = std::clamp(std::stod(val), 0.0, 100.0);
                else if (key == "spatial_depth") cfg.spatial.depth = std::clamp(std::stod(val), 0.0, 100.0);
                else if (key == "spatial_mix") cfg.spatial.mix = std::clamp(std::stod(val), 0.0, 100.0);
                else if (key == "spatial_before_peq") cfg.spatial.before_peq = (val == "1" || val == "true");
                else if (key == "dsp_precision") cfg.dsp_precision = (val == "106" || val == "dd106") ? Precision::dd106 : Precision::fp64;
                else if (key == "band") {
                    // Format: enabled,type,freq,gain,q
                    std::array<std::string, 5> parts{};
                    size_t start = 0, idx = 0;
                    while (idx < 5 && start <= val.size()) {
                        const auto comma = val.find(',', start);
                        parts[idx++] = comma == std::string::npos ? val.substr(start) : val.substr(start, comma - start);
                        if (comma == std::string::npos) break;
                        start = comma + 1;
                    }
                    if (idx == 5 && cfg.peq_bands.size() < 32) {
                        PeqBand b;
                        b.enabled = (parts[0] == "1" || parts[0] == "true");
                        if (parts[1] == "LSC" || parts[1] == "LS") b.type = PeqType::low_shelf;
                        else if (parts[1] == "HSC" || parts[1] == "HS") b.type = PeqType::high_shelf;
                        else if (parts[1] == "LP" || parts[1] == "LPQ") b.type = PeqType::low_pass;
                        else if (parts[1] == "HP" || parts[1] == "HPQ") b.type = PeqType::high_pass;
                        else b.type = PeqType::peak;
                        b.freq_hz = std::clamp(std::stod(parts[2]), 10.0, 48000.0);
                        b.gain_db = std::clamp(std::stod(parts[3]), -24.0, 24.0);
                        b.q = std::clamp(std::stod(parts[4]), 0.1, 20.0);
                        cfg.peq_bands.push_back(b);
                    }
                }
            } catch (...) {
                // Ignore malformed individual lines safely.
            }
        }
        return cfg;
    }
};

namespace detail {

struct Biquad64 {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;
    double z1l = 0.0, z2l = 0.0;
    double z1r = 0.0, z2r = 0.0;

    // 106-bit Double-Double coefficients & TDF-II states (eliminates low-freq high-Q IIR state quantization)
    Dd b0_dd{1.0, 0.0}, b1_dd{0.0, 0.0}, b2_dd{0.0, 0.0};
    Dd a1_dd{0.0, 0.0}, a2_dd{0.0, 0.0};
    Dd z1l_dd{0.0, 0.0}, z2l_dd{0.0, 0.0};
    Dd z1r_dd{0.0, 0.0}, z2r_dd{0.0, 0.0};

    void sync_dd_coeffs(double raw_b0, double raw_b1, double raw_b2, double raw_a1, double raw_a2, double raw_a0 = 1.0) noexcept {
        const Dd da0{raw_a0, 0.0};
        b0_dd = dd_ops::div({raw_b0, 0.0}, da0);
        b1_dd = dd_ops::div({raw_b1, 0.0}, da0);
        b2_dd = dd_ops::div({raw_b2, 0.0}, da0);
        a1_dd = dd_ops::div({raw_a1, 0.0}, da0);
        a2_dd = dd_ops::div({raw_a2, 0.0}, da0);
        b0 = b0_dd.hi + b0_dd.lo;
        b1 = b1_dd.hi + b1_dd.lo;
        b2 = b2_dd.hi + b2_dd.lo;
        a1 = a1_dd.hi + a1_dd.lo;
        a2 = a2_dd.hi + a2_dd.lo;
    }

    // Continuous-time analog RBJ prototype magnitude squared |H_a(j * 2*pi*f)|^2
    static double analog_mag2(const PeqBand& b, double f_hz) noexcept {
        const double fc = std::max(10.0, b.freq_hz);
        const double q = std::clamp(b.q, 0.1, 20.0);
        const double r = f_hz / fc;
        const double r2 = r * r;
        const double A = std::pow(10.0, b.gain_db / 40.0);
        switch (b.type) {
        case PeqType::peak: {
            if (std::abs(b.gain_db) < 1e-6) return 1.0;
            const double d = 1.0 - r2;
            const double num = d * d + (A * r / q) * (A * r / q);
            const double den = d * d + (r / (A * q)) * (r / (A * q));
            return num / den;
        }
        case PeqType::low_shelf: {
            if (std::abs(b.gain_db) < 1e-6) return 1.0;
            const double nr = A - r2;
            const double ni = std::sqrt(A) * r / q;
            const double dr = 1.0 - A * r2;
            const double di = std::sqrt(A) * r / q;
            return (A * A) * (nr * nr + ni * ni) / (dr * dr + di * di);
        }
        case PeqType::high_shelf: {
            if (std::abs(b.gain_db) < 1e-6) return 1.0;
            const double nr = 1.0 - A * r2;
            const double ni = std::sqrt(A) * r / q;
            const double dr = A - r2;
            const double di = std::sqrt(A) * r / q;
            return (A * A) * (nr * nr + ni * ni) / (dr * dr + di * di);
        }
        case PeqType::low_pass: {
            const double dr = 1.0 - r2;
            const double di = r / q;
            return 1.0 / (dr * dr + di * di);
        }
        case PeqType::high_pass: {
            const double dr = 1.0 - r2;
            const double di = r / q;
            return (r2 * r2) / (dr * dr + di * di);
        }
        }
        return 1.0;
    }

    double mag_db_at(double f_hz, double d_fs) const noexcept {
        const double w = 2.0 * std::numbers::pi * f_hz / d_fs;
        const std::complex<double> z1 = std::polar(1.0, -w);
        const std::complex<double> z2 = std::polar(1.0, -2.0 * w);
        const auto num = b0 + b1 * z1 + b2 * z2;
        const auto den = 1.0 + a1 * z1 + a2 * z2;
        return 10.0 * std::log10(std::max(1e-30, std::norm(num) / std::max(1e-30, std::norm(den))));
    }

    bool is_stable() const noexcept {
        return std::isfinite(b0) && std::isfinite(b1) && std::isfinite(b2) &&
               std::isfinite(a1) && std::isfinite(a2) &&
               std::abs(a2) < 0.9999999 && std::abs(a1) < (1.0 + a2 - 1e-9);
    }

    static Biquad64 design_rbj_fallback(const PeqBand& band, unsigned fs) noexcept {
        Biquad64 f;
        if (!band.enabled || fs < 8000) return f;
        const double fc = std::clamp(band.freq_hz, 10.0, 0.48 * double(fs));
        const double q = std::clamp(band.q, 0.1, 20.0);
        const double w0 = 2.0 * std::numbers::pi * fc / double(fs);
        const double cos_w0 = std::cos(w0);
        const double sin_w0 = std::sin(w0);
        const double alpha = sin_w0 / (2.0 * q);
        const double A = std::pow(10.0, band.gain_db / 40.0);

        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
        switch (band.type) {
        case PeqType::peak:
            if (std::abs(band.gain_db) < 1e-6) return f;
            b0 = 1.0 + alpha * A;
            b1 = -2.0 * cos_w0;
            b2 = 1.0 - alpha * A;
            a0 = 1.0 + alpha / A;
            a1 = -2.0 * cos_w0;
            a2 = 1.0 - alpha / A;
            break;
        case PeqType::low_shelf: {
            if (std::abs(band.gain_db) < 1e-6) return f;
            const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1.0) - (A - 1.0) * cos_w0 + two_sqrt_a_alpha);
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cos_w0);
            b2 = A * ((A + 1.0) - (A - 1.0) * cos_w0 - two_sqrt_a_alpha);
            a0 = (A + 1.0) + (A - 1.0) * cos_w0 + two_sqrt_a_alpha;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cos_w0);
            a2 = (A + 1.0) + (A - 1.0) * cos_w0 - two_sqrt_a_alpha;
            break;
        }
        case PeqType::high_shelf: {
            if (std::abs(band.gain_db) < 1e-6) return f;
            const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1.0) + (A - 1.0) * cos_w0 + two_sqrt_a_alpha);
            b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cos_w0);
            b2 = A * ((A + 1.0) + (A - 1.0) * cos_w0 - two_sqrt_a_alpha);
            a0 = (A + 1.0) - (A - 1.0) * cos_w0 + two_sqrt_a_alpha;
            a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cos_w0);
            a2 = (A + 1.0) - (A - 1.0) * cos_w0 - two_sqrt_a_alpha;
            break;
        }
        case PeqType::low_pass:
            b0 = 0.5 * (1.0 - cos_w0);
            b1 = 1.0 - cos_w0;
            b2 = 0.5 * (1.0 - cos_w0);
            a0 = 1.0 + alpha;
            a1 = -2.0 * cos_w0;
            a2 = 1.0 - alpha;
            break;
        case PeqType::high_pass:
            b0 = 0.5 * (1.0 + cos_w0);
            b1 = -(1.0 + cos_w0);
            b2 = 0.5 * (1.0 + cos_w0);
            a0 = 1.0 + alpha;
            a1 = -2.0 * cos_w0;
            a2 = 1.0 - alpha;
            break;
        }
        f.sync_dd_coeffs(b0, b1, b2, a1, a2, a0);
        return f;
    }

    // Orfanidis (1997) / Vicanek (2016) De-cramped Analog-Matched 64-bit Biquad Design:
    // Eliminates 44.1/48 kHz bilinear Nyquist cramping across 8..20 kHz bands while remaining
    // 100% minimum-phase, unconditionally stable, and zero-overhead in TDF-II processing.
    static Biquad64 design(const PeqBand& band, unsigned fs) {
        Biquad64 f;
        if (!band.enabled || fs < 8000) return f;
        const double d_fs = double(fs);
        const double nyq = 0.5 * d_fs;
        const double fc = std::clamp(band.freq_hz, 10.0, 48000.0);
        const double q = std::clamp(band.q, 0.1, 20.0);
        constexpr double pi = std::numbers::pi_v<double>;

        // 1. Peaking EQ: Orfanidis Prescribed-Nyquist-Gain Matched Bell
        if (band.type == PeqType::peak) {
            if (std::abs(band.gain_db) < 1e-6) return f;
            if (fc < 0.492 * d_fs) {
                const double G0 = 1.0;
                const double G = std::pow(10.0, band.gain_db / 20.0);
                const double G02 = 1.0;
                const double G2 = G * G;
                double G12 = analog_mag2(band, nyq);
                if (G2 > G02) G12 = std::clamp(G12, G02 + 1e-12 * (G2 - G02), G2 - 1e-12 * (G2 - G02));
                else          G12 = std::clamp(G12, G2 + 1e-12 * (G02 - G2), G02 - 1e-12 * (G02 - G2));
                const double G1 = std::sqrt(G12);

                const double w0 = 2.0 * pi * fc / d_fs;
                const double t0 = std::tan(0.5 * w0);
                const double W2 = std::sqrt(std::abs(G2 - G12) / std::abs(G2 - G02)) * t0 * t0;

                const double f1 = std::max(2.0, fc * (std::sqrt(1.0 + 0.25 / (q * q)) - 0.5 / q));
                const double t1 = std::tan(pi * f1 / d_fs);
                const double M1 = analog_mag2(band, f1);
                const double dt2 = t1 * t1 - t0 * t0;
                const double dw2 = W2 - t1 * t1;
                const double As2 = std::max(1e-18, (((G2 - G12) / (G2 - M1)) * dt2 * dt2 - dw2 * dw2) / (t1 * t1));
                const double Bs2 = std::max(1e-18, G2 * As2 + 2.0 * (G2 - G12) * t0 * t0 - 2.0 * W2 * (G2 - G0 * G1));
                const double As = std::sqrt(As2);
                const double Bs = std::sqrt(Bs2);

                const double a0 = 1.0 + As + W2;
                f.sync_dd_coeffs(G1 + Bs + G0 * W2, 2.0 * (G0 * W2 - G1), G1 - Bs + G0 * W2,
                                 2.0 * (W2 - 1.0), 1.0 - As + W2, a0);
                if (f.is_stable()) return f;
            }
        }

        // 2. High-Shelf & Low-Shelf: below 0.18*fs bilinear prewarping is <0.02 dB exact;
        //    above 0.18*fs (e.g. 10..20 kHz shelves at 44.1/48 kHz), match exact DC & analog Nyquist gain.
        if (band.type == PeqType::high_shelf || band.type == PeqType::low_shelf) {
            if (std::abs(band.gain_db) < 1e-6) return f;
            if (fc <= 0.18 * d_fs) return design_rbj_fallback(band, fs);

            const double g0 = (band.type == PeqType::low_shelf) ? std::pow(10.0, band.gain_db / 20.0) : 1.0;
            const double g1 = std::sqrt(analog_mag2(band, nyq));
            const double f_ref = std::min(fc, 0.36 * d_fs);
            const double fa = std::max(10.0, 0.55 * f_ref);
            const double fb = std::min(0.44 * d_fs, std::max(fa * 1.35, 1.05 * f_ref));
            const double Ma = analog_mag2(band, fa);
            const double Mb = analog_mag2(band, fb);
            const double ta2 = std::pow(std::tan(pi * fa / d_fs), 2);
            const double tb2 = std::pow(std::tan(pi * fb / d_fs), 2);
            auto solve_for_W2 = [&](double W2, double& out_As2, double& out_Bs2) noexcept -> bool {
                const double Ra = (Ma * (ta2 - W2) * (ta2 - W2) - (g1 * ta2 - g0 * W2) * (g1 * ta2 - g0 * W2)) / ta2;
                const double Rb = (Mb * (tb2 - W2) * (tb2 - W2) - (g1 * tb2 - g0 * W2) * (g1 * tb2 - g0 * W2)) / tb2;
                const double denom = Mb - Ma;
                if (std::abs(denom) < 1e-15) return false;
                out_As2 = (Ra - Rb) / denom;
                out_Bs2 = Ra + Ma * out_As2;
                return out_As2 > 1e-14 && out_Bs2 > 1e-14;
            };
            double best_err = 1e99, best_W2 = 1.0, best_As = 1.0, best_Bs = 1.0;
            bool found = false;
            const double w_center = std::tan(pi * std::min(fc, 0.46 * d_fs) / d_fs);
            const double log_min = std::log(std::max(1e-8, 0.05 * w_center * w_center));
            const double log_max = std::log(std::min(1e6, 40.0 * w_center * w_center + 10.0));
            for (int k = 0; k <= 64; ++k) {
                const double W2 = std::exp(log_min + (log_max - log_min) * double(k) / 64.0);
                double As2 = 0.0, Bs2 = 0.0;
                if (!solve_for_W2(W2, As2, Bs2)) continue;
                const double As = std::sqrt(As2), Bs = std::sqrt(Bs2);
                const double a0 = 1.0 + As + W2;
                Biquad64 cand;
                cand.b0 = (g1 + Bs + g0 * W2) / a0;
                cand.b1 = (2.0 * (g0 * W2 - g1)) / a0;
                cand.b2 = (g1 - Bs + g0 * W2) / a0;
                cand.a1 = (2.0 * (W2 - 1.0)) / a0;
                cand.a2 = (1.0 - As + W2) / a0;
                if (!cand.is_stable()) continue;
                double err = 0.0;
                for (double tf : {0.25 * f_ref, 0.75 * f_ref, std::min(fc, 0.47 * d_fs), 0.42 * d_fs, 0.47 * d_fs}) {
                    if (tf < 10.0 || tf >= 0.49 * d_fs) continue;
                    const double want_db = 10.0 * std::log10(analog_mag2(band, tf));
                    const double d = cand.mag_db_at(tf, d_fs) - want_db;
                    err += d * d;
                }
                if (err < best_err) {
                    best_err = err; best_W2 = W2; best_As = As; best_Bs = Bs; found = true;
                }
            }
            if (found) {
                const double a0 = 1.0 + best_As + best_W2;
                f.sync_dd_coeffs(g1 + best_Bs + g0 * best_W2, 2.0 * (g0 * best_W2 - g1), g1 - best_Bs + g0 * best_W2,
                                 2.0 * (best_W2 - 1.0), 1.0 - best_As + best_W2, a0);
                return f;
            }
        }

        // 3. Low-Pass & High-Pass: Vicanek impulse-invariant poles + exact DC/fc/Nyquist magnitude match
        if ((band.type == PeqType::low_pass || band.type == PeqType::high_pass) && fc < 0.49 * d_fs) {
            if (band.type == PeqType::high_pass && fc <= 0.15 * d_fs) {
                return design_rbj_fallback(band, fs);
            }
            const double w0 = 2.0 * pi * fc / d_fs;
            const double r_pole = std::exp(-0.5 * w0 / q);
            f.a1 = (q >= 0.5)
                ? (-2.0 * r_pole * std::cos(w0 * std::sqrt(1.0 - 0.25 / (q * q))))
                : (-2.0 * r_pole * std::cosh(w0 * std::sqrt(0.25 / (q * q) - 1.0)));
            f.a2 = r_pole * r_pole;
            const double A0 = (1.0 + f.a1 + f.a2) * (1.0 + f.a1 + f.a2);
            const double A1 = (1.0 - f.a1 + f.a2) * (1.0 - f.a1 + f.a2);
            const std::complex<double> z1 = std::polar(1.0, -w0), z2 = std::polar(1.0, -2.0 * w0);
            const double D_w0 = std::norm(1.0 + f.a1 * z1 + f.a2 * z2);
            const double W0 = (band.type == PeqType::low_pass) ? std::sqrt(A0) : 0.0;
            const double W1 = std::sqrt(A1 * analog_mag2(band, nyq));
            const double S = 0.5 * (W0 + W1);
            f.b1 = 0.5 * (W0 - W1);
            const double target_N2 = D_w0 * analog_mag2(band, fc);
            const double re = S * std::cos(w0) + f.b1;
            const double D = std::sqrt(std::max(0.0, (target_N2 - re * re) / std::max(1e-18, std::sin(w0) * std::sin(w0))));
            f.b0 = 0.5 * (S + D);
            f.b2 = 0.5 * (S - D);
            f.sync_dd_coeffs(f.b0, f.b1, f.b2, f.a1, f.a2, 1.0);
            if (f.is_stable()) return f;
        }

        return design_rbj_fallback(band, fs);
    }

    Frame process(Frame x) noexcept {
        // Transposed Direct Form II (optimal FP64 dynamic range & numerical stability)
        const double yl = b0 * x.l + z1l;
        z1l = b1 * x.l - a1 * yl + z2l;
        z2l = b2 * x.l - a2 * yl;

        const double yr = b0 * x.r + z1r;
        z1r = b1 * x.r - a1 * yr + z2r;
        z2r = b2 * x.r - a2 * yr;
        return {yl, yr};
    }

    DdFrame process_dd(DdFrame x) noexcept {
        // 106-bit Double-Double Transposed Direct Form II (~-638 dB internal IIR state floor)
        const Dd yl = dd_ops::add(dd_ops::mul(b0_dd, x.l), z1l_dd);
        z1l_dd = dd_ops::add(dd_ops::sub(dd_ops::mul(b1_dd, x.l), dd_ops::mul(a1_dd, yl)), z2l_dd);
        z2l_dd = dd_ops::sub(dd_ops::mul(b2_dd, x.l), dd_ops::mul(a2_dd, yl));

        const Dd yr = dd_ops::add(dd_ops::mul(b0_dd, x.r), z1r_dd);
        z1r_dd = dd_ops::add(dd_ops::sub(dd_ops::mul(b1_dd, x.r), dd_ops::mul(a1_dd, yr)), z2r_dd);
        z2r_dd = dd_ops::sub(dd_ops::mul(b2_dd, x.r), dd_ops::mul(a2_dd, yr));
        return {yl, yr};
    }
};

// 64-bit FP64 ITU-R BS.1770-4 / EBU R128 K-Weighted Loudness Normalizer.
//   Mode 0 (Per-Track): applies constant peak-safe track gain (-18 .. +6 dB) with -1.0 dBFS ceiling.
//   Mode 1 (Always/Dynamic): measures stereo K-weighted loudness in real time with -55 LUFS silence gating.
class LoudnessNormalizer64 {
public:
    static void design_k_weighting_pair(unsigned fs, Biquad64& out_shelf, Biquad64& out_hp) {
        const double d_fs = double(std::max(fs, 8000u));
        {
            constexpr double db = 3.999843853973347;
            constexpr double f0 = 1681.974450955533;
            constexpr double Q = 0.7071752369554196;
            const double vh = std::pow(10.0, db / 20.0);
            const double vb = std::pow(vh, 0.4996667741545416);
            const double k = std::tan(std::numbers::pi * std::min(f0, 0.45 * d_fs) / d_fs);
            const double k2 = k * k;
            const double a0 = 1.0 + k / Q + k2;
            out_shelf = Biquad64{};
            out_shelf.b0 = (vh + vb * k / Q + k2) / a0;
            out_shelf.b1 = 2.0 * (k2 - vh) / a0;
            out_shelf.b2 = (vh - vb * k / Q + k2) / a0;
            out_shelf.a1 = 2.0 * (k2 - 1.0) / a0;
            out_shelf.a2 = (1.0 - k / Q + k2) / a0;
        }
        {
            constexpr double f0 = 38.13547087602444;
            constexpr double Q = 0.5003270373238773;
            const double k = std::tan(std::numbers::pi * std::min(f0, 0.45 * d_fs) / d_fs);
            const double k2 = k * k;
            const double a0 = 1.0 + k / Q + k2;
            out_hp = Biquad64{};
            out_hp.b0 = 1.0 / a0;
            out_hp.b1 = -2.0 / a0;
            out_hp.b2 = 1.0 / a0;
            out_hp.a1 = 2.0 * (k2 - 1.0) / a0;
            out_hp.a2 = (1.0 - k / Q + k2) / a0;
        }
    }

    void configure(unsigned fs, bool enabled, int mode, double target_lufs, double track_gain_db, bool reset_state) {
        const bool rate_changed = (fs != rate_);
        const bool turned_on = (enabled && !enabled_);
        const int next_mode = (mode == 1) ? 1 : 0;
        const bool mode_changed = (next_mode != mode_);
        enabled_ = enabled;
        mode_ = next_mode;
        target_lufs_ = std::clamp(target_lufs, -23.0, -10.0);
        track_gain_db_ = std::clamp(track_gain_db, -18.0, 6.0);
        track_gain_lin_ = std::pow(10.0, track_gain_db_ / 20.0);
        if (fs >= 8000 && rate_changed) {
            rate_ = fs;
            inv_fs_ = 1.0 / double(fs);
            design_k_weighting_pair(fs, k_shelf_, k_hp_);
            alpha_400ms_ = 1.0 - std::exp(-1.0 / (0.400 * double(fs)));
            alpha_init_down_ = 1.0 - std::exp(-1.0 / (0.220 * double(fs)));
            alpha_init_up_ = 1.0 - std::exp(-1.0 / (0.450 * double(fs)));
            alpha_steady_down_ = 1.0 - std::exp(-1.0 / (2.500 * double(fs)));
            alpha_steady_up_ = 1.0 - std::exp(-1.0 / (5.000 * double(fs)));
            peak_rel_coeff_ = std::exp(-1.0 / (0.250 * double(fs)));
            alpha_peak_att_ = 1.0 - std::exp(-1.0 / (0.004 * double(fs)));
            alpha_fast_down_ = 1.0 - std::exp(-1.0 / (0.080 * double(fs)));
            alpha_fast_up_ = 1.0 - std::exp(-1.0 / (0.250 * double(fs)));
            alpha_smooth_down_ = 1.0 - std::exp(-1.0 / (0.350 * double(fs)));
            alpha_smooth_up_ = 1.0 - std::exp(-1.0 / (0.600 * double(fs)));
            alpha_bypass_ramp_ = 1.0 - std::exp(-1.0 / (0.035 * double(fs)));
        }
        if (reset_state || rate_changed || turned_on || mode_changed) {
            const double prev_gain = gain_lin_;
            reset();
            if (!reset_state && !rate_changed) {
                gain_lin_ = prev_gain;
                last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
            } else if (enabled_ && mode_ == 0) {
                gain_lin_ = track_gain_lin_;
                desired_lin_ = track_gain_lin_;
                last_gain_db_ = track_gain_db_;
            }
        }
    }

    void reset() {
        k_shelf_.z1l = k_shelf_.z2l = k_shelf_.z1r = k_shelf_.z2r = 0.0;
        k_hp_.z1l = k_hp_.z2l = k_hp_.z1r = k_hp_.z2r = 0.0;
        short_pwr_ = 0.0;
        meas_pwr_ = 0.0;
        peak_env_ = 0.0;
        active_sec_ = 0.0;
        has_lock_ = false;
        desired_lin_ = 1.0;
        gain_lin_ = 1.0;
        last_gain_db_ = 0.0;
        last_lufs_ = -99.0;
    }

    bool active() const noexcept {
        return rate_ >= 8000 && (enabled_ || std::abs(gain_lin_ - 1.0) > 1e-4);
    }

    bool enabled() const noexcept { return enabled_; }
    double applied_gain_db() const noexcept { return last_gain_db_; }
    double measured_lufs() const noexcept { return last_lufs_; }

    void process_in_place(std::span<Frame> frames) noexcept {
        if (!active() || frames.empty()) return;
        constexpr double kGatePower = 3.707660e-6;
        constexpr double kPeakCeiling = 0.8912509381337456; // -1.0 dBFS
        constexpr double kMaxBoostDb = 6.0;
        constexpr double kMaxCutDb = -18.0;

        if (!enabled_) {
            for (auto& f : frames) {
                gain_lin_ += alpha_bypass_ramp_ * (1.0 - gain_lin_);
                f.l *= gain_lin_;
                f.r *= gain_lin_;
            }
            if (std::abs(gain_lin_ - 1.0) <= 1e-4) gain_lin_ = 1.0;
            last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
            return;
        }

        if (mode_ == 0) {
            for (auto& f : frames) {
                const double inst_peak = std::max(std::abs(f.l), std::abs(f.r));
                if (inst_peak > peak_env_) peak_env_ = inst_peak;
                else peak_env_ *= peak_rel_coeff_;

                double safe_target = track_gain_lin_;
                bool peak_limited = false;
                if (peak_env_ > 1e-6 && peak_env_ * safe_target > kPeakCeiling) {
                    safe_target = kPeakCeiling / peak_env_;
                    peak_limited = true;
                }
                const double a = peak_limited ? alpha_peak_att_ : alpha_bypass_ramp_;
                gain_lin_ += a * (safe_target - gain_lin_);
                f.l *= gain_lin_;
                f.r *= gain_lin_;
            }
            last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
            return;
        }

        for (auto& f : frames) {
            const Frame k = k_hp_.process(k_shelf_.process(f));
            const double p = k.l * k.l + k.r * k.r;
            short_pwr_ += alpha_400ms_ * (p - short_pwr_);

            if (short_pwr_ > kGatePower) {
                active_sec_ += inv_fs_;
                if (!has_lock_) {
                    meas_pwr_ = short_pwr_;
                    has_lock_ = true;
                } else {
                    const bool rising = (short_pwr_ > meas_pwr_);
                    const double a = (active_sec_ < 1.2)
                        ? (rising ? alpha_init_down_ : alpha_init_up_)
                        : (rising ? alpha_steady_down_ : alpha_steady_up_);
                    meas_pwr_ += a * (short_pwr_ - meas_pwr_);
                }
                const double lufs = -0.691 + 10.0 * std::log10(std::max(meas_pwr_, 1e-12));
                last_lufs_ = lufs;
                const double desired_db = std::clamp(target_lufs_ - lufs, kMaxCutDb, kMaxBoostDb);
                desired_lin_ = std::pow(10.0, desired_db / 20.0);
            }

            const double inst_peak = std::max(std::abs(f.l), std::abs(f.r));
            if (inst_peak > peak_env_) peak_env_ = inst_peak;
            else peak_env_ *= peak_rel_coeff_;

            double safe_target = desired_lin_;
            bool peak_limited = false;
            if (peak_env_ > 1e-6 && peak_env_ * safe_target > kPeakCeiling) {
                safe_target = kPeakCeiling / peak_env_;
                peak_limited = true;
            }

            const double alpha_g = (safe_target < gain_lin_)
                ? (peak_limited ? alpha_peak_att_ : ((active_sec_ < 1.2) ? alpha_fast_down_ : alpha_smooth_down_))
                : ((active_sec_ < 1.2) ? alpha_fast_up_ : alpha_smooth_up_);
            gain_lin_ += alpha_g * (safe_target - gain_lin_);

            f.l *= gain_lin_;
            f.r *= gain_lin_;
        }
        last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
    }

    void process_dd_in_place(std::span<DdFrame> frames) noexcept {
        if (!active() || frames.empty()) return;
        constexpr double kGatePower = 3.707660e-6;
        constexpr double kPeakCeiling = 0.8912509381337456; // -1.0 dBFS
        constexpr double kMaxBoostDb = 6.0;
        constexpr double kMaxCutDb = -18.0;

        if (!enabled_) {
            for (auto& f : frames) {
                gain_lin_ += alpha_bypass_ramp_ * (1.0 - gain_lin_);
                f.l = dd_ops::mul_d(f.l, gain_lin_);
                f.r = dd_ops::mul_d(f.r, gain_lin_);
            }
            if (std::abs(gain_lin_ - 1.0) <= 1e-4) gain_lin_ = 1.0;
            last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
            return;
        }

        if (mode_ == 0) {
            for (auto& f : frames) {
                const double inst_peak = std::max(std::abs(f.l.hi + f.l.lo), std::abs(f.r.hi + f.r.lo));
                if (inst_peak > peak_env_) peak_env_ = inst_peak;
                else peak_env_ *= peak_rel_coeff_;

                double safe_target = track_gain_lin_;
                bool peak_limited = false;
                if (peak_env_ > 1e-6 && peak_env_ * safe_target > kPeakCeiling) {
                    safe_target = kPeakCeiling / peak_env_;
                    peak_limited = true;
                }
                const double a = peak_limited ? alpha_peak_att_ : alpha_bypass_ramp_;
                gain_lin_ += a * (safe_target - gain_lin_);
                f.l = dd_ops::mul_d(f.l, gain_lin_);
                f.r = dd_ops::mul_d(f.r, gain_lin_);
            }
            last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
            return;
        }

        for (auto& f : frames) {
            const Frame f64{f.l.hi + f.l.lo, f.r.hi + f.r.lo};
            const Frame k = k_hp_.process(k_shelf_.process(f64));
            const double p = k.l * k.l + k.r * k.r;
            short_pwr_ += alpha_400ms_ * (p - short_pwr_);

            if (short_pwr_ > kGatePower) {
                active_sec_ += inv_fs_;
                if (!has_lock_) {
                    meas_pwr_ = short_pwr_;
                    has_lock_ = true;
                } else {
                    const bool rising = (short_pwr_ > meas_pwr_);
                    const double a = (active_sec_ < 1.2)
                        ? (rising ? alpha_init_down_ : alpha_init_up_)
                        : (rising ? alpha_steady_down_ : alpha_steady_up_);
                    meas_pwr_ += a * (short_pwr_ - meas_pwr_);
                }
                const double lufs = -0.691 + 10.0 * std::log10(std::max(meas_pwr_, 1e-12));
                last_lufs_ = lufs;
                const double desired_db = std::clamp(target_lufs_ - lufs, kMaxCutDb, kMaxBoostDb);
                desired_lin_ = std::pow(10.0, desired_db / 20.0);
            }

            const double inst_peak = std::max(std::abs(f64.l), std::abs(f64.r));
            if (inst_peak > peak_env_) peak_env_ = inst_peak;
            else peak_env_ *= peak_rel_coeff_;

            double safe_target = desired_lin_;
            bool peak_limited = false;
            if (peak_env_ > 1e-6 && peak_env_ * safe_target > kPeakCeiling) {
                safe_target = kPeakCeiling / peak_env_;
                peak_limited = true;
            }

            const double alpha_g = (safe_target < gain_lin_)
                ? (peak_limited ? alpha_peak_att_ : ((active_sec_ < 1.2) ? alpha_fast_down_ : alpha_smooth_down_))
                : ((active_sec_ < 1.2) ? alpha_fast_up_ : alpha_smooth_up_);
            gain_lin_ += alpha_g * (safe_target - gain_lin_);

            f.l = dd_ops::mul_d(f.l, gain_lin_);
            f.r = dd_ops::mul_d(f.r, gain_lin_);
        }
        last_gain_db_ = 20.0 * std::log10(std::max(gain_lin_, 1e-6));
    }

private:
    unsigned rate_ = 0;
    double inv_fs_ = 0.0;
    bool enabled_ = false;
    int mode_ = 0;
    double target_lufs_ = -16.0;
    double track_gain_db_ = 0.0;
    double track_gain_lin_ = 1.0;
    Biquad64 k_shelf_{};
    Biquad64 k_hp_{};
    double alpha_400ms_ = 0.0;
    double alpha_init_down_ = 0.0, alpha_init_up_ = 0.0;
    double alpha_steady_down_ = 0.0, alpha_steady_up_ = 0.0;
    double peak_rel_coeff_ = 0.0;
    double alpha_peak_att_ = 0.0;
    double alpha_fast_down_ = 0.0, alpha_fast_up_ = 0.0;
    double alpha_smooth_down_ = 0.0, alpha_smooth_up_ = 0.0;
    double alpha_bypass_ramp_ = 0.0;
    double short_pwr_ = 0.0;
    double meas_pwr_ = 0.0;
    double peak_env_ = 0.0;
    double active_sec_ = 0.0;
    bool has_lock_ = false;
    double desired_lin_ = 1.0;
    double gain_lin_ = 1.0;
    double last_gain_db_ = 0.0;
    double last_lufs_ = -99.0;
};

// Dual-mode 64-bit Crossfeed (Levels 0..10):
// - Mode 0 (BS2B Standard): exact complementary 1st-order Bauer/BS2B shelf crossfeed (zero mono coloration at all frequencies).
// - Mode 1 (Advanced ITD): 2-pole acoustic head-shadow low-pass + exact sub-sample fractional Interaural Time Delay
//   (180..315 us, 250 us at level 5) via 4-point cubic Hermite interpolation, with DC/bass mono energy preserved at 0.0 dB.
class Crossfeed64 {
public:
    Crossfeed64(int level, unsigned fs, int mode = 0)
        : level_(std::clamp(level, 0, 10)), mode_(mode == 1 ? 1 : 0) {
        if (level_ == 0 || fs < 8000) return;
        constexpr std::array<double, 11> fcut_bs2b = {
            0.0, 700.0, 700.0, 700.0, 700.0, 700.0, 750.0, 850.0, 950.0, 1100.0, 1300.0
        };
        constexpr std::array<double, 11> fcut_itd = {
            0.0, 650.0, 670.0, 690.0, 710.0, 730.0, 800.0, 900.0, 1020.0, 1180.0, 1380.0
        };
        constexpr std::array<double, 11> feed_tbl = {
            0.0, 9.5, 8.0, 6.7, 5.5, 4.5, 3.6, 2.8, 2.1, 1.5, 1.0
        };
        constexpr std::array<double, 11> itd_us_tbl = {
            0.0, 180.0, 200.0, 220.0, 235.0, 250.0, 265.0, 280.0, 295.0, 305.0, 315.0
        };
        const double fcut = (mode_ == 1 ? fcut_itd : fcut_bs2b)[static_cast<size_t>(level_)];
        const double feed_db = feed_tbl[static_cast<size_t>(level_)];
        const double a_feed = std::pow(10.0, feed_db / 20.0);
        g_cross_ = 1.0 / (a_feed + 1.0);
        x_pole_ = std::exp(-2.0 * std::numbers::pi * fcut / double(fs));
        b_lp_ = 1.0 - x_pole_;
        g_cross_dd_ = dd_ops::div({1.0, 0.0}, dd_ops::add({a_feed, 0.0}, {1.0, 0.0}));
        x_pole_dd_ = {x_pole_, 0.0};
        b_lp_dd_ = dd_ops::sub({1.0, 0.0}, x_pole_dd_);

        if (mode_ == 1) {
            const double delay_s = itd_us_tbl[static_cast<size_t>(level_)] * 1e-6 * double(fs);
            delay_int_ = static_cast<size_t>(std::floor(delay_s));
            delay_frac_ = delay_s - double(delay_int_);
            delay_frac_dd_ = {delay_frac_, 0.0};
            size_t ring_sz = 16;
            while (ring_sz < delay_int_ + 8) ring_sz <<= 1;
            delay_mask_ = ring_sz - 1;
            delay_l_.assign(ring_sz, 0.0);
            delay_r_.assign(ring_sz, 0.0);
            delay_l_dd_.assign(ring_sz, {0.0, 0.0});
            delay_r_dd_.assign(ring_sz, {0.0, 0.0});
            delay_pos_ = 0;
        }
    }

    bool active() const { return level_ > 0; }

    Frame process(Frame in) noexcept {
        if (level_ == 0) return in;
        lp_l_ = b_lp_ * in.l + x_pole_ * lp_l_;
        lp_r_ = b_lp_ * in.r + x_pole_ * lp_r_;
        if (mode_ == 0) {
            const double out_l = in.l + g_cross_ * (lp_r_ - lp_l_);
            const double out_r = in.r + g_cross_ * (lp_l_ - lp_r_);
            return {out_l, out_r};
        }
        // Mode 1: 2-pole head-shadow low-pass + fractional ITD delay
        lp2_l_ = b_lp_ * lp_l_ + x_pole_ * lp2_l_;
        lp2_r_ = b_lp_ * lp_r_ + x_pole_ * lp2_r_;
        delay_l_[delay_pos_] = lp2_l_;
        delay_r_[delay_pos_] = lp2_r_;
        const double del_l = read_hermite(delay_l_);
        const double del_r = read_hermite(delay_r_);
        delay_pos_ = (delay_pos_ + 1) & delay_mask_;
        const double out_l = in.l - g_cross_ * lp2_l_ + g_cross_ * del_r;
        const double out_r = in.r - g_cross_ * lp2_r_ + g_cross_ * del_l;
        return {out_l, out_r};
    }

    DdFrame process_dd(DdFrame in) noexcept {
        if (level_ == 0) return in;
        lp_l_dd_ = dd_ops::add(dd_ops::mul(b_lp_dd_, in.l), dd_ops::mul(x_pole_dd_, lp_l_dd_));
        lp_r_dd_ = dd_ops::add(dd_ops::mul(b_lp_dd_, in.r), dd_ops::mul(x_pole_dd_, lp_r_dd_));
        if (mode_ == 0) {
            const Dd out_l = dd_ops::add(in.l, dd_ops::mul(g_cross_dd_, dd_ops::sub(lp_r_dd_, lp_l_dd_)));
            const Dd out_r = dd_ops::add(in.r, dd_ops::mul(g_cross_dd_, dd_ops::sub(lp_l_dd_, lp_r_dd_)));
            return {out_l, out_r};
        }
        lp2_l_dd_ = dd_ops::add(dd_ops::mul(b_lp_dd_, lp_l_dd_), dd_ops::mul(x_pole_dd_, lp2_l_dd_));
        lp2_r_dd_ = dd_ops::add(dd_ops::mul(b_lp_dd_, lp_r_dd_), dd_ops::mul(x_pole_dd_, lp2_r_dd_));
        delay_l_dd_[delay_pos_] = lp2_l_dd_;
        delay_r_dd_[delay_pos_] = lp2_r_dd_;
        const Dd del_l = read_hermite_dd(delay_l_dd_);
        const Dd del_r = read_hermite_dd(delay_r_dd_);
        delay_pos_ = (delay_pos_ + 1) & delay_mask_;
        const Dd out_l = dd_ops::add(dd_ops::sub(in.l, dd_ops::mul(g_cross_dd_, lp2_l_dd_)), dd_ops::mul(g_cross_dd_, del_r));
        const Dd out_r = dd_ops::add(dd_ops::sub(in.r, dd_ops::mul(g_cross_dd_, lp2_r_dd_)), dd_ops::mul(g_cross_dd_, del_l));
        return {out_l, out_r};
    }
private:
    double read_hermite(const std::vector<double>& buf) const noexcept {
        // 4-point cubic Hermite interpolation at exact fractional delay (delay_int_ + delay_frac_)
        const size_t i0 = (delay_pos_ - delay_int_) & delay_mask_;
        const size_t im1 = (i0 + 1) & delay_mask_;
        const size_t i1 = (i0 - 1) & delay_mask_;
        const size_t i2 = (i0 - 2) & delay_mask_;
        const double y_m1 = buf[im1], y0 = buf[i0], y1 = buf[i1], y2 = buf[i2];
        const double t = delay_frac_;
        const double c0 = y0;
        const double c1 = 0.5 * (y1 - y_m1);
        const double c2 = y_m1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
        const double c3 = 0.5 * (y2 - y_m1) + 1.5 * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    Dd read_hermite_dd(const std::vector<Dd>& buf) const noexcept {
        const size_t i0 = (delay_pos_ - delay_int_) & delay_mask_;
        const size_t im1 = (i0 + 1) & delay_mask_;
        const size_t i1 = (i0 - 1) & delay_mask_;
        const size_t i2 = (i0 - 2) & delay_mask_;
        const Dd y_m1 = buf[im1], y0 = buf[i0], y1 = buf[i1], y2 = buf[i2];
        const Dd t = delay_frac_dd_;
        const Dd c0 = y0;
        const Dd c1 = dd_ops::mul_d(dd_ops::sub(y1, y_m1), 0.5);
        const Dd c2 = dd_ops::sub(dd_ops::add(dd_ops::sub(y_m1, dd_ops::mul_d(y0, 2.5)), dd_ops::mul_d(y1, 2.0)),
                                  dd_ops::mul_d(y2, 0.5));
        const Dd c3 = dd_ops::add(dd_ops::mul_d(dd_ops::sub(y2, y_m1), 0.5),
                                  dd_ops::mul_d(dd_ops::sub(y0, y1), 1.5));
        return dd_ops::add(dd_ops::mul(dd_ops::add(dd_ops::mul(dd_ops::add(dd_ops::mul(c3, t), c2), t), c1), t), c0);
    }

    int level_ = 0;
    int mode_ = 0;
    double g_cross_ = 0.0;
    double x_pole_ = 0.0;
    double b_lp_ = 1.0;
    double lp_l_ = 0.0, lp_r_ = 0.0;
    double lp2_l_ = 0.0, lp2_r_ = 0.0;
    std::vector<double> delay_l_, delay_r_;
    size_t delay_mask_ = 0, delay_pos_ = 0, delay_int_ = 0;
    double delay_frac_ = 0.0;
    Dd g_cross_dd_{0.0, 0.0}, x_pole_dd_{0.0, 0.0}, b_lp_dd_{1.0, 0.0};
    Dd lp_l_dd_{0.0, 0.0}, lp_r_dd_{0.0, 0.0}, lp2_l_dd_{0.0, 0.0}, lp2_r_dd_{0.0, 0.0};
    std::vector<Dd> delay_l_dd_, delay_r_dd_;
    Dd delay_frac_dd_{0.0, 0.0};
};

// 65-tap linear-phase FP64 inverse-sinc FIR compensating Zero-Order Hold (NOS DAC) treble roll-off:
// H(f) = (pi * f / fs) / sin(pi * f / fs) across 0 .. 0.4535*fs (+3.22 dB @ 20 kHz / 44.1 kHz,
// +2.66 dB @ 20 kHz / 48 kHz, +0.74 dB @ 20 kHz / 88.2 kHz), smoothly tapered near Nyquist.
class NosSincComp64 {
public:
    static constexpr size_t kTaps = 65;
    static constexpr size_t kHalf = kTaps / 2;

    explicit NosSincComp64(bool enabled, unsigned fs) : enabled_(enabled && fs >= 8000) {
        if (!enabled_) return;
        constexpr size_t N = 512;
        std::array<double, N / 2 + 1> mag{};
        for (size_t k = 0; k <= N / 2; ++k) {
            const double fn = double(k) / double(N); // 0 .. 0.5 (f / fs)
            if (k == 0) {
                mag[k] = 1.0;
            } else {
                // Exact analytical 1 / sinc(f / fs) all the way to Nyquist (pi/2 = +3.92 dB, smooth & pole-free)
                const double x = std::numbers::pi * fn;
                mag[k] = x / std::sin(x);
            }
        }
        // Analytical cosine-sum IDFT for symmetric zero-phase kernel + Kaiser window (beta=6.5)
        const auto i0 = [](double x) {
            double s = 1.0, t = 1.0;
            const double x2 = 0.25 * x * x;
            for (int m = 1; m <= 25; ++m) { t *= x2 / (double(m) * double(m)); s += t; }
            return s;
        };
        constexpr double beta = 6.5;
        const double inv_i0 = 1.0 / i0(beta);
        for (size_t i = 0; i < kTaps; ++i) {
            const int n = static_cast<int>(i) - static_cast<int>(kHalf);
            double acc = mag[0] + mag[N / 2] * ((n & 1) ? -1.0 : 1.0);
            for (size_t k = 1; k < N / 2; ++k) {
                acc += 2.0 * mag[k] * std::cos(2.0 * std::numbers::pi * double(k) * double(n) / double(N));
            }
            const double r = double(n) / double(kHalf);
            const double win = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) * inv_i0;
            taps_[i] = (acc / double(N)) * win;
        }
        Dd sum_dd{0.0, 0.0};
        for (size_t i = 0; i < kTaps; ++i) {
            taps_dd_[i] = {taps_[i], 0.0};
            sum_dd = dd_ops::add(sum_dd, taps_dd_[i]);
        }
        const Dd norm_dd = (sum_dd.hi > 0.0) ? dd_ops::div({1.0, 0.0}, sum_dd) : Dd{1.0, 0.0};
        for (size_t i = 0; i < kTaps; ++i) {
            taps_dd_[i] = dd_ops::mul(taps_dd_[i], norm_dd);
            taps_[i] = taps_dd_[i].hi + taps_dd_[i].lo;
        }
        hist_.fill({0.0, 0.0});
        hist_dd_.fill({{0.0, 0.0}, {0.0, 0.0}});
        pos_ = 0;
    }

    bool active() const { return enabled_; }

    Frame process(Frame in) noexcept {
        if (!enabled_) return in;
        hist_[pos_] = in;
        double acc_l = 0.0, acc_r = 0.0;
        size_t idx = pos_;
        for (size_t k = 0; k < kTaps; ++k) {
            const double c = taps_[k];
            acc_l += hist_[idx].l * c;
            acc_r += hist_[idx].r * c;
            idx = (idx == 0) ? (kTaps - 1) : (idx - 1);
        }
        pos_ = (pos_ + 1 == kTaps) ? 0 : (pos_ + 1);
        return {acc_l, acc_r};
    }

    DdFrame process_dd(DdFrame in) noexcept {
        if (!enabled_) return in;
        hist_dd_[pos_] = in;
        Dd acc_l{0.0, 0.0}, acc_r{0.0, 0.0};
        size_t idx = pos_;
        for (size_t k = 0; k < kTaps; ++k) {
            const Dd c = taps_dd_[k];
            acc_l = dd_ops::add(acc_l, dd_ops::mul(hist_dd_[idx].l, c));
            acc_r = dd_ops::add(acc_r, dd_ops::mul(hist_dd_[idx].r, c));
            idx = (idx == 0) ? (kTaps - 1) : (idx - 1);
        }
        pos_ = (pos_ + 1 == kTaps) ? 0 : (pos_ + 1);
        return {acc_l, acc_r};
    }

private:
    bool enabled_ = false;
    std::array<double, kTaps> taps_{};
    std::array<Frame, kTaps> hist_{};
    std::array<Dd, kTaps> taps_dd_{};
    std::array<DdFrame, kTaps> hist_dd_{};
    size_t pos_ = 0;
};

struct WavImpulse {
    unsigned sample_rate = 0;
    std::vector<double> left;
    std::vector<double> right;
};

inline uint16_t read_u16_le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (uint16_t(p[1]) << 8));
}
inline uint32_t read_u32_le(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

inline WavImpulse load_wav_impulse(const std::string& utf8_path) {
    const auto* u8begin = reinterpret_cast<const char8_t*>(utf8_path.data());
    const std::filesystem::path path(u8begin, u8begin + utf8_path.size());
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open convolution WAV file");
    f.seekg(0, std::ios::end);
    const auto sz = f.tellg();
    if (sz < 44 || sz > 64ll * 1024 * 1024)
        throw std::runtime_error("Convolution WAV file size out of range (max 64 MB)");
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    if (!f.read(reinterpret_cast<char*>(bytes.data()), sz))
        throw std::runtime_error("Failed to read convolution WAV file");

    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        throw std::runtime_error("Not a valid RIFF/WAVE file");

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
            if (fmt_tag == 0xFFFE && chunk_sz >= 40) {
                fmt_tag = read_u16_le(bytes.data() + body + 24);
            }
        } else if (std::memcmp(hdr, "data", 4) == 0) {
            data_ptr = bytes.data() + body;
            data_size = chunk_sz;
        }
        pos = body + chunk_sz + (chunk_sz & 1u);
    }

    if (!data_ptr || !data_size || (channels != 1 && channels != 2) || sample_rate < 8000 || sample_rate > 768000)
        throw std::runtime_error("Unsupported WAV format (requires mono/stereo PCM or IEEE float)");
    if (fmt_tag != 1 && fmt_tag != 3)
        throw std::runtime_error("Unsupported WAV encoding (use PCM or IEEE float)");
    const unsigned bytes_per_sample = bits / 8;
    if (!bytes_per_sample || block_align < bytes_per_sample * channels)
        throw std::runtime_error("Invalid WAV sample bit depth");

    const size_t total_frames = std::min<size_t>(data_size / block_align, 524288u);
    if (!total_frames) throw std::runtime_error("Empty WAV impulse response");

    const auto decode = [&](const uint8_t* p) -> double {
        if (fmt_tag == 3) {
            if (bits == 32) {
                float v = 0.f;
                std::memcpy(&v, p, 4);
                return std::isfinite(v) ? double(v) : 0.0;
            }
            if (bits == 64) {
                double v = 0.0;
                std::memcpy(&v, p, 8);
                return std::isfinite(v) ? v : 0.0;
            }
            throw std::runtime_error("Unsupported IEEE float bit depth");
        }
        if (bits == 16) {
            const int16_t v = static_cast<int16_t>(read_u16_le(p));
            return double(v) / 32768.0;
        }
        if (bits == 24) {
            int32_t v = int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16);
            if (v & 0x800000) v |= ~0xFFFFFF;
            return double(v) / 8388608.0;
        }
        if (bits == 32) {
            const int32_t v = static_cast<int32_t>(read_u32_le(p));
            return double(v) / 2147483648.0;
        }
        throw std::runtime_error("Unsupported PCM bit depth (use 16, 24, or 32-bit)");
    };

    WavImpulse ir;
    ir.sample_rate = sample_rate;
    ir.left.resize(total_frames);
    ir.right.resize(total_frames);
    for (size_t i = 0; i < total_frames; ++i) {
        const uint8_t* frame = data_ptr + i * block_align;
        const double l = decode(frame);
        const double r = channels == 2 ? decode(frame + bytes_per_sample) : l;
        ir.left[i] = l;
        ir.right[i] = r;
    }
    return ir;
}

inline std::vector<double> resample_ir_fp64(const std::vector<double>& src, unsigned src_rate, unsigned dst_rate) {
    if (src.empty() || src_rate == dst_rate) return src;
    const double ratio = double(dst_rate) / double(src_rate);
    const size_t dst_len = std::clamp<size_t>(static_cast<size_t>(std::llround(double(src.size()) * ratio)), 1u, 524288u);
    constexpr int half = 32;
    constexpr double beta = 12.0;
    const double inv_i0 = 1.0 / bessel_i0(beta);
    const double cutoff = std::min(1.0, ratio) * 0.96;
    // Scale amplitude by 1/ratio when upsampling so discrete-time convolution DC/passband gain is preserved.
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
            const double w = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - x * x))) * inv_i0;
            sum += src[static_cast<size_t>(k)] * sinc(cutoff * d) * w;
        }
        dst[j] = sum * scale;
    }
    return dst;
}

// Uniform Partitioned FFT Overlap-Save Stereo Convolver (64-bit FP64).
// Block size B = 512 (FFT length 1024): low latency (~11.6 ms @ 44.1 kHz), handles 262k+ tap IRs cleanly.
class WavConvolver64 {
public:
    static constexpr size_t B = 512;
    static constexpr size_t N = 2 * B;
    using Complex = FftPlan::Complex;

    WavConvolver64(const WavImpulse& raw_ir, unsigned target_rate, double gain_db)
        : fft_(N) {
        auto ir_l = resample_ir_fp64(raw_ir.left, raw_ir.sample_rate, target_rate);
        auto ir_r = resample_ir_fp64(raw_ir.right, raw_ir.sample_rate, target_rate);
        const double g = std::pow(10.0, gain_db / 20.0);
        for (auto& v : ir_l) v *= g;
        for (auto& v : ir_r) v *= g;

        taps_ = std::max(ir_l.size(), ir_r.size());
        partitions_ = std::max<size_t>(1, (taps_ + B - 1) / B);
        h_l_.resize(partitions_ * N);
        h_r_.resize(partitions_ * N);
        std::vector<Complex> tmp(N);
        for (size_t p = 0; p < partitions_; ++p) {
            std::fill(tmp.begin(), tmp.end(), Complex{0.0, 0.0});
            for (size_t i = 0; i < B; ++i) {
                const size_t idx = p * B + i;
                if (idx < ir_l.size()) tmp[i] = ir_l[idx];
            }
            fft_.apply(tmp, false);
            std::copy(tmp.begin(), tmp.end(), h_l_.begin() + p * N);

            std::fill(tmp.begin(), tmp.end(), Complex{0.0, 0.0});
            for (size_t i = 0; i < B; ++i) {
                const size_t idx = p * B + i;
                if (idx < ir_r.size()) tmp[i] = ir_r[idx];
            }
            fft_.apply(tmp, false);
            std::copy(tmp.begin(), tmp.end(), h_r_.begin() + p * N);
        }
        x_l_.assign(partitions_ * N, Complex{0.0, 0.0});
        x_r_.assign(partitions_ * N, Complex{0.0, 0.0});
        prev_in_.assign(B, Frame{0.0, 0.0});
        curr_in_.resize(B);
        accum_l_.resize(N);
        accum_r_.resize(N);
        out_ring_.assign(B, Frame{0.0, 0.0});
    }

    size_t taps() const { return taps_; }

    // 1:1 streaming processing (introduces exact B-sample = ~11.6 ms @ 44.1 kHz fixed delay,
    // preserving exact frame count per call so downstream pipelines stay sample-aligned).
    void process_in_place(std::span<Frame> frames) {
        for (auto& f : frames) {
            curr_in_[fill_] = f;
            f = out_ring_[fill_];
            if (++fill_ == B) {
                convolve_block();
                fill_ = 0;
            }
        }
    }

private:
    FftPlan fft_;
    size_t taps_ = 0, partitions_ = 1, cursor_ = 0, fill_ = 0;
    std::vector<Complex> h_l_, h_r_, x_l_, x_r_, accum_l_, accum_r_;
    std::vector<Frame> prev_in_, curr_in_, out_ring_;

    void convolve_block() {
        auto* xl = x_l_.data() + cursor_ * N;
        auto* xr = x_r_.data() + cursor_ * N;
        for (size_t i = 0; i < B; ++i) {
            accum_l_[i] = prev_in_[i].l;
            accum_l_[B + i] = curr_in_[i].l;
            accum_r_[i] = prev_in_[i].r;
            accum_r_[B + i] = curr_in_[i].r;
        }
        fft_.apply(accum_l_, false);
        fft_.apply(accum_r_, false);
        std::copy(accum_l_.begin(), accum_l_.end(), xl);
        std::copy(accum_r_.begin(), accum_r_.end(), xr);

        std::fill(accum_l_.begin(), accum_l_.end(), Complex{0.0, 0.0});
        std::fill(accum_r_.begin(), accum_r_.end(), Complex{0.0, 0.0});
        for (size_t p = 0; p < partitions_; ++p) {
            const size_t slot = (cursor_ + partitions_ - p) % partitions_;
            accumulate_complex(reinterpret_cast<double*>(accum_l_.data()),
                               reinterpret_cast<const double*>(h_l_.data() + p * N),
                               reinterpret_cast<const double*>(x_l_.data() + slot * N), N);
            accumulate_complex(reinterpret_cast<double*>(accum_r_.data()),
                               reinterpret_cast<const double*>(h_r_.data() + p * N),
                               reinterpret_cast<const double*>(x_r_.data() + slot * N), N);
        }
        fft_.apply(accum_l_, true);
        fft_.apply(accum_r_, true);
        for (size_t i = 0; i < B; ++i) {
            out_ring_[i] = {accum_l_[B + i].real(), accum_r_[B + i].real()};
        }
        prev_in_.swap(curr_in_);
        cursor_ = (cursor_ + 1) % partitions_;
    }
};

class PreDspInstance {
public:
    PreDspInstance(const PreDspConfig& cfg, unsigned fs, double volume_db = -3.0)
        : bypass_(cfg.is_bypass(volume_db)),
          peq_active_(cfg.has_active_peq() || cfg.has_active_loudness(volume_db)),
          peq_preamp_(cfg.has_active_peq() ? std::pow(10.0, cfg.peq_preamp_db / 20.0) : 1.0),
          crossfeed_(cfg.crossfeed_level, fs, cfg.crossfeed_mode),
          nos_comp_(cfg.nos_sinc_comp, fs) {
        if (cfg.has_active_peq()) {
            for (const auto& b : cfg.peq_bands) {
                if (!b.enabled) continue;
                if (b.type != PeqType::low_pass && b.type != PeqType::high_pass && std::abs(b.gain_db) < 1e-6)
                    continue;
                biquads_.push_back(Biquad64::design(b, fs));
            }
        }
        if (cfg.has_active_loudness(volume_db)) {
            const double f = cfg.loudness_factor(volume_db);
            const double bass = cfg.loudness_bass_db * f;
            const double treb = cfg.loudness_treble_db * f;
            if (bass > 0.01) biquads_.push_back(Biquad64::design({true, PeqType::low_shelf, 95.0, bass, 0.55}, fs));
            if (treb > 0.01) biquads_.push_back(Biquad64::design({true, PeqType::high_shelf, 9500.0, treb, 0.55}, fs));
        }
        if (cfg.has_active_conv()) {
            try {
                const auto ir = load_wav_impulse(cfg.conv_path);
                convolver_ = std::make_unique<WavConvolver64>(ir, fs, cfg.conv_gain_db);
                conv_taps_ = convolver_->taps();
            } catch (const std::exception& ex) {
                conv_error_ = ex.what();
            }
        }
        if (cfg.has_active_spatial()) {
            spatial_ = std::make_unique<aurallis::SpatialEngine64>(cfg.spatial, fs);
            spatial_before_peq_ = cfg.spatial.before_peq;
            if (!spatial_->active()) spatial_.reset();
        }
        const double bal = std::clamp(cfg.balance_db, -6.0, 6.0);
        // Never boost above 0 dB: attenuate opposite channel cleanly.
        gain_l_ = bal > 0.0 ? std::pow(10.0, -bal / 20.0) : 1.0;
        gain_r_ = bal < 0.0 ? std::pow(10.0, bal / 20.0) : 1.0;
        if (cfg.invert_polarity) {
            gain_l_ = -gain_l_;
            gain_r_ = -gain_r_;
        }
        if (!peq_active_ && !convolver_ && !spatial_ && !crossfeed_.active() && !nos_comp_.active() && gain_l_ == 1.0 && gain_r_ == 1.0)
            bypass_ = true;
    }

    bool bypass() const { return bypass_; }
    size_t conv_taps() const { return conv_taps_; }
    size_t latency_samples() const {
        size_t lat = convolver_ ? WavConvolver64::B : 0u;
        if (spatial_) lat += spatial_->latency_samples();
        return lat;
    }
    const std::string& conv_error() const { return conv_error_; }
    const std::string& spatial_note() const {
        static const std::string empty;
        return spatial_ ? spatial_->status_note() : empty;
    }

    void process(std::span<Frame> frames) {
        if (bypass_ || frames.empty()) return;
        const auto run_spatial = [&]() {
            if (!spatial_) return;
            static_assert(sizeof(Frame) == sizeof(aurallis::SpatialFrame));
            spatial_->process(std::span<aurallis::SpatialFrame>(
                reinterpret_cast<aurallis::SpatialFrame*>(frames.data()), frames.size()));
        };
        if (spatial_ && spatial_before_peq_) {
            run_spatial();
        }
        if (peq_active_) {
            for (auto& f : frames) {
                f.l *= peq_preamp_;
                f.r *= peq_preamp_;
                for (auto& bq : biquads_) f = bq.process(f);
            }
        }
        if (convolver_) {
            convolver_->process_in_place(frames);
        }
        if (spatial_ && !spatial_before_peq_) {
            run_spatial();
        }
        const bool do_xf = (!spatial_) && crossfeed_.active();
        const bool do_nos = nos_comp_.active();
        const bool do_bal = (gain_l_ != 1.0 || gain_r_ != 1.0);
        if (do_xf || do_nos || do_bal) {
            for (auto& f : frames) {
                if (do_xf) f = crossfeed_.process(f);
                if (do_nos) f = nos_comp_.process(f);
                if (do_bal) {
                    f.l *= gain_l_;
                    f.r *= gain_r_;
                }
            }
        }
    }

    // 106-bit Double-Double Pre-DSP processing (zero 53-bit truncation across PEQ, Loudness, Crossfeed, NOS-Sinc, Balance, Polarity)
    void process_dd(std::span<DdFrame> frames) {
        if (bypass_ || frames.empty()) return;
        const auto run_spatial_bridge = [&]() {
            if (!spatial_) return;
            dd_bridge_.resize(frames.size());
            for (size_t i = 0; i < frames.size(); ++i)
                dd_bridge_[i] = {frames[i].l.hi + frames[i].l.lo, frames[i].r.hi + frames[i].r.lo};
            static_assert(sizeof(Frame) == sizeof(aurallis::SpatialFrame));
            spatial_->process(std::span<aurallis::SpatialFrame>(
                reinterpret_cast<aurallis::SpatialFrame*>(dd_bridge_.data()), dd_bridge_.size()));
            for (size_t i = 0; i < frames.size(); ++i)
                frames[i] = {{dd_bridge_[i].l, 0.0}, {dd_bridge_[i].r, 0.0}};
        };
        if (spatial_ && spatial_before_peq_) {
            run_spatial_bridge();
        }
        if (peq_active_) {
            for (auto& f : frames) {
                if (peq_preamp_ != 1.0) {
                    f.l = dd_ops::mul_d(f.l, peq_preamp_);
                    f.r = dd_ops::mul_d(f.r, peq_preamp_);
                }
                for (auto& bq : biquads_) f = bq.process_dd(f);
            }
        }
        if (convolver_) {
            dd_bridge_.resize(frames.size());
            for (size_t i = 0; i < frames.size(); ++i)
                dd_bridge_[i] = {frames[i].l.hi + frames[i].l.lo, frames[i].r.hi + frames[i].r.lo};
            convolver_->process_in_place(dd_bridge_);
            for (size_t i = 0; i < frames.size(); ++i)
                frames[i] = {{dd_bridge_[i].l, 0.0}, {dd_bridge_[i].r, 0.0}};
        }
        if (spatial_ && !spatial_before_peq_) {
            run_spatial_bridge();
        }
        const bool do_xf = (!spatial_) && crossfeed_.active();
        const bool do_nos = nos_comp_.active();
        const bool do_bal = (gain_l_ != 1.0 || gain_r_ != 1.0);
        if (do_xf || do_nos || do_bal) {
            for (auto& f : frames) {
                if (do_xf) f = crossfeed_.process_dd(f);
                if (do_nos) f = nos_comp_.process_dd(f);
                if (do_bal) {
                    f.l = dd_ops::mul_d(f.l, gain_l_);
                    f.r = dd_ops::mul_d(f.r, gain_r_);
                }
            }
        }
    }

private:
    bool bypass_ = true;
    bool peq_active_ = false;
    double peq_preamp_ = 1.0;
    std::vector<Biquad64> biquads_;
    std::unique_ptr<WavConvolver64> convolver_;
    size_t conv_taps_ = 0;
    std::string conv_error_;
    std::unique_ptr<aurallis::SpatialEngine64> spatial_;
    bool spatial_before_peq_ = true;
    Crossfeed64 crossfeed_;
    NosSincComp64 nos_comp_;
    double gain_l_ = 1.0, gain_r_ = 1.0;
    std::vector<Frame> dd_bridge_;
};

} // namespace detail

// Full 64-bit FP64 Pre-DSP pipeline with:
// - Seamless latency-primed cosine crossfade on live parameter updates (zero click/gap when BRIR/STFT rebuilds)
// - Crisp click-free brief mute dip (~105 ms) on Spatial Audio ON <-> OFF transitions so A/B changes are unmistakable
class PreDspProcessor {
public:
    void configure(const PreDspConfig& cfg, unsigned sample_rate, bool smooth_transition, double volume_db = -3.0) {
        const bool prev_spatial = cfg_.has_active_spatial();
        const bool next_spatial = cfg.has_active_spatial();
        const auto prev_preset = cfg_.spatial.preset;
        const auto next_preset = cfg.spatial.preset;
        const bool preset_switched = (prev_spatial && next_spatial &&
                                      next_preset != aurallis::SpatialPreset::custom &&
                                      prev_preset != next_preset);
        cfg_ = cfg;
        rate_ = sample_rate;
        volume_db_ = volume_db;
        if (!rate_) return;
        loudness_norm_.configure(rate_, cfg_.loudness_norm_enabled, cfg_.loudness_norm_mode,
                                 cfg_.loudness_norm_target_lufs, cfg_.loudness_norm_track_gain_db, !smooth_transition);
        auto next = std::make_unique<detail::PreDspInstance>(cfg_, rate_, volume_db_);
        if (!next->conv_error().empty())
            std::cout << "Convolution WAV skipped: " << next->conv_error() << "\n";
        if (!next->spatial_note().empty())
            std::cout << "Spatial BRIR fallback to built-in model: " << next->spatial_note() << "\n";
        if (smooth_transition && active_) {
            outgoing_ = std::move(active_);
            active_ = std::move(next);
            const size_t prime_need = active_->latency_samples() + 64u;
            if (prev_spatial != next_spatial || preset_switched) {
                // Spatial ON <-> OFF or Preset A <-> Preset B: explicit brief silence dip for clear A/B feedback
                // Fade out old (15 ms) -> crisp silence while priming new (max 75 ms or latency) -> fade in new (18 ms)
                transition_mode_ = TransitionMode::mute_dip;
                fade_out_len_ = std::max<size_t>(64, static_cast<size_t>(std::llround(0.015 * double(rate_))));
                const size_t min_silence = static_cast<size_t>(std::llround(0.075 * double(rate_)));
                const size_t need_before_fadein = (prime_need > fade_out_len_) ? (prime_need - fade_out_len_) : 0u;
                mute_hold_len_ = std::max(min_silence, need_before_fadein);
                fade_in_len_ = std::max<size_t>(64, static_cast<size_t>(std::llround(0.018 * double(rate_))));
                trans_pos_ = 0;
            } else {
                // Seamless parameter/preset morph: wait for new pipeline latency to prime while outputting old,
                // then smoothly crossfade (35 ms for Spatial updates, 12 ms for PEQ/Loudness/Crossfeed)
                transition_mode_ = TransitionMode::crossfade;
                prime_wait_len_ = next_spatial ? prime_need : 0u;
                const double xfade_sec = next_spatial ? 0.035 : 0.012;
                xfade_len_ = std::max<size_t>(64, static_cast<size_t>(std::llround(xfade_sec * double(rate_))));
                trans_pos_ = 0;
            }
        } else {
            outgoing_.reset();
            active_ = std::move(next);
            transition_mode_ = TransitionMode::none;
            trans_pos_ = 0;
        }
    }

    void update_volume(double volume_db) {
        if (std::abs(volume_db - volume_db_) < 0.02) return;
        volume_db_ = volume_db;
        if (cfg_.loudness_enabled && rate_)
            configure(cfg_, rate_, true, volume_db_);
    }

    void reset_for_rate(unsigned sample_rate) {
        if (rate_ == sample_rate && active_) return;
        configure(cfg_, sample_rate, false, volume_db_);
    }

    bool bypass() const {
        return (!active_ || active_->bypass()) && transition_mode_ == TransitionMode::none && !loudness_norm_.active();
    }
    bool is_dd106() const noexcept { return cfg_.dsp_precision == Precision::dd106; }

    std::string summary() const { return cfg_.summary(volume_db_); }
    size_t conv_taps() const { return active_ ? active_->conv_taps() : 0; }
    double loudness_norm_gain_db() const noexcept { return loudness_norm_.applied_gain_db(); }
    double loudness_norm_lufs() const noexcept { return loudness_norm_.measured_lufs(); }
    bool loudness_norm_active() const noexcept { return loudness_norm_.enabled(); }

    void configure_loudness_norm_only(bool enabled, int mode, double target_lufs, double track_gain_db, bool reset_state) {
        cfg_.loudness_norm_enabled = enabled;
        cfg_.loudness_norm_mode = mode;
        cfg_.loudness_norm_target_lufs = target_lufs;
        cfg_.loudness_norm_track_gain_db = track_gain_db;
        if (rate_) {
            loudness_norm_.configure(rate_, enabled, mode, target_lufs, track_gain_db, reset_state);
        }
    }

    // Full 106-bit Double-Double Pre-DSP pipeline returning DdFrame directly (zero intermediate 53-bit rounding).
    std::span<const DdFrame> process_dd(std::span<const Frame> input) {
        buf_dd_new_.resize(input.size());
        for (size_t i = 0; i < input.size(); ++i)
            buf_dd_new_[i] = {{input[i].l, 0.0}, {input[i].r, 0.0}};
        if (input.empty() || bypass()) return buf_dd_new_;
        if (loudness_norm_.active()) {
            loudness_norm_.process_dd_in_place(buf_dd_new_);
        }
        if ((transition_mode_ == TransitionMode::crossfade || transition_mode_ == TransitionMode::mute_dip) && outgoing_) {
            buf_dd_old_.assign(buf_dd_new_.begin(), buf_dd_new_.end());
        }
        if (active_) active_->process_dd(buf_dd_new_);

        if (transition_mode_ == TransitionMode::crossfade && outgoing_) {
            outgoing_->process_dd(buf_dd_old_);
            const size_t total = prime_wait_len_ + xfade_len_;
            for (size_t i = 0; i < buf_dd_new_.size(); ++i) {
                if (trans_pos_ < prime_wait_len_) {
                    buf_dd_new_[i] = buf_dd_old_[i];
                    ++trans_pos_;
                } else if (trans_pos_ < total) {
                    const size_t p = trans_pos_ - prime_wait_len_;
                    const double w = 0.5 * (1.0 - std::cos(std::numbers::pi * double(p + 1) / double(xfade_len_)));
                    const double inv = 1.0 - w;
                    buf_dd_new_[i] = {
                        dd_ops::add(dd_ops::mul_d(buf_dd_old_[i].l, inv), dd_ops::mul_d(buf_dd_new_[i].l, w)),
                        dd_ops::add(dd_ops::mul_d(buf_dd_old_[i].r, inv), dd_ops::mul_d(buf_dd_new_[i].r, w))
                    };
                    ++trans_pos_;
                }
            }
            if (trans_pos_ >= total) {
                outgoing_.reset();
                transition_mode_ = TransitionMode::none;
                trans_pos_ = 0;
            }
        } else if (transition_mode_ == TransitionMode::mute_dip && outgoing_) {
            outgoing_->process_dd(buf_dd_old_);
            const size_t t_mute_end = fade_out_len_ + mute_hold_len_;
            const size_t total = t_mute_end + fade_in_len_;
            for (size_t i = 0; i < buf_dd_new_.size(); ++i) {
                if (trans_pos_ < fade_out_len_) {
                    const double g = 0.5 * (1.0 + std::cos(std::numbers::pi * double(trans_pos_ + 1) / double(fade_out_len_)));
                    buf_dd_new_[i] = {dd_ops::mul_d(buf_dd_old_[i].l, g), dd_ops::mul_d(buf_dd_old_[i].r, g)};
                    ++trans_pos_;
                } else if (trans_pos_ < t_mute_end) {
                    buf_dd_new_[i] = {{0.0, 0.0}, {0.0, 0.0}};
                    ++trans_pos_;
                } else if (trans_pos_ < total) {
                    const size_t p = trans_pos_ - t_mute_end;
                    const double g = 0.5 * (1.0 - std::cos(std::numbers::pi * double(p + 1) / double(fade_in_len_)));
                    buf_dd_new_[i] = {dd_ops::mul_d(buf_dd_new_[i].l, g), dd_ops::mul_d(buf_dd_new_[i].r, g)};
                    ++trans_pos_;
                }
            }
            if (trans_pos_ >= total) {
                outgoing_.reset();
                transition_mode_ = TransitionMode::none;
                trans_pos_ = 0;
            }
        }
        return buf_dd_new_;
    }

    std::span<const Frame> process(std::span<const Frame> input) {
        if (input.empty()) return input;
        if (bypass()) return input;
        if (cfg_.dsp_precision == Precision::dd106) {
            const auto dd = process_dd(input);
            buf_new_.resize(dd.size());
            for (size_t i = 0; i < dd.size(); ++i)
                buf_new_[i] = {dd[i].l.hi + dd[i].l.lo, dd[i].r.hi + dd[i].r.lo};
            return buf_new_;
        }
        buf_new_.assign(input.begin(), input.end());
        if (loudness_norm_.active()) {
            loudness_norm_.process_in_place(buf_new_);
        }
        if ((transition_mode_ == TransitionMode::crossfade || transition_mode_ == TransitionMode::mute_dip) && outgoing_) {
            buf_old_.assign(buf_new_.begin(), buf_new_.end());
        }
        if (active_) active_->process(buf_new_);

        if (transition_mode_ == TransitionMode::crossfade && outgoing_) {
            outgoing_->process(buf_old_);
            const size_t total = prime_wait_len_ + xfade_len_;
            for (size_t i = 0; i < buf_new_.size(); ++i) {
                if (trans_pos_ < prime_wait_len_) {
                    // Hold old output while new STFT/BRIR pipeline primes with live audio
                    buf_new_[i] = buf_old_[i];
                    ++trans_pos_;
                } else if (trans_pos_ < total) {
                    const size_t p = trans_pos_ - prime_wait_len_;
                    const double w = 0.5 * (1.0 - std::cos(std::numbers::pi * double(p + 1) / double(xfade_len_)));
                    const double inv = 1.0 - w;
                    buf_new_[i] = {
                        buf_old_[i].l * inv + buf_new_[i].l * w,
                        buf_old_[i].r * inv + buf_new_[i].r * w
                    };
                    ++trans_pos_;
                }
            }
            if (trans_pos_ >= total) {
                outgoing_.reset();
                transition_mode_ = TransitionMode::none;
                trans_pos_ = 0;
            }
        } else if (transition_mode_ == TransitionMode::mute_dip && outgoing_) {
            outgoing_->process(buf_old_);
            const size_t t_mute_end = fade_out_len_ + mute_hold_len_;
            const size_t total = t_mute_end + fade_in_len_;
            for (size_t i = 0; i < buf_new_.size(); ++i) {
                if (trans_pos_ < fade_out_len_) {
                    const double g = 0.5 * (1.0 + std::cos(std::numbers::pi * double(trans_pos_ + 1) / double(fade_out_len_)));
                    buf_new_[i] = {buf_old_[i].l * g, buf_old_[i].r * g};
                    ++trans_pos_;
                } else if (trans_pos_ < t_mute_end) {
                    buf_new_[i] = {0.0, 0.0};
                    ++trans_pos_;
                } else if (trans_pos_ < total) {
                    const size_t p = trans_pos_ - t_mute_end;
                    const double g = 0.5 * (1.0 - std::cos(std::numbers::pi * double(p + 1) / double(fade_in_len_)));
                    buf_new_[i] = {buf_new_[i].l * g, buf_new_[i].r * g};
                    ++trans_pos_;
                }
            }
            if (trans_pos_ >= total) {
                outgoing_.reset();
                transition_mode_ = TransitionMode::none;
                trans_pos_ = 0;
            }
        }
        return buf_new_;
    }

private:
    enum class TransitionMode { none, crossfade, mute_dip };
    PreDspConfig cfg_;
    unsigned rate_ = 0;
    double volume_db_ = -3.0;
    detail::LoudnessNormalizer64 loudness_norm_;
    std::unique_ptr<detail::PreDspInstance> active_, outgoing_;
    TransitionMode transition_mode_ = TransitionMode::none;
    size_t trans_pos_ = 0;
    size_t prime_wait_len_ = 0, xfade_len_ = 0;
    size_t fade_out_len_ = 0, mute_hold_len_ = 0, fade_in_len_ = 0;
    std::vector<Frame> buf_new_, buf_old_;
    std::vector<DdFrame> buf_dd_new_, buf_dd_old_;
};

} // namespace dsd
