#pragma once

// Aurallis Spatial Engine — Portable 64-bit FP64 Spatial Audio Core (C++20)
// Platform-independent module (zero Windows/ASIO/UI dependencies) designed for
// desktop (x86_64 AVX-512/AVX2) and mobile (Android NDK / iOS ARM64 NEON) porting.
// See docs/SPATIAL_AUDIO_ARCHITECTURE.md for full DSP & porting specification.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aurallis {

struct SpatialFrame {
    double l = 0.0;
    double r = 0.0;
};

enum class SpatialPreset : int {
    off = 0,
    studio = 1,    // Nearfield Studio (neutral, ultra-clean reference monitor)
    room = 2,      // Listening Room (standard natural out-of-head stereo stage)
    vocal = 3,     // Intimate Vocal (pinpoint center focus, minimal room coloration)
    hall = 4,      // Concert Hall (rich early reflections & expansive stage)
    immersive = 5, // 360° Immersive (deep Stage-2 Direct/Ambience 360° surround)
    custom = 6     // User fine-tuned or external 4ch/2ch BRIR WAV
};

enum class HrtfProfile : int {
    ku100 = 0,    // Neutral studio dummy-head reference
    kemar = 1,    // Classic audiophile diffuse-field pinna projection
    warm = 2,     // Smooth upper-mid pinna for bright headphones / long sessions
    external = 3  // External 4-channel (LL/LR/RL/RR) or 2-channel symmetric BRIR WAV
};

struct SpatialConfig {
    bool enabled = false;
    SpatialPreset preset = SpatialPreset::room;
    HrtfProfile hrtf = HrtfProfile::kemar;
    std::string brir_path; // UTF-8 path to optional external 4ch/2ch BRIR WAV

    double angle_deg = 30.0;   // 15.0 .. 55.0 (virtual stereo speaker azimuth ±deg)
    double room = 42.0;        // 0.0 .. 100.0 (ISM early reflections + diffuse tail)
    double pinna_fit = 0.0;    // -50.0 .. +50.0 (anthropometric pinna notch frequency shift)
    double ambience = 32.0;    // 0.0 .. 100.0 (Stage 2 multi-res Direct/Ambience 360° expansion)
    double depth = 50.0;       // 0.0 .. 100.0 (virtual speaker distance & forward projection)
    double mix = 100.0;        // 0.0 .. 100.0 (dry/wet spatial blend)
    bool before_peq = true;    // true: Spatial -> PEQ (recommended for headphone EQ), false: PEQ -> Spatial

    bool is_active() const noexcept {
        return enabled && preset != SpatialPreset::off && mix > 0.05;
    }

    void clamp() noexcept;
};

// Preset & enum string helpers (shared across PC config, CLI, and mobile bridges)
const char* spatial_preset_key(SpatialPreset preset) noexcept;
SpatialPreset parse_spatial_preset(std::string_view text) noexcept;
const char* hrtf_profile_key(HrtfProfile profile) noexcept;
HrtfProfile parse_hrtf_profile(std::string_view text) noexcept;

// Returns a complete SpatialConfig initialized with the canonical parameters for a preset.
SpatialConfig spatial_preset_defaults(SpatialPreset preset) noexcept;

// True Stereo 2x2 impulse response bundle (LL, LR, RL, RR) in 64-bit FP64
struct Brir2x2 {
    unsigned sample_rate = 0;
    std::vector<double> ll;
    std::vector<double> lr;
    std::vector<double> rl;
    std::vector<double> rr;
};

// Uniform Partitioned FFT Overlap-Save 2x2 True-Stereo Convolver (64-bit FP64).
// Exposed in header for unit testing (direct convolution parity verification) and reuse.
class Convolver2x2_64 {
public:
    explicit Convolver2x2_64(const Brir2x2& ir, size_t block_size = 512);
    ~Convolver2x2_64();
    Convolver2x2_64(const Convolver2x2_64&) = delete;
    Convolver2x2_64& operator=(const Convolver2x2_64&) = delete;

    size_t block_size() const noexcept;
    size_t taps() const noexcept;
    size_t latency_samples() const noexcept;

    // 1:1 streaming processing (in-place, exact latency_samples() fixed group delay)
    void process(std::span<SpatialFrame> frames) noexcept;
    void process_pair(std::span<const SpatialFrame> in, std::span<SpatialFrame> out) noexcept;
    void reset() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Complete 2-Stage Hybrid FP64 Spatial Audio Engine:
// - Stage 1: Exact rigid-sphere wave diffraction + DF-equalized pinna/concha/torso HRTF
//            + 1st-3rd order ISM room reflections + velvet diffuse tail (or external 4ch BRIR WAV)
//            rendered via 64-bit 2x2 Partitioned FFT Convolution.
// - Stage 2: Dual-band (LR4 crossover + matched multi-resolution 75%-overlap STFT)
//            energy-preserving Direct/Ambience decomposition with transient protection,
//            routing Ambience to a decorrelated 360° binaural surround matrix.
class SpatialEngine64 {
public:
    SpatialEngine64(const SpatialConfig& config, unsigned sample_rate);
    ~SpatialEngine64();
    SpatialEngine64(const SpatialEngine64&) = delete;
    SpatialEngine64& operator=(const SpatialEngine64&) = delete;

    bool active() const noexcept;
    size_t latency_samples() const noexcept;
    size_t brir_taps() const noexcept;
    bool using_external_brir() const noexcept;
    const std::string& status_note() const noexcept;
    std::string summary() const;

    // Native FP64 span processing (allocation-free in realtime path)
    void process(std::span<SpatialFrame> frames) noexcept;

    // Portable interleaved bridges for Android JNI / iOS CoreAudio / C APIs
    void process_interleaved(double* lr_interleaved, size_t frame_count) noexcept;
    void process_interleaved_f32(float* lr_interleaved, size_t frame_count) noexcept;

    void reset() noexcept;

    // Diagnostic inspection helpers (used by --dsp-test and acoustic audit tools)
    static Brir2x2 synthesize_brir(const SpatialConfig& config, unsigned sample_rate);
    static Brir2x2 load_brir_wav(const std::string& utf8_path, unsigned target_rate);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace aurallis
