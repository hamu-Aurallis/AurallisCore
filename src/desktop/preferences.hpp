#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "theme.hpp"

namespace aurallis {

struct Choice {
    std::string value;
    std::wstring label;
    int min_rate = 0;
    int max_rate = 512;
    std::wstring hint{};
};

struct DeviceCatalog {
    std::vector<Choice> endpoints;
    std::vector<Choice> capture_endpoints;
    std::vector<Choice> drivers;
    std::vector<Choice> filters;
    std::vector<Choice> modulators;
    std::vector<Choice> pcm_shapers;
    std::vector<Choice> gpus;
};

struct Preferences {
    std::string output_mode = "dsd";          // "dsd" | "pcm"
    std::string input = "asio";               // "asio" | "loopback"
    std::string output = "native";            // "native" | "dop" | "wasapi"
    std::string output_family = "44";         // "44" | "48" | "auto"
    int native_rate = 256;                    // 64 | 128 | 256 | 512
    int dop_rate = 256;                       // 64 | 128 | 256
    int pcm_max_rate = 768000;                // 96000 | 192000 | 384000 | 768000
    bool pcm_integer_multiple = true;
    int pcm_bits = 32;                        // 24 | 32
    std::string pcm_shaper = "shaper-15";
    std::string output_driver;
    std::string output_endpoint;
    std::string capture_device = "default";   // "default" | WASAPI render/capture endpoint ID
    std::string asio_dsd_order = "auto";      // auto | msb1 | lsb1 | msb1-bswap32 | lsb1-bswap32
    std::string asio_buffer_units = "bits";   // bits | bytes
    std::string one_filter = "aura-apod-minimax-Linear";
    std::string nx_filter = "aura-hires-clean-Inter";
    std::string modulator = "sdm7-balanced";
    std::string modulator_512 = "sdm7-balanced-512";
    double volume_db = -3.0;
    int buffer_ms = 750;
    bool cuda = false;
    std::string gpu_device = "auto";
    int trellis_segment_threads = 0;          // 0 | 4 | 6 | 8
    bool safe_headroom = true;
    bool auto_start = false;
    bool auto_reconnect = true;
    bool gapless_playback = true;
    bool player_unlimited_tracks = false;
    bool check_updates_on_startup = true;
    int ui_fps_limit = 120;                   // 60 | 120 | 144 | 165 | 240
    int spectrum_max_khz = 20;                // 20 | 50
    std::string vu_dial_style = "auto";       // "auto" | "obsidian" | "warm"
    std::string lyrics_font_size = "medium";  // "small" | "medium" | "large" | "xlarge"
    bool light_mode = false;
    bool japanese = true;
    int sound_control_mode = 0;               // 0 = Easy (かんたん), 1 = Advanced (高度)
    int easy_load_level = 1;                  // 0 = Low, 1 = Mid, 2 = High
    int easy_sound_preset = 0;                // 0 = Balanced, 1 = Reference, 2 = Analog, 3 = HiRes Clean
    std::string last_player_folder;

    // Aurallis Organic Engine (FP64 Output-Stage Analog Modeling)
    bool amp_enabled = false;
    std::string amp_mode = "aura-tube-warm";  // aura-tube-warm | aura-tube-rich | aura-classa-pure
    int amp_drive = 45;                       // 0..100
    int amp_iron = 40;                        // 0..100
    int amp_harmonic = 45;                    // 0..100
    bool amp_voicing = true;
    int amp_intensity = 100;                  // 100=標準(1x), 200=強(2x), 300=極(3x)

    bool IsPcm() const { return output_mode == "pcm"; }

    int Rate() const { return output == "native" ? native_rate : dop_rate; }
    void SetRate(int r) {
        if (output == "native") native_rate = r;
        else dop_rate = r;
    }

    std::string SelectedModulator() const {
        return Rate() >= 512 ? modulator_512 : modulator;
    }
    void SetSelectedModulator(const std::string& m) {
        if (Rate() >= 512) modulator_512 = m;
        else modulator = m;
    }

