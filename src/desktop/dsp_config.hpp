#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "theme.hpp"

namespace aurallis {

struct PeqBand {
    bool enabled = false;
    std::string type = "PK"; // PK | LSC | HSC | LP | HP
    double freq_hz = 1000.0;
    double gain_db = 0.0;
    double q = 1.41;

    void Normalize(double default_freq) {
        if (type != "PK" && type != "LSC" && type != "HSC" && type != "LP" && type != "HP") type = "PK";
        if (!std::isfinite(freq_hz) || freq_hz < 10.0 || freq_hz > 24000.0) freq_hz = default_freq;
        if (!std::isfinite(gain_db)) gain_db = 0.0;
        gain_db = std::round(std::clamp(gain_db, -24.0, 24.0) * 10.0) / 10.0;
        if (!std::isfinite(q)) q = 1.41;
        q = std::round(std::clamp(q, 0.1, 20.0) * 100.0) / 100.0;
    }

    static double MagnitudeDb(const PeqBand& band, double w, double fs) {
        constexpr double kPi = 3.14159265358979323846;
        double fc = std::clamp(band.freq_hz, 10.0, 0.48 * fs);
        double qv = std::clamp(band.q, 0.1, 20.0);
        double w0 = 2.0 * kPi * fc / fs;
        double cosW0 = std::cos(w0);
        double sinW0 = std::sin(w0);
        double alpha = sinW0 / (2.0 * qv);
        double a = std::pow(10.0, band.gain_db / 40.0);

        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
        if (band.type == "PK") {
            if (std::fabs(band.gain_db) < 1e-6) return 0.0;
            b0 = 1.0 + alpha * a;
            b1 = -2.0 * cosW0;
            b2 = 1.0 - alpha * a;
            a0 = 1.0 + alpha / a;
            a1 = -2.0 * cosW0;
            a2 = 1.0 - alpha / a;
        } else if (band.type == "LSC") {
            if (std::fabs(band.gain_db) < 1e-6) return 0.0;
            double s = 2.0 * std::sqrt(a) * alpha;
            b0 = a * ((a + 1.0) - (a - 1.0) * cosW0 + s);
            b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosW0);
            b2 = a * ((a + 1.0) - (a - 1.0) * cosW0 - s);
            a0 = (a + 1.0) + (a - 1.0) * cosW0 + s;
            a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosW0);
            a2 = (a + 1.0) + (a - 1.0) * cosW0 - s;
        } else if (band.type == "HSC") {
            if (std::fabs(band.gain_db) < 1e-6) return 0.0;
            double s = 2.0 * std::sqrt(a) * alpha;
            b0 = a * ((a + 1.0) + (a - 1.0) * cosW0 + s);
            b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosW0);
            b2 = a * ((a + 1.0) + (a - 1.0) * cosW0 - s);
            a0 = (a + 1.0) - (a - 1.0) * cosW0 + s;
            a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosW0);
            a2 = (a + 1.0) - (a - 1.0) * cosW0 - s;
        } else if (band.type == "LP") {
            b0 = 0.5 * (1.0 - cosW0);
            b1 = 1.0 - cosW0;
            b2 = 0.5 * (1.0 - cosW0);
            a0 = 1.0 + alpha;
            a1 = -2.0 * cosW0;
            a2 = 1.0 - alpha;
        } else if (band.type == "HP") {
            b0 = 0.5 * (1.0 + cosW0);
            b1 = -(1.0 + cosW0);
            b2 = 0.5 * (1.0 + cosW0);
            a0 = 1.0 + alpha;
            a1 = -2.0 * cosW0;
            a2 = 1.0 - alpha;
        }

        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
        double c1 = std::cos(w), s1 = std::sin(w);
        double c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
        double numR = b0 + b1 * c1 + b2 * c2;
        double numI = -b1 * s1 - b2 * s2;
        double denR = 1.0 + a1 * c1 + a2 * c2;
        double denI = -a1 * s1 - a2 * s2;
        double mag2 = (numR * numR + numI * numI) / std::max(1e-24, denR * denR + denI * denI);
        return 10.0 * std::log10(std::max(1e-24, mag2));
    }
};

struct PeqPresetSlot {
    static constexpr int kBandCount = 12;
    static constexpr std::array<double, 12> kDefaultFreqs = {
        32.0, 64.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 12000.0, 16000.0, 20000.0
    };

    std::string name = "Preset 1";
    double preamp_db = 0.0;
    std::array<PeqBand, 12> bands{};

    void Reset(int slot_index) {
        name = "Preset " + std::to_string(slot_index + 1);
        preamp_db = 0.0;
        for (int i = 0; i < kBandCount; ++i) {
            bands[static_cast<size_t>(i)] = PeqBand{
                false,
                (i == 0 ? "LSC" : (i == kBandCount - 1 ? "HSC" : "PK")),
                kDefaultFreqs[static_cast<size_t>(i)],
                0.0,
                (i == 0 || i == kBandCount - 1) ? 0.71 : 1.41
            };
        }
    }

    void Normalize(int slot_index) {
        if (name.empty()) name = "Preset " + std::to_string(slot_index + 1);
        if (!std::isfinite(preamp_db)) preamp_db = 0.0;
        preamp_db = std::round(std::clamp(preamp_db, -24.0, 12.0) * 10.0) / 10.0;
        for (int i = 0; i < kBandCount; ++i) {
            bands[static_cast<size_t>(i)].Normalize(kDefaultFreqs[static_cast<size_t>(i)]);
        }
    }

    double ComputeRecommendedPreampDb() const {
        constexpr double fs = 96000.0;
        constexpr double kPi = 3.14159265358979323846;
        double max_gain = 0.0;
        for (int k = 0; k <= 240; ++k) {
            double freq = 20.0 * std::pow(1000.0, k / 240.0);
            double w = 2.0 * kPi * freq / fs;
            double sum = 0.0;
            for (const auto& b : bands) {
                if (b.enabled) sum += PeqBand::MagnitudeDb(b, w, fs);
            }
            if (sum > max_gain) max_gain = sum;
        }
        if (max_gain <= 0.05) return 0.0;
        return std::clamp(-std::ceil(max_gain * 10.0) / 10.0, -24.0, 0.0);
    }

    void EvaluateCurve(const std::vector<double>& freqs_hz, std::vector<double>& total_db,
                       std::vector<double>& sel_db, int selected_band) const {
        constexpr double fs = 96000.0;
        constexpr double kPi = 3.14159265358979323846;
        total_db.resize(freqs_hz.size());
        sel_db.resize(freqs_hz.size());
        for (size_t k = 0; k < freqs_hz.size(); ++k) {
            double w = 2.0 * kPi * freqs_hz[k] / fs;
            double sum = 0.0, sel = 0.0;
            for (int i = 0; i < kBandCount; ++i) {
                const auto& b = bands[static_cast<size_t>(i)];
                if (!b.enabled) continue;
                double m = PeqBand::MagnitudeDb(b, w, fs);
                sum += m;
                if (i == selected_band) sel = m;
            }
            total_db[k] = sum;
            sel_db[k] = sel;
        }
    }
};

struct PreDspSettings {
    static constexpr int kSlotCount = 10;

    bool peq_enabled = false;
    int active_peq_slot = 0;
    std::array<PeqPresetSlot, kSlotCount> peq_slots{};

    bool conv_enabled = false;
    std::string conv_path;
    double conv_gain_db = 0.0;

    int crossfeed_level = 0;      // 0..10
    int crossfeed_mode = 0;       // 0=BS2B Standard, 1=Advanced ITD
    bool nos_sinc_comp = false;
    double balance_db = 0.0;      // -6..+6
    bool invert_polarity = false;

    bool loudness_enabled = false;
    double loudness_bass_db = 6.0;    // 0..10
    double loudness_treble_db = 4.0;  // 0..10
    double loudness_vol_ref_db = -5.0;// -60..0

    // ITU-R BS.1770-4 / EBU R128 K-Weighted Loudness Normalization
    bool loudness_norm_enabled = false;
    int loudness_norm_mode = 0;            // 0 = Per-Track (Player only), 1 = Always (Dynamic real-time)
    double loudness_norm_target_lufs = -16.0; // -23..-10 LUFS

    // Selectable Pre-DSP precision: 64 = FP64 (Standard), 106 = 106-bit Double-Double (Ultra)
    int dsp_precision = 64;