    std::string AmpArguments() const {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%d %s %d %d %d %d %d",
                      amp_enabled ? 1 : 0, amp_mode.c_str(),
                      amp_drive, amp_iron, amp_harmonic, amp_voicing ? 1 : 0, amp_intensity);
        return buf;
    }

    bool IsAmpActive() const {
        return amp_enabled;
    }

    float LyricsFontScale() const {
        if (lyrics_font_size == "small") return 0.82f;
        if (lyrics_font_size == "large") return 1.20f;
        if (lyrics_font_size == "xlarge") return 1.42f;
        return 1.00f;
    }

    void Validate() {
        if (output_mode != "dsd" && output_mode != "pcm") output_mode = "dsd";
        if (input != "asio" && input != "loopback") input = "asio";
        if (IsPcm()) {
            if (output != "native" && output != "wasapi") output = "native";
        } else {
            if (output != "native" && output != "dop") output = "native";
        }
        if (output_family != "44" && output_family != "48" && output_family != "auto") output_family = "44";
        if (native_rate != 64 && native_rate != 128 && native_rate != 256 && native_rate != 512) native_rate = 256;
        if (dop_rate != 64 && dop_rate != 128 && dop_rate != 256) dop_rate = 256;
        if (pcm_max_rate != 96000 && pcm_max_rate != 192000 && pcm_max_rate != 384000 && pcm_max_rate != 768000) pcm_max_rate = 768000;
        if (pcm_bits != 24 && pcm_bits != 32) pcm_bits = 32;
        if (pcm_shaper == "shaper-trellis") pcm_shaper = "shaper-aurallis";
        if (pcm_shaper.empty()) pcm_shaper = "shaper-15";
        if (asio_dsd_order != "auto" && asio_dsd_order != "msb1" && asio_dsd_order != "lsb1" &&
            asio_dsd_order != "msb1-bswap32" && asio_dsd_order != "lsb1-bswap32")
            asio_dsd_order = "auto";
        if (asio_buffer_units != "bits" && asio_buffer_units != "bytes") asio_buffer_units = "bits";
        if (one_filter == "aura-sinc-4m-nupols-106-bit" || one_filter == "aura-sinc-4m-nupols-212-bit")
            one_filter = "aura-wta-4m-106bit";
        if (nx_filter == "aura-sinc-4m-nupols-106-bit" || nx_filter == "aura-sinc-4m-nupols-212-bit")
            nx_filter = "aura-wta-4m-106bit";
        if (one_filter.empty()) one_filter = "aura-apod-minimax-Linear";
        if (nx_filter.empty()) nx_filter = "aura-hires-clean-Inter";
        if (modulator.empty()) modulator = "sdm7-balanced";
        if (modulator_512.empty()) modulator_512 = "sdm7-balanced-512";
        volume_db = std::clamp(volume_db, -99.0, 0.0);
        if (ui_fps_limit != 60 && ui_fps_limit != 75 && ui_fps_limit != 90 &&
            ui_fps_limit != 120 && ui_fps_limit != 144)
            ui_fps_limit = 120;
        if (spectrum_max_khz != 20 && spectrum_max_khz != 50)
            spectrum_max_khz = 20;
        if (vu_dial_style != "auto" && vu_dial_style != "obsidian" && vu_dial_style != "warm")
            vu_dial_style = "auto";
        if (lyrics_font_size != "small" && lyrics_font_size != "medium" &&
            lyrics_font_size != "large" && lyrics_font_size != "xlarge")
            lyrics_font_size = "medium";
        if (capture_device.empty()) capture_device = "default";
        buffer_ms = std::clamp(buffer_ms, 150, 2500);
        if (gpu_device.empty()) gpu_device = "auto";
        if (trellis_segment_threads != 0 && trellis_segment_threads != 4 &&
            trellis_segment_threads != 6 && trellis_segment_threads != 8)
            trellis_segment_threads = 0;
        if (amp_mode == "aura-tube-pure") amp_mode = "aura-classa-pure";
        if (amp_mode != "aura-tube-warm" && amp_mode != "aura-tube-rich" && amp_mode != "aura-classa-pure")
            amp_mode = "aura-tube-warm";
        amp_drive = std::clamp(amp_drive, 0, 100);
        amp_iron = std::clamp(amp_iron, 0, 100);
        amp_harmonic = std::clamp(amp_harmonic, 0, 100);
        amp_intensity = std::clamp(amp_intensity, 50, 400);
        sound_control_mode = std::clamp(sound_control_mode, 0, 1);
        easy_load_level = std::clamp(easy_load_level, 0, 2);
        easy_sound_preset = std::clamp(easy_sound_preset, 0, 3);
    }