    // Aurallis Spatial Engine v2
    bool spatial_enabled = false;
    std::string spatial_preset = "room"; // off|room|immersive|studio|vocal|hall|custom
    std::string spatial_hrtf = "kemar";  // ku100|kemar|warm|external
    std::string spatial_brir_path;
    double spatial_angle_deg = 32.0;  // 15..55
    double spatial_room = 48.0;       // 0..100
    double spatial_pinna_fit = 0.0;   // -50..+50
    double spatial_ambience = 48.0;   // 0..100
    double spatial_depth = 55.0;      // 0..100
    double spatial_mix = 100.0;       // 0..100
    bool spatial_before_peq = true;

    PreDspSettings() {
        for (int i = 0; i < kSlotCount; ++i) peq_slots[static_cast<size_t>(i)].Reset(i);
    }

    PeqPresetSlot& ActiveSlot() {
        active_peq_slot = std::clamp(active_peq_slot, 0, kSlotCount - 1);
        return peq_slots[static_cast<size_t>(active_peq_slot)];
    }
    const PeqPresetSlot& ActiveSlot() const {
        int idx = std::clamp(active_peq_slot, 0, kSlotCount - 1);
        return peq_slots[static_cast<size_t>(idx)];
    }

    bool HasActiveSpatial() const {
        return spatial_enabled && spatial_preset != "off" && spatial_mix > 0.05;
    }

    bool HasActivePeq() const {
        if (!peq_enabled) return false;
        const auto& sl = ActiveSlot();
        if (std::fabs(sl.preamp_db) > 1e-6) return true;
        for (const auto& b : sl.bands) {
            if (!b.enabled) continue;
            if (b.type == "LP" || b.type == "HP" || std::fabs(b.gain_db) > 1e-6) return true;
        }
        return false;
    }

    double ComputeLoudnessFactor(double volume_db) const {
        if (!loudness_enabled) return 0.0;
        double drop = loudness_vol_ref_db - volume_db;
        if (drop <= 0.0) return 0.0;
        return std::clamp(drop / 20.0, 0.0, 1.0);
    }

    void ApplySpatialPreset(const std::string& key) {
        if (key == "off") {
            spatial_enabled = false; spatial_preset = "off";
        } else if (key == "studio") {
            spatial_enabled = true; spatial_preset = "studio"; spatial_hrtf = "ku100";
            spatial_angle_deg = 28.0; spatial_room = 24.0; spatial_pinna_fit = 0.0;
            spatial_ambience = 24.0; spatial_depth = 35.0; spatial_mix = 100.0;
        } else if (key == "room") {
            spatial_enabled = true; spatial_preset = "room"; spatial_hrtf = "kemar";
            spatial_angle_deg = 32.0; spatial_room = 48.0; spatial_pinna_fit = 0.0;
            spatial_ambience = 48.0; spatial_depth = 55.0; spatial_mix = 100.0;
        } else if (key == "vocal") {
            spatial_enabled = true; spatial_preset = "vocal"; spatial_hrtf = "warm";
            spatial_angle_deg = 24.0; spatial_room = 28.0; spatial_pinna_fit = 10.0;
            spatial_ambience = 30.0; spatial_depth = 32.0; spatial_mix = 95.0;
        } else if (key == "hall") {
            spatial_enabled = true; spatial_preset = "hall"; spatial_hrtf = "kemar";
            spatial_angle_deg = 38.0; spatial_room = 76.0; spatial_pinna_fit = 0.0;
            spatial_ambience = 72.0; spatial_depth = 78.0; spatial_mix = 100.0;
        } else if (key == "immersive") {
            spatial_enabled = true; spatial_preset = "immersive"; spatial_hrtf = "kemar";
            spatial_angle_deg = 38.0; spatial_room = 38.0; spatial_pinna_fit = 6.0;
            spatial_ambience = 88.0; spatial_depth = 58.0; spatial_mix = 100.0;
        } else {
            spatial_enabled = true; spatial_preset = "custom";
            if (spatial_mix < 1.0) spatial_mix = 100.0;
        }
        Normalize();
    }

    void Normalize() {
        active_peq_slot = std::clamp(active_peq_slot, 0, kSlotCount - 1);
        for (int i = 0; i < kSlotCount; ++i) peq_slots[static_cast<size_t>(i)].Normalize(i);
        conv_gain_db = std::round(std::clamp(conv_gain_db, -24.0, 12.0) * 10.0) / 10.0;
        crossfeed_level = std::clamp(crossfeed_level, 0, 10);
        crossfeed_mode = (crossfeed_mode == 1) ? 1 : 0;
        balance_db = std::round(std::clamp(balance_db, -6.0, 6.0) * 10.0) / 10.0;
        loudness_bass_db = std::round(std::clamp(loudness_bass_db, 0.0, 10.0) * 10.0) / 10.0;
        loudness_treble_db = std::round(std::clamp(loudness_treble_db, 0.0, 10.0) * 10.0) / 10.0;
        loudness_vol_ref_db = std::round(std::clamp(loudness_vol_ref_db, -60.0, 0.0) * 10.0) / 10.0;
        loudness_norm_mode = (loudness_norm_mode == 1) ? 1 : 0;
        loudness_norm_target_lufs = std::round(std::clamp(loudness_norm_target_lufs, -23.0, -10.0));
        if (spatial_preset != "off" && spatial_preset != "studio" && spatial_preset != "room" &&
            spatial_preset != "vocal" && spatial_preset != "hall" && spatial_preset != "immersive" &&
            spatial_preset != "custom") spatial_preset = "room";
        if (spatial_hrtf != "ku100" && spatial_hrtf != "kemar" && spatial_hrtf != "warm" && spatial_hrtf != "external")
            spatial_hrtf = "kemar";
        spatial_angle_deg = std::round(std::clamp(spatial_angle_deg, 15.0, 55.0));
        spatial_room = std::round(std::clamp(spatial_room, 0.0, 100.0));
        spatial_pinna_fit = std::round(std::clamp(spatial_pinna_fit, -50.0, 50.0));
        spatial_ambience = std::round(std::clamp(spatial_ambience, 0.0, 100.0));
        spatial_depth = std::round(std::clamp(spatial_depth, 0.0, 100.0));
        spatial_mix = std::round(std::clamp(spatial_mix, 0.0, 100.0));
        if (HasActiveSpatial()) crossfeed_level = 0;
    }

    std::string Summary() const {
        std::vector<std::string> tags;
        bool sp_on = HasActiveSpatial();
        std::string sp_tag;
        if (sp_on) {
            sp_tag = (spatial_hrtf == "external" && !spatial_brir_path.empty())
                ? "Spatial:BRIR" : ("Spatial:" + spatial_preset);
        }
        if (loudness_norm_enabled) {
            tags.push_back(std::string(loudness_norm_mode == 1 ? "Norm-Dyn " : "Norm ") +
                           std::to_string(static_cast<int>(std::llround(loudness_norm_target_lufs))) + "LUFS");
        }
        if (sp_on && spatial_before_peq) tags.push_back(sp_tag);
        if (HasActivePeq()) tags.push_back("PEQ");
        if (conv_enabled && !conv_path.empty()) tags.push_back("Conv");
        if (loudness_enabled) tags.push_back("Loud");
        if (sp_on && !spatial_before_peq) tags.push_back(sp_tag);
        if (crossfeed_level > 0 && !sp_on) {
            tags.push_back((crossfeed_mode == 1 ? "XFeed-ITD " : "XFeed ") + std::to_string(crossfeed_level));
        }
        if (nos_sinc_comp) tags.push_back("NOS-Sinc");
        if (std::fabs(balance_db) > 1e-6) tags.push_back("Bal");
        if (invert_polarity) tags.push_back("Inv180");
        std::string out;
        for (size_t i = 0; i < tags.size(); ++i) {
            if (i > 0) out += " · ";
            out += tags[i];
        }
        return out;
    }