    static std::wstring QuoteArg(const std::wstring& arg) {
        bool need = arg.empty();
        for (wchar_t c : arg) {
            if (c == L' ' || c == L'\t' || c == L'"') { need = true; break; }
        }
        if (!need) return arg;
        std::wstring out = L"\"";
        int slashes = 0;
        for (wchar_t c : arg) {
            if (c == L'\\') { ++slashes; continue; }
            if (c == L'"') {
                out.append(static_cast<size_t>(slashes * 2 + 1), L'\\');
                out.push_back(L'"');
            } else {
                out.append(static_cast<size_t>(slashes), L'\\');
                out.push_back(c);
            }
            slashes = 0;
        }
        out.append(static_cast<size_t>(slashes * 2), L'\\');
        out.push_back(L'"');
        return out;
    }

    std::wstring BuildEngineArguments(const std::wstring& stop_event_name, bool muted,
                                      const std::wstring& predsp_path, bool player_mode) const {
        std::string engine_output = IsPcm()
            ? (output == "native" ? "native" : "wasapi")
            : (output == "native" ? "native" : "dop");
        std::string engine_input = player_mode ? "player" : input;

        std::vector<std::wstring> parts;
        auto add = [&](const std::wstring& s) { parts.push_back(s); };
        auto add8 = [&](const std::string& s) { parts.push_back(theme::Utf8ToWide(s)); };

        char vol_buf[32];
        std::snprintf(vol_buf, sizeof(vol_buf), "%.1f", volume_db);

        add(L"--stop-event"); add(stop_event_name);
        add(L"--dac"); add(L"generic");
        add(L"--mode"); add8(output_mode);
        add(L"--input"); add8(engine_input);
        add(L"--output"); add8(engine_output);
        add(L"--family"); add8(output_family);
        add(L"--1x"); add8(one_filter);
        add(L"--nx"); add8(nx_filter);
        add(L"--latency-ms"); add(std::to_wstring(buffer_ms));
        if (spectrum_max_khz == 50) {
            add(L"--spectrum-max-khz"); add(L"50");
        }
        add(L"--volume-db"); add8(vol_buf);
        add(L"--live-control");
        if (auto_reconnect) add(L"--auto-reconnect");
        if (muted) add(L"--muted");
        if (!predsp_path.empty()) {
            add(L"--predsp-file"); add(predsp_path);
        }

        if (IsPcm()) {
            add(L"--pcm-max-rate"); add(std::to_wstring(pcm_max_rate));
            add(pcm_integer_multiple ? L"--pcm-integer-multiple" : L"--no-pcm-integer-multiple");
            add(L"--pcm-bits"); add(std::to_wstring(pcm_bits));
            add(L"--pcm-shaper"); add8(pcm_shaper);
        } else {
            add(L"--rate"); add(std::to_wstring(Rate()));
            add(L"--modulator"); add8(SelectedModulator());
            if (trellis_segment_threads >= 2) {
                add(L"--trellis-segments");
                add(std::to_wstring(trellis_segment_threads));
            }
        }

        if (engine_output == "native" && !output_driver.empty()) {
            add(L"--asio-driver"); add8(output_driver);
        }
        if (!IsPcm() && engine_output == "native") {
            if (!asio_dsd_order.empty() && asio_dsd_order != "auto") {
                add(L"--asio-dsd-order"); add8(asio_dsd_order);
            }
            if (asio_buffer_units == "bytes") {
                add(L"--asio-units"); add(L"bytes");
            }
        }
        if ((engine_output == "dop" || engine_output == "wasapi") && !output_endpoint.empty()) {
            add(L"--output-device"); add8(output_endpoint);
        }
        if (!player_mode && input == "loopback") {
            add(L"--capture-device"); add8(capture_device.empty() ? "default" : capture_device);
        }
        if (cuda && (player_mode || input == "asio")) {
            add(L"--cuda");
            if (!gpu_device.empty() && gpu_device != "auto") {
                add(L"--gpu-device"); add8(gpu_device);
            }
        }
        if (!safe_headroom) add(L"--headroom-off");
        if (amp_enabled) {
            add(L"--amp"); add8(AmpArguments());
        }

        std::wstring joined;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) joined.push_back(L' ');
            joined += QuoteArg(parts[i]);
        }
        return joined;
    }

    // Isolated INI persistence inside AurallisCoreNext\config\settings_next.ini
    void LoadFromFile(const std::wstring& path) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) { sound_control_mode = 0; Validate(); return; }
        bool has_sc_mode = false;
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            try {
                if (k == "output_mode") output_mode = v;
                else if (k == "input") input = v;
                else if (k == "output") output = v;
                else if (k == "output_family") output_family = v;
                else if (k == "native_rate") native_rate = std::stoi(v);
                else if (k == "dop_rate") dop_rate = std::stoi(v);
                else if (k == "pcm_max_rate") pcm_max_rate = std::stoi(v);
                else if (k == "pcm_integer_multiple") pcm_integer_multiple = (v == "1");
                else if (k == "pcm_bits") pcm_bits = std::stoi(v);
                else if (k == "pcm_shaper") pcm_shaper = v;
                else if (k == "output_driver") output_driver = v;
                else if (k == "output_endpoint") output_endpoint = v;
                else if (k == "capture_device") capture_device = v;
                else if (k == "asio_dsd_order") asio_dsd_order = v;
                else if (k == "asio_buffer_units") asio_buffer_units = v;
                else if (k == "one_filter") one_filter = v;
                else if (k == "nx_filter") nx_filter = v;
                else if (k == "modulator") modulator = v;
                else if (k == "modulator_512") modulator_512 = v;
                else if (k == "volume_db") volume_db = std::stod(v);
                else if (k == "buffer_ms") buffer_ms = std::stoi(v);
                else if (k == "cuda") cuda = (v == "1");
                else if (k == "gpu_device") gpu_device = v;
                else if (k == "trellis_segment_threads") trellis_segment_threads = std::stoi(v);
                else if (k == "safe_headroom") safe_headroom = (v == "1");
                else if (k == "auto_start") auto_start = (v == "1");
                else if (k == "auto_reconnect") auto_reconnect = (v == "1");
                else if (k == "gapless_playback") gapless_playback = (v != "0");
                else if (k == "player_unlimited_tracks") player_unlimited_tracks = (v == "1");
                else if (k == "check_updates_on_startup") check_updates_on_startup = (v != "0");
                else if (k == "ui_fps_limit") ui_fps_limit = std::stoi(v);
                else if (k == "spectrum_max_khz") spectrum_max_khz = std::stoi(v);
                else if (k == "vu_dial_style") vu_dial_style = v;
                else if (k == "lyrics_font_size") lyrics_font_size = v;
                else if (k == "light_mode") light_mode = (v == "1");
                else if (k == "japanese") japanese = (v != "0");
                else if (k == "sound_control_mode") { sound_control_mode = std::stoi(v); has_sc_mode = true; }
                else if (k == "easy_load_level") easy_load_level = std::stoi(v);
                else if (k == "easy_sound_preset") easy_sound_preset = std::stoi(v);
                else if (k == "last_player_folder") last_player_folder = v;
                else if (k == "amp_enabled") amp_enabled = (v == "1");
                else if (k == "amp_mode") amp_mode = v;
                else if (k == "amp_drive") amp_drive = std::stoi(v);
                else if (k == "amp_iron") amp_iron = std::stoi(v);
                else if (k == "amp_harmonic") amp_harmonic = std::stoi(v);
                else if (k == "amp_voicing") amp_voicing = (v != "0");
                else if (k == "amp_intensity") amp_intensity = std::stoi(v);
            } catch (...) {}
        }
        // Existing users upgrading from older versions keep Advanced mode until they choose Easy
        if (!has_sc_mode) sound_control_mode = 1;
        Validate();
    }

    void SaveToFile(const std::wstring& path) const {
        std::filesystem::path p(path);
        std::error_code ec;
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << "output_mode=" << output_mode << "\n"
          << "input=" << input << "\n"
          << "output=" << output << "\n"
          << "output_family=" << output_family << "\n"
          << "native_rate=" << native_rate << "\n"
          << "dop_rate=" << dop_rate << "\n"
          << "pcm_max_rate=" << pcm_max_rate << "\n"
          << "pcm_integer_multiple=" << (pcm_integer_multiple ? 1 : 0) << "\n"
          << "pcm_bits=" << pcm_bits << "\n"
          << "pcm_shaper=" << pcm_shaper << "\n"
          << "output_driver=" << output_driver << "\n"
          << "output_endpoint=" << output_endpoint << "\n"
          << "capture_device=" << capture_device << "\n"
          << "asio_dsd_order=" << asio_dsd_order << "\n"
          << "asio_buffer_units=" << asio_buffer_units << "\n"
          << "one_filter=" << one_filter << "\n"
          << "nx_filter=" << nx_filter << "\n"
          << "modulator=" << modulator << "\n"
          << "modulator_512=" << modulator_512 << "\n"
          << "volume_db=" << volume_db << "\n"
          << "buffer_ms=" << buffer_ms << "\n"
          << "cuda=" << (cuda ? 1 : 0) << "\n"
          << "gpu_device=" << gpu_device << "\n"
          << "trellis_segment_threads=" << trellis_segment_threads << "\n"
          << "safe_headroom=" << (safe_headroom ? 1 : 0) << "\n"
          << "auto_start=" << (auto_start ? 1 : 0) << "\n"
          << "auto_reconnect=" << (auto_reconnect ? 1 : 0) << "\n"
          << "gapless_playback=" << (gapless_playback ? 1 : 0) << "\n"
          << "player_unlimited_tracks=" << (player_unlimited_tracks ? 1 : 0) << "\n"
          << "check_updates_on_startup=" << (check_updates_on_startup ? 1 : 0) << "\n"
          << "ui_fps_limit=" << ui_fps_limit << "\n"
          << "spectrum_max_khz=" << spectrum_max_khz << "\n"
          << "vu_dial_style=" << vu_dial_style << "\n"
          << "lyrics_font_size=" << lyrics_font_size << "\n"
          << "light_mode=" << (light_mode ? 1 : 0) << "\n"
          << "japanese=" << (japanese ? 1 : 0) << "\n"
          << "sound_control_mode=" << sound_control_mode << "\n"
          << "easy_load_level=" << easy_load_level << "\n"
          << "easy_sound_preset=" << easy_sound_preset << "\n"
          << "last_player_folder=" << last_player_folder << "\n"
          << "amp_enabled=" << (amp_enabled ? 1 : 0) << "\n"
          << "amp_mode=" << amp_mode << "\n"
          << "amp_drive=" << amp_drive << "\n"
          << "amp_iron=" << amp_iron << "\n"
          << "amp_harmonic=" << amp_harmonic << "\n"
          << "amp_voicing=" << (amp_voicing ? 1 : 0) << "\n"
          << "amp_intensity=" << amp_intensity << "\n";
    }
};

} // namespace aurallis