    // Write engine-compatible predsp.cfg inside isolated config folder
    bool WriteEngineConfig(const std::wstring& cfg_path) const {
        std::filesystem::path p(cfg_path);
        std::error_code ec;
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        const auto& sl = ActiveSlot();
        char buf[160];
        f << "# Aurallis Core 64-bit Pre-DSP Configuration\n";
        f << "peq_enabled=" << (peq_enabled ? 1 : 0) << "\n";
        std::snprintf(buf, sizeof(buf), "peq_preamp_db=%.1f\n", sl.preamp_db);
        f << buf;
        for (const auto& b : sl.bands) {
            std::snprintf(buf, sizeof(buf), "band=%d,%s,%.2f,%.1f,%.2f\n",
                          b.enabled ? 1 : 0, b.type.c_str(), b.freq_hz, b.gain_db, b.q);
            f << buf;
        }
        f << "conv_enabled=" << (conv_enabled ? 1 : 0) << "\n";
        f << "conv_path=" << conv_path << "\n";
        std::snprintf(buf, sizeof(buf), "conv_gain_db=%.1f\n", conv_gain_db);
        f << buf;
        f << "crossfeed=" << (HasActiveSpatial() ? 0 : crossfeed_level) << "\n";
        f << "crossfeed_mode=" << (crossfeed_mode == 1 ? "itd" : "bs2b") << "\n";
        f << "nos_sinc_comp=" << (nos_sinc_comp ? 1 : 0) << "\n";
        std::snprintf(buf, sizeof(buf), "balance_db=%.1f\n", balance_db);
        f << buf;
        f << "invert_polarity=" << (invert_polarity ? 1 : 0) << "\n";
        f << "loudness_enabled=" << (loudness_enabled ? 1 : 0) << "\n";
        std::snprintf(buf, sizeof(buf), "loudness_bass_db=%.1f\nloudness_treble_db=%.1f\nloudness_vol_ref_db=%.1f\n",
                      loudness_bass_db, loudness_treble_db, loudness_vol_ref_db);
        f << buf;
        f << "loudness_norm_enabled=" << (loudness_norm_enabled ? 1 : 0) << "\n";
        f << "loudness_norm_mode=" << loudness_norm_mode << "\n";
        std::snprintf(buf, sizeof(buf), "loudness_norm_target_lufs=%.1f\n", loudness_norm_target_lufs);
        f << buf;
        f << "spatial_enabled=" << (spatial_enabled ? 1 : 0) << "\n";
        f << "spatial_preset=" << spatial_preset << "\n";
        f << "spatial_hrtf=" << spatial_hrtf << "\n";
        f << "spatial_brir_path=" << spatial_brir_path << "\n";
        std::snprintf(buf, sizeof(buf),
                      "spatial_angle_deg=%.1f\nspatial_room=%.1f\nspatial_pinna_fit=%.1f\n"
                      "spatial_ambience=%.1f\nspatial_depth=%.1f\nspatial_mix=%.1f\n",
                      spatial_angle_deg, spatial_room, spatial_pinna_fit,
                      spatial_ambience, spatial_depth, spatial_mix);
        f << buf;
        f << "spatial_before_peq=" << (spatial_before_peq ? 1 : 0) << "\n";
        f << "dsp_precision=" << (dsp_precision >= 106 ? 106 : 64) << "\n";
        return true;
    }

    // Isolated persistence of all 10 PEQ slots + DSP settings
    void SaveToFile(const std::wstring& path) const {
        std::filesystem::path p(path);
        std::error_code ec;
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << "peq_enabled=" << (peq_enabled ? 1 : 0) << "\n"
          << "active_peq_slot=" << active_peq_slot << "\n"
          << "conv_enabled=" << (conv_enabled ? 1 : 0) << "\n"
          << "conv_path=" << conv_path << "\n"
          << "conv_gain_db=" << conv_gain_db << "\n"
          << "crossfeed_level=" << crossfeed_level << "\n"
          << "crossfeed_mode=" << crossfeed_mode << "\n"
          << "nos_sinc_comp=" << (nos_sinc_comp ? 1 : 0) << "\n"
          << "balance_db=" << balance_db << "\n"
          << "invert_polarity=" << (invert_polarity ? 1 : 0) << "\n"
          << "loudness_enabled=" << (loudness_enabled ? 1 : 0) << "\n"
          << "loudness_bass_db=" << loudness_bass_db << "\n"
          << "loudness_treble_db=" << loudness_treble_db << "\n"
          << "loudness_vol_ref_db=" << loudness_vol_ref_db << "\n"
          << "loudness_norm_enabled=" << (loudness_norm_enabled ? 1 : 0) << "\n"
          << "loudness_norm_mode=" << loudness_norm_mode << "\n"
          << "loudness_norm_target_lufs=" << loudness_norm_target_lufs << "\n"
          << "spatial_enabled=" << (spatial_enabled ? 1 : 0) << "\n"
          << "spatial_preset=" << spatial_preset << "\n"
          << "spatial_hrtf=" << spatial_hrtf << "\n"
          << "spatial_brir_path=" << spatial_brir_path << "\n"
          << "spatial_angle_deg=" << spatial_angle_deg << "\n"
          << "spatial_room=" << spatial_room << "\n"
          << "spatial_pinna_fit=" << spatial_pinna_fit << "\n"
          << "spatial_ambience=" << spatial_ambience << "\n"
          << "spatial_depth=" << spatial_depth << "\n"
          << "spatial_mix=" << spatial_mix << "\n"
          << "spatial_before_peq=" << (spatial_before_peq ? 1 : 0) << "\n"
          << "dsp_precision=" << (dsp_precision >= 106 ? 106 : 64) << "\n";
        for (int s = 0; s < kSlotCount; ++s) {
            const auto& sl = peq_slots[static_cast<size_t>(s)];
            f << "slot" << s << "_name=" << sl.name << "\n";
            f << "slot" << s << "_preamp=" << sl.preamp_db << "\n";
            for (int b = 0; b < PeqPresetSlot::kBandCount; ++b) {
                const auto& bd = sl.bands[static_cast<size_t>(b)];
                f << "slot" << s << "_b" << b << "="
                  << (bd.enabled ? 1 : 0) << "," << bd.type << ","
                  << bd.freq_hz << "," << bd.gain_db << "," << bd.q << "\n";
            }
        }
    }

    void LoadFromFile(const std::wstring& path) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) { Normalize(); return; }
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            try {
                if (k == "peq_enabled") peq_enabled = (v == "1");
                else if (k == "active_peq_slot") active_peq_slot = std::stoi(v);
                else if (k == "conv_enabled") conv_enabled = (v == "1");
                else if (k == "conv_path") conv_path = v;
                else if (k == "conv_gain_db") conv_gain_db = std::stod(v);
                else if (k == "crossfeed_level") crossfeed_level = std::stoi(v);
                else if (k == "crossfeed_mode") crossfeed_mode = std::stoi(v);
                else if (k == "nos_sinc_comp") nos_sinc_comp = (v == "1");
                else if (k == "balance_db") balance_db = std::stod(v);
                else if (k == "invert_polarity") invert_polarity = (v == "1");
                else if (k == "loudness_enabled") loudness_enabled = (v == "1");
                else if (k == "loudness_bass_db") loudness_bass_db = std::stod(v);
                else if (k == "loudness_treble_db") loudness_treble_db = std::stod(v);
                else if (k == "loudness_vol_ref_db") loudness_vol_ref_db = std::stod(v);
                else if (k == "loudness_norm_enabled") loudness_norm_enabled = (v == "1");
                else if (k == "loudness_norm_mode") loudness_norm_mode = std::stoi(v);
                else if (k == "loudness_norm_target_lufs") loudness_norm_target_lufs = std::stod(v);
                else if (k == "spatial_enabled") spatial_enabled = (v == "1");
                else if (k == "spatial_preset") spatial_preset = v;
                else if (k == "spatial_hrtf") spatial_hrtf = v;
                else if (k == "spatial_brir_path") spatial_brir_path = v;
                else if (k == "spatial_angle_deg") spatial_angle_deg = std::stod(v);
                else if (k == "spatial_room") spatial_room = std::stod(v);
                else if (k == "spatial_pinna_fit") spatial_pinna_fit = std::stod(v);
                else if (k == "spatial_ambience") spatial_ambience = std::stod(v);
                else if (k == "spatial_depth") spatial_depth = std::stod(v);
                else if (k == "spatial_mix") spatial_mix = std::stod(v);
                else if (k == "spatial_before_peq") spatial_before_peq = (v != "0");
                else if (k == "dsp_precision") dsp_precision = (std::stoi(v) >= 106 ? 106 : 64);
                else if (k.rfind("slot", 0) == 0) {
                    int s = -1, b = -1;
                    if (k.find("_name") != std::string::npos && std::sscanf(k.c_str(), "slot%d_name", &s) == 1 &&
                        s >= 0 && s < kSlotCount) {
                        peq_slots[static_cast<size_t>(s)].name = v;
                    } else if (k.find("_preamp") != std::string::npos && std::sscanf(k.c_str(), "slot%d_preamp", &s) == 1 &&
                               s >= 0 && s < kSlotCount) {
                        peq_slots[static_cast<size_t>(s)].preamp_db = std::stod(v);
                    } else if (std::sscanf(k.c_str(), "slot%d_b%d", &s, &b) == 2 &&
                               s >= 0 && s < kSlotCount && b >= 0 && b < PeqPresetSlot::kBandCount) {
                        int en = 0; char tp[16]{}; double fr = 1000.0, gn = 0.0, qv = 1.41;
                        if (std::sscanf(v.c_str(), "%d,%15[^,],%lf,%lf,%lf", &en, tp, &fr, &gn, &qv) == 5) {
                            auto& bd = peq_slots[static_cast<size_t>(s)].bands[static_cast<size_t>(b)];
                            bd.enabled = (en != 0); bd.type = tp; bd.freq_hz = fr; bd.gain_db = gn; bd.q = qv;
                        }
                    }
                }
            } catch (...) {}
        }
        Normalize();
    }

    // Equalizer APO / AutoEQ .txt import & export
    static bool ImportApoTxt(const std::wstring& path, PeqPresetSlot& slot, int slot_idx) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) return false;
        PeqPresetSlot next;
        next.Reset(slot_idx);
        next.name = theme::WideToUtf8(std::filesystem::path(path).stem().wstring());
        std::regex preamp_rx(R"(^\s*Preamp\s*:\s*([+-]?\d+(?:\.\d+)?)\s*dB)", std::regex::icase);
        std::regex filter_rx(R"(^\s*Filter(?:\s+\d+)?\s*:\s*(ON|OFF)\s+([A-Za-z]+)\s+Fc\s+(\d+(?:\.\d+)?)\s*Hz(?:\s+Gain\s+([+-]?\d+(?:\.\d+)?)\s*dB)?(?:\s+Q\s+(\d+(?:\.\d+)?))?)", std::regex::icase);
        std::string line;
        int bidx = 0;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::smatch m;
            if (std::regex_search(line, m, preamp_rx)) {
                try { next.preamp_db = std::stod(m[1].str()); } catch (...) {}
            } else if (bidx < PeqPresetSlot::kBandCount && std::regex_search(line, m, filter_rx)) {
                bool on = (m[1].str() == "ON" || m[1].str() == "on");
                std::string rt = m[2].str();
                for (auto& c : rt) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
                std::string mt = "PK";
                if (rt == "LSC" || rt == "LS") mt = "LSC";
                else if (rt == "HSC" || rt == "HS") mt = "HSC";
                else if (rt == "LP" || rt == "LPQ") mt = "LP";
                else if (rt == "HP" || rt == "HPQ") mt = "HP";
                else if (rt == "PK" || rt == "PEQ") mt = "PK";
                else continue;
                auto& bd = next.bands[static_cast<size_t>(bidx++)];
                bd.enabled = on;
                bd.type = mt;
                try { bd.freq_hz = std::stod(m[3].str()); } catch (...) {}
                if (m[4].matched) { try { bd.gain_db = std::stod(m[4].str()); } catch (...) {} }
                if (m[5].matched) { try { bd.q = std::stod(m[5].str()); } catch (...) {} }
                else bd.q = (mt == "PK" ? 1.41 : 0.71);
            }
        }
        next.Normalize(slot_idx);
        slot = next;
        return true;
    }

    static bool ExportApoTxt(const std::wstring& path, const PeqPresetSlot& slot) {
        std::ofstream f(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!f) return false;
        char buf[160];
        f << "# Aurallis Core PEQ Preset: " << slot.name << "\n";
        std::snprintf(buf, sizeof(buf), "Preamp: %.1f dB\n", slot.preamp_db);
        f << buf;
        for (int i = 0; i < PeqPresetSlot::kBandCount; ++i) {
            const auto& b = slot.bands[static_cast<size_t>(i)];
            const char* st = b.enabled ? "ON" : "OFF";
            if (b.type == "LP" || b.type == "HP") {
                std::snprintf(buf, sizeof(buf), "Filter %d: %s %sQ Fc %.2f Hz Q %.2f\n", i + 1, st, b.type.c_str(), b.freq_hz, b.q);
            } else {
                std::snprintf(buf, sizeof(buf), "Filter %d: %s %s Fc %.2f Hz Gain %.1f dB Q %.2f\n",
                              i + 1, st, b.type.c_str(), b.freq_hz, b.gain_db, b.q);
            }
            f << buf;
        }
        return true;
    }
};

} // namespace aurallis
