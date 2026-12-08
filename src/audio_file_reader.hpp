#pragma once

#include "bridge.hpp"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace dsd {

struct AudioTrackInfo {
    unsigned sample_rate = 0;
    unsigned channels = 0;
    unsigned bits_per_sample = 0;
    double duration_sec = 0.0;
    std::string codec;
};

// Direct high-precision audio file reader for Aurallis Core's built-in Player:
// - Native bit-perfect FP64 readers for WAV (PCM 8/16/24/32 + IEEE Float 32/64), AIFF/AIFC, and DSF (1-bit DSD).
// - Windows Media Foundation (IMFSourceReader -> MFAudioFormat_Float at native rate) for FLAC, MP3, M4A/ALAC/AAC, WMA, OGG.
class AudioFileReader {
public:
    AudioFileReader() = default;
    ~AudioFileReader() { close(); }
    AudioFileReader(const AudioFileReader&) = delete;
    AudioFileReader& operator=(const AudioFileReader&) = delete;

    void open(const std::filesystem::path& path) {
        close();
        if (!std::filesystem::exists(path))
            throw std::runtime_error("Audio file not found.");

        std::string ext = path.extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (ext == ".wav" || ext == ".wave") {
            if (try_open_wav(path)) return;
        } else if (ext == ".aif" || ext == ".aiff" || ext == ".aifc") {
            if (try_open_aiff(path)) return;
        } else if (ext == ".dsf") {
            if (try_open_dsf(path)) return;
        }

        open_media_foundation(path, ext);
    }

    void close() {
        if (mf_reader_) {
            mf_reader_->Release();
            mf_reader_ = nullptr;
        }
        if (mf_started_) {
            MFShutdown();
            mf_started_ = false;
        }
        if (file_.is_open()) file_.close();
        backend_ = Backend::none;
        info_ = {};
        pos_frames_ = 0;
        total_frames_ = 0;
        mf_leftover_.clear();
        mf_leftover_pos_ = 0;
        dsf_buf_.clear();
        dsf_hist_l_.clear();
        dsf_hist_r_.clear();
        dsf_taps_.clear();
    }

    bool is_open() const { return backend_ != Backend::none; }
    const AudioTrackInfo& info() const { return info_; }
    double duration_seconds() const { return info_.duration_sec; }
    double position_seconds() const {
        return info_.sample_rate ? (double(pos_frames_) / double(info_.sample_rate)) : 0.0;
    }

    // Reads up to max_frames stereo FP64 frames into `out` (appends nothing, replaces `out`).
    // Returns number of frames read (0 on EOF).
    size_t read(std::vector<Frame>& out, size_t max_frames) {
        out.clear();
        if (!is_open() || !max_frames) return 0;
        switch (backend_) {
            case Backend::wav:  return read_wav(out, max_frames);
            case Backend::aiff: return read_aiff(out, max_frames);
            case Backend::dsf:  return read_dsf(out, max_frames);
            case Backend::mf:   return read_mf(out, max_frames);
            default: return 0;
        }
    }

    void seek(double seconds) {
        if (!is_open()) return;
        const double clamped = std::clamp(seconds, 0.0, std::max(0.0, info_.duration_sec));
        switch (backend_) {
            case Backend::wav: {
                const uint64_t target = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + target * block_align_), std::ios::beg);
                pos_frames_ = target;
                break;
            }
            case Backend::aiff: {
                const uint64_t target = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + target * block_align_), std::ios::beg);
                pos_frames_ = target;
                break;
            }
            case Backend::dsf: {
                const uint64_t target_pcm = std::min<uint64_t>(total_frames_, static_cast<uint64_t>(std::llround(clamped * info_.sample_rate)));
                const uint64_t target_dsd_bits = target_pcm * dsf_decim_;
                const uint64_t bits_per_blk = uint64_t(dsf_block_bytes_) * 8ull;
                const uint64_t blk_idx = bits_per_blk ? (target_dsd_bits / bits_per_blk) : 0;
                const uint64_t byte_off = blk_idx * uint64_t(dsf_block_bytes_) * uint64_t(dsf_channels_);
                file_.clear();
                file_.seekg(static_cast<std::streamoff>(data_offset_ + byte_off), std::ios::beg);
                dsf_cur_block_ = blk_idx;
                dsf_bit_pos_ = 0;
                dsf_block_loaded_ = false;
                std::fill(dsf_hist_l_.begin(), dsf_hist_l_.end(), 0.0);
                std::fill(dsf_hist_r_.begin(), dsf_hist_r_.end(), 0.0);
                dsf_hist_pos_ = 0;
                pos_frames_ = (blk_idx * bits_per_blk) / dsf_decim_;
                break;
            }
            case Backend::mf: {
                PROPVARIANT var;
                PropVariantInit(&var);
                var.vt = VT_I8;
                var.hVal.QuadPart = static_cast<LONGLONG>(clamped * 10000000.0);
                mf_reader_->SetCurrentPosition(GUID_NULL, var);
                PropVariantClear(&var);
                mf_leftover_.clear();
                mf_leftover_pos_ = 0;
                pos_frames_ = static_cast<uint64_t>(std::llround(clamped * info_.sample_rate));
                break;
            }
            default: break;
        }
    }

private:
    enum class Backend { none, wav, aiff, dsf, mf };

    static uint16_t rd_u16_le(const uint8_t* p) {
        return static_cast<uint16_t>(p[0] | (uint16_t(p[1]) << 8));
    }
    static uint32_t rd_u32_le(const uint8_t* p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    static uint64_t rd_u64_le(const uint8_t* p) {
        return uint64_t(rd_u32_le(p)) | (uint64_t(rd_u32_le(p + 4)) << 32);
    }
    static uint16_t rd_u16_be(const uint8_t* p) {
        return static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
    }
    static uint32_t rd_u32_be(const uint8_t* p) {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    static double rd_ext80_be(const uint8_t* p) {
        int sign = (p[0] & 0x80) ? -1 : 1;
        int expon = ((p[0] & 0x7F) << 8) | p[1];
        uint64_t hi = rd_u32_be(p + 2);
        uint64_t lo = rd_u32_be(p + 6);
        if (expon == 0 && hi == 0 && lo == 0) return 0.0;
        if (expon == 0x7FFF) return 0.0;
        double f = std::ldexp(double(hi), expon - 16383 - 31) + std::ldexp(double(lo), expon - 16383 - 63);
        return sign * f;
    }

    static double bessel_i0(double x) {
        double sum = 1.0, term = 1.0;
        const double x2 = 0.25 * x * x;
        for (int k = 1; k <= 30; ++k) {
            term *= x2 / (double(k) * double(k));
            sum += term;
            if (term < 1e-16 * sum) break;
        }
        return sum;
    }

    // ---- Native WAV ----
    bool try_open_wav(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t riff[12]{};
        if (!f.read(reinterpret_cast<char*>(riff), 12)) return false;
        if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return false;

        uint16_t fmt_tag = 0, ch = 0, bits = 0, align = 0;
        uint32_t rate = 0;
        uint64_t data_off = 0, data_sz = 0;
        bool has_fmt = false, has_data = false;

        while (f && !(has_fmt && has_data)) {
            uint8_t hdr[8]{};
            if (!f.read(reinterpret_cast<char*>(hdr), 8)) break;
            const uint32_t sz = rd_u32_le(hdr + 4);
            const auto pos = static_cast<uint64_t>(f.tellg());
            if (std::memcmp(hdr, "fmt ", 4) == 0 && sz >= 16) {
                std::vector<uint8_t> buf(std::min<uint32_t>(sz, 64));
                f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
                fmt_tag = rd_u16_le(buf.data());
                ch = rd_u16_le(buf.data() + 2);
                rate = rd_u32_le(buf.data() + 4);
                align = rd_u16_le(buf.data() + 12);
                bits = rd_u16_le(buf.data() + 14);
                if (fmt_tag == 0xFFFE && buf.size() >= 40) {
                    const uint16_t sub_tag = rd_u16_le(buf.data() + 24);
                    fmt_tag = sub_tag;
                }
                has_fmt = true;
            } else if (std::memcmp(hdr, "data", 4) == 0) {
                data_off = pos;
                data_sz = sz;
                has_data = true;
            }
            const uint64_t next = pos + sz + (sz & 1u);
            f.seekg(static_cast<std::streamoff>(next), std::ios::beg);
        }

        if (!has_fmt || !has_data || !ch || !align || !supported_pcm(rate)) return false;
        const bool is_pcm = (fmt_tag == 1) && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
        const bool is_flt = (fmt_tag == 3) && (bits == 32 || bits == 64);
        if (!is_pcm && !is_flt) return false;

        file_ = std::move(f);
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);
        backend_ = Backend::wav;
        data_offset_ = data_off;
        block_align_ = align;
        wav_is_float_ = is_flt;
        wav_bits_ = bits;
        wav_channels_ = ch;
        total_frames_ = data_sz / align;
        pos_frames_ = 0;
        info_ = {rate, ch, bits, double(total_frames_) / double(rate), is_flt ? "WAV Float" : "WAV PCM"};
        return true;
    }

    size_t read_wav(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t n = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        raw_buf_.resize(n * block_align_);
        file_.read(reinterpret_cast<char*>(raw_buf_.data()), static_cast<std::streamsize>(raw_buf_.size()));
        const size_t got = static_cast<size_t>(file_.gcount()) / block_align_;
        if (!got) return 0;
        out.resize(got);
        const size_t bps = wav_bits_ / 8;
        const auto decode_sample = [&](const uint8_t* p) -> double {
            if (wav_is_float_) {
                if (wav_bits_ == 32) {
                    float v; std::memcpy(&v, p, 4); return double(v);
                }
                double v; std::memcpy(&v, p, 8); return v;
            }
            if (wav_bits_ == 8) return (double(p[0]) - 128.0) / 128.0;
            if (wav_bits_ == 16) {
                const int16_t v = static_cast<int16_t>(rd_u16_le(p));
                return double(v) / 32768.0;
            }
            if (wav_bits_ == 24) {
                int32_t v = int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16);
                if (v & 0x800000) v |= ~0xFFFFFF;
                return double(v) / 8388608.0;
            }
            const int32_t v = static_cast<int32_t>(rd_u32_le(p));
            return double(v) / 2147483648.0;
        };
        for (size_t i = 0; i < got; ++i) {
            const uint8_t* row = raw_buf_.data() + i * block_align_;
            const double l = decode_sample(row);
            const double r = (wav_channels_ >= 2) ? decode_sample(row + bps) : l;
            out[i] = {l, r};
        }
        pos_frames_ += got;
        return got;
    }

    // ---- Native AIFF / AIFC ----
    bool try_open_aiff(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t form[12]{};
        if (!f.read(reinterpret_cast<char*>(form), 12)) return false;
        if (std::memcmp(form, "FORM", 4) != 0) return false;
        const bool is_aifc = (std::memcmp(form + 8, "AIFC", 4) == 0);
        if (!is_aifc && std::memcmp(form + 8, "AIFF", 4) != 0) return false;

        uint16_t ch = 0, bits = 0;
        uint32_t frames = 0, rate = 0;
        bool little_endian = false, is_float = false;
        uint64_t data_off = 0;
        bool has_comm = false, has_ssnd = false;

        while (f && !(has_comm && has_ssnd)) {
            uint8_t hdr[8]{};
            if (!f.read(reinterpret_cast<char*>(hdr), 8)) break;
            const uint32_t sz = rd_u32_be(hdr + 4);
            const auto pos = static_cast<uint64_t>(f.tellg());
            if (std::memcmp(hdr, "COMM", 4) == 0 && sz >= 18) {
                std::vector<uint8_t> buf(std::min<uint32_t>(sz, 32));
                f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
                ch = rd_u16_be(buf.data());
                frames = rd_u32_be(buf.data() + 2);
                bits = rd_u16_be(buf.data() + 6);
                rate = static_cast<uint32_t>(std::llround(rd_ext80_be(buf.data() + 8)));
                if (is_aifc && buf.size() >= 22) {
                    if (std::memcmp(buf.data() + 18, "sowt", 4) == 0) little_endian = true;
                    else if (std::memcmp(buf.data() + 18, "fl32", 4) == 0 || std::memcmp(buf.data() + 18, "FL32", 4) == 0) is_float = true;
                    else if (std::memcmp(buf.data() + 18, "NONE", 4) != 0) return false;
                }
                has_comm = true;
            } else if (std::memcmp(hdr, "SSND", 4) == 0 && sz >= 8) {
                uint8_t ss[8]{};
                f.read(reinterpret_cast<char*>(ss), 8);
                const uint32_t off = rd_u32_be(ss);
                data_off = pos + 8 + off;
                has_ssnd = true;
            }
            const uint64_t next = pos + sz + (sz & 1u);
            f.seekg(static_cast<std::streamoff>(next), std::ios::beg);
        }

        if (!has_comm || !has_ssnd || !ch || !supported_pcm(rate)) return false;
        if (!is_float && bits != 16 && bits != 24 && bits != 32) return false;
        if (is_float && bits != 32) return false;

        file_ = std::move(f);
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);
        backend_ = Backend::aiff;
        data_offset_ = data_off;
        wav_bits_ = bits;
        wav_channels_ = ch;
        wav_is_float_ = is_float;
        aiff_le_ = little_endian;
        block_align_ = static_cast<uint32_t>(ch * (bits / 8));
        total_frames_ = frames;
        pos_frames_ = 0;
        info_ = {rate, ch, bits, double(total_frames_) / double(rate), "AIFF"};
        return true;
    }

    size_t read_aiff(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t n = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        raw_buf_.resize(n * block_align_);
        file_.read(reinterpret_cast<char*>(raw_buf_.data()), static_cast<std::streamsize>(raw_buf_.size()));
        const size_t got = static_cast<size_t>(file_.gcount()) / block_align_;
        if (!got) return 0;
        out.resize(got);
        const size_t bps = wav_bits_ / 8;
        const auto decode_sample = [&](const uint8_t* p) -> double {
            if (wav_is_float_) {
                uint32_t u = aiff_le_ ? rd_u32_le(p) : rd_u32_be(p);
                float v; std::memcpy(&v, &u, 4); return double(v);
            }
            if (wav_bits_ == 16) {
                const int16_t v = static_cast<int16_t>(aiff_le_ ? rd_u16_le(p) : rd_u16_be(p));
                return double(v) / 32768.0;
            }
            if (wav_bits_ == 24) {
                int32_t v = aiff_le_
                    ? (int32_t(p[0]) | (int32_t(p[1]) << 8) | (int32_t(p[2]) << 16))
                    : ((int32_t(p[0]) << 16) | (int32_t(p[1]) << 8) | int32_t(p[2]));
                if (v & 0x800000) v |= ~0xFFFFFF;
                return double(v) / 8388608.0;
            }
            const int32_t v = static_cast<int32_t>(aiff_le_ ? rd_u32_le(p) : rd_u32_be(p));
            return double(v) / 2147483648.0;
        };
        for (size_t i = 0; i < got; ++i) {
            const uint8_t* row = raw_buf_.data() + i * block_align_;
            const double l = decode_sample(row);
            const double r = (wav_channels_ >= 2) ? decode_sample(row + bps) : l;
            out[i] = {l, r};
        }
        pos_frames_ += got;
        return got;
    }

    // ---- Native DSF (1-bit DSD -> High-Precision FP64 PCM Decimator) ----
    bool try_open_dsf(const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        uint8_t dsd_hdr[28]{};
        if (!f.read(reinterpret_cast<char*>(dsd_hdr), 28)) return false;
        if (std::memcmp(dsd_hdr, "DSD ", 4) != 0) return false;

        uint8_t fmt[52]{};
        if (!f.read(reinterpret_cast<char*>(fmt), 52)) return false;
        if (std::memcmp(fmt, "fmt ", 4) != 0) return false;
        const uint32_t fmt_ver = rd_u32_le(fmt + 12);
        const uint32_t fmt_id = rd_u32_le(fmt + 16);
        const uint32_t ch = rd_u32_le(fmt + 24);
        const uint32_t dsd_rate = rd_u32_le(fmt + 28);
        const uint32_t bits_per_sample = rd_u32_le(fmt + 32);
        const uint64_t sample_count = rd_u64_le(fmt + 36);
        const uint32_t blk_bytes = rd_u32_le(fmt + 44);
        if (fmt_ver != 1 || fmt_id != 0 || ch < 1 || ch > 2 || !blk_bytes || blk_bytes > 65536) return false;
        if (bits_per_sample != 1 && bits_per_sample != 8) return false;

        uint8_t data_hdr[12]{};
        if (!f.read(reinterpret_cast<char*>(data_hdr), 12)) return false;
        if (std::memcmp(data_hdr, "data", 4) != 0) return false;

        unsigned out_rate = 0;
        if (dsd_rate == 2822400) out_rate = 88200;
        else if (dsd_rate == 5644800) out_rate = 176400;
        else if (dsd_rate == 11289600) out_rate = 176400;
        else if (dsd_rate == 22579200) out_rate = 176400;
        else if (dsd_rate == 3072000) out_rate = 96000;
        else if (dsd_rate == 6144000) out_rate = 192000;
        else if (dsd_rate == 12288000) out_rate = 192000;
        else return false;

        dsf_decim_ = dsd_rate / out_rate;
        dsf_channels_ = ch;
        dsf_block_bytes_ = blk_bytes;
        dsf_lsb_first_ = (bits_per_sample == 1);
        dsf_total_bits_ = sample_count;
        dsf_cur_block_ = 0;
        dsf_bit_pos_ = 0;
        dsf_block_loaded_ = false;
        data_offset_ = static_cast<uint64_t>(f.tellg());

        // Design a Kaiser-windowed sinc low-pass decimator (fc = 36 kHz, attenuation ~110 dB)
        const size_t taps = std::min<size_t>(512, std::max<size_t>(128, dsf_decim_ * 4));
        dsf_taps_.assign(taps, 0.0);
        const double fc = 36000.0 / double(dsd_rate);
        const double mid = 0.5 * double(taps - 1);
        const double beta = 10.5;
        const double inv_i0 = 1.0 / bessel_i0(beta);
        double sum = 0.0;
        for (size_t i = 0; i < taps; ++i) {
            const double x = double(i) - mid;
            const double sinc = (std::abs(x) < 1e-12) ? (2.0 * fc) : (std::sin(2.0 * std::numbers::pi * fc * x) / (std::numbers::pi * x));
            const double r = (double(i) - mid) / mid;
            const double w = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) * inv_i0;
            dsf_taps_[i] = sinc * w;
            sum += dsf_taps_[i];
        }
        // Standard +0 dB SACD/DSD reference gain (DSD full-scale modulation index 0.5 -> ~-6 dBFS without boost; keep +0 dB safe headroom)
        const double norm = (sum > 0.0) ? (1.0 / sum) : 1.0;
        for (double& v : dsf_taps_) v *= norm;

        dsf_hist_l_.assign(taps, 0.0);
        dsf_hist_r_.assign(taps, 0.0);
        dsf_hist_pos_ = 0;
        dsf_buf_.assign(size_t(blk_bytes) * ch, 0);

        file_ = std::move(f);
        backend_ = Backend::dsf;
        total_frames_ = sample_count / dsf_decim_;
        pos_frames_ = 0;
        const unsigned ratio = (dsd_rate % 44100 == 0) ? (dsd_rate / 44100) : (dsd_rate / 48000);
        info_ = {out_rate, ch, 1, double(total_frames_) / double(out_rate), "DSD" + std::to_string(ratio) + " (DSF)"};
        return true;
    }

    size_t read_dsf(std::vector<Frame>& out, size_t max_frames) {
        if (pos_frames_ >= total_frames_) return 0;
        const size_t want = static_cast<size_t>(std::min<uint64_t>(max_frames, total_frames_ - pos_frames_));
        out.reserve(want);
        const size_t taps = dsf_taps_.size();
        const size_t bits_per_blk = size_t(dsf_block_bytes_) * 8;

        for (size_t fidx = 0; fidx < want; ++fidx) {
            for (unsigned d = 0; d < dsf_decim_; ++d) {
                if (!dsf_block_loaded_ || dsf_bit_pos_ >= bits_per_blk) {
                    file_.read(reinterpret_cast<char*>(dsf_buf_.data()), static_cast<std::streamsize>(dsf_buf_.size()));
                    if (static_cast<size_t>(file_.gcount()) < dsf_buf_.size()) {
                        pos_frames_ += out.size();
                        return out.size();
                    }
                    dsf_block_loaded_ = true;
                    dsf_bit_pos_ = 0;
                    ++dsf_cur_block_;
                }
                const size_t byte_i = dsf_bit_pos_ >> 3;
                const unsigned bit_i = dsf_lsb_first_ ? (dsf_bit_pos_ & 7u) : (7u - (dsf_bit_pos_ & 7u));
                const double sl = ((dsf_buf_[byte_i] >> bit_i) & 1u) ? 1.0 : -1.0;
                const double sr = (dsf_channels_ >= 2)
                    ? (((dsf_buf_[dsf_block_bytes_ + byte_i] >> bit_i) & 1u) ? 1.0 : -1.0)
                    : sl;
                dsf_hist_l_[dsf_hist_pos_] = sl;
                dsf_hist_r_[dsf_hist_pos_] = sr;
                dsf_hist_pos_ = (dsf_hist_pos_ + 1) % taps;
                ++dsf_bit_pos_;
            }
            double acc_l = 0.0, acc_r = 0.0;
            size_t idx = dsf_hist_pos_;
            for (size_t k = 0; k < taps; ++k) {
                acc_l += dsf_hist_l_[idx] * dsf_taps_[k];
                acc_r += dsf_hist_r_[idx] * dsf_taps_[k];
                if (++idx == taps) idx = 0;
            }
            out.push_back({acc_l, acc_r});
        }
        pos_frames_ += out.size();
        return out.size();
    }

    // ---- Windows Media Foundation (FLAC, MP3, M4A/ALAC/AAC, WMA, OGG) ----
    void open_media_foundation(const std::filesystem::path& path, const std::string& ext) {
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) throw std::runtime_error("Media Foundation startup failed.");
        mf_started_ = true;

        hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &mf_reader_);
        if (FAILED(hr) || !mf_reader_) {
            close();
            throw std::runtime_error("Unsupported or unreadable audio file format.");
        }

        mf_reader_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
        mf_reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

        // Inspect native audio format
        unsigned native_rate = 44100, native_ch = 2, native_bits = 16;
        IMFMediaType* native_type = nullptr;
        if (SUCCEEDED(mf_reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &native_type)) && native_type) {
            UINT32 v = 0;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &v)) && v) native_rate = v;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &v)) && v) native_ch = v;
            if (SUCCEEDED(native_type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &v)) && v) native_bits = v;
            native_type->Release();
        }

        const unsigned out_rate = supported_pcm(native_rate)
            ? native_rate
            : ((native_rate % 11025 == 0) ? 44100u : 48000u);
        const unsigned out_ch = (native_ch == 1) ? 1u : 2u;

        // Request 32-bit IEEE float PCM at native sample rate (preserves full 24-bit integer precision bit-for-bit)
        IMFMediaType* req_type = nullptr;
        hr = MFCreateMediaType(&req_type);
        if (FAILED(hr) || !req_type) { close(); throw std::runtime_error("MFCreateMediaType failed."); }
        req_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        req_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        req_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, out_ch);
        req_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, out_rate);
        req_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
        req_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, out_ch * 4);
        req_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, out_rate * out_ch * 4);
        hr = mf_reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, req_type);
        req_type->Release();
        if (FAILED(hr)) {
            close();
            throw std::runtime_error("Media Foundation could not configure float PCM output.");
        }

        // Read back actual negotiated output format
        IMFMediaType* cur_type = nullptr;
        unsigned actual_rate = out_rate, actual_ch = out_ch;
        if (SUCCEEDED(mf_reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur_type)) && cur_type) {
            UINT32 v = 0;
            if (SUCCEEDED(cur_type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &v)) && v) actual_rate = v;
            if (SUCCEEDED(cur_type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &v)) && v) actual_ch = v;
            cur_type->Release();
        }
        if (!supported_pcm(actual_rate)) {
            close();
            throw std::runtime_error("Unsupported audio sample rate: " + std::to_string(actual_rate) + " Hz");
        }

        double dur = 0.0;
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(mf_reader_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var))) {
            if (var.vt == VT_UI8) dur = double(var.uhVal.QuadPart) * 1e-7;
            else if (var.vt == VT_I8) dur = double(var.hVal.QuadPart) * 1e-7;
        }
        PropVariantClear(&var);

        std::string codec = "AUDIO";
        if (ext == ".flac") codec = "FLAC";
        else if (ext == ".mp3") codec = "MP3";
        else if (ext == ".m4a" || ext == ".mp4") codec = "M4A / ALAC";
        else if (ext == ".aac") codec = "AAC";
        else if (ext == ".wma") codec = "WMA";
        else if (ext == ".ogg" || ext == ".opus") codec = "OGG";
        else if (ext == ".wav") codec = "WAV";

        backend_ = Backend::mf;
        mf_channels_ = actual_ch;
        pos_frames_ = 0;
        total_frames_ = static_cast<uint64_t>(std::llround(dur * actual_rate));
        info_ = {actual_rate, actual_ch, native_bits, dur, codec};
    }

    size_t read_mf(std::vector<Frame>& out, size_t max_frames) {
        out.reserve(max_frames);
        while (out.size() < max_frames) {
            if (mf_leftover_pos_ < mf_leftover_.size()) {
                const size_t take = std::min(max_frames - out.size(), mf_leftover_.size() - mf_leftover_pos_);
                out.insert(out.end(), mf_leftover_.begin() + mf_leftover_pos_, mf_leftover_.begin() + mf_leftover_pos_ + take);
                mf_leftover_pos_ += take;
                if (mf_leftover_pos_ >= mf_leftover_.size()) {
                    mf_leftover_.clear();
                    mf_leftover_pos_ = 0;
                }
                continue;
            }
            DWORD flags = 0;
            LONGLONG ts = 0;
            IMFSample* sample = nullptr;
            const HRESULT hr = mf_reader_->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &ts, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                if (sample) sample->Release();
                break;
            }
            if (!sample) continue;

            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                BYTE* data = nullptr;
                DWORD len = 0;
                if (SUCCEEDED(buf->Lock(&data, nullptr, &len)) && data && len >= sizeof(float) * mf_channels_) {
                    const size_t nframes = len / (sizeof(float) * mf_channels_);
                    const float* fptr = reinterpret_cast<const float*>(data);
                    mf_leftover_.resize(nframes);
                    if (mf_channels_ == 1) {
                        for (size_t i = 0; i < nframes; ++i) {
                            const double v = double(fptr[i]);
                            mf_leftover_[i] = {v, v};
                        }
                    } else {
                        for (size_t i = 0; i < nframes; ++i) {
                            mf_leftover_[i] = {double(fptr[i * mf_channels_]), double(fptr[i * mf_channels_ + 1])};
                        }
                    }
                    mf_leftover_pos_ = 0;
                    buf->Unlock();
                }
                buf->Release();
            }
            sample->Release();
        }
        pos_frames_ += out.size();
        return out.size();
    }

    Backend backend_ = Backend::none;
    AudioTrackInfo info_{};
    std::ifstream file_;
    uint64_t data_offset_ = 0;
    uint32_t block_align_ = 0;
    uint64_t total_frames_ = 0;
    uint64_t pos_frames_ = 0;
    bool wav_is_float_ = false;
    bool aiff_le_ = false;
    uint16_t wav_bits_ = 16;
    uint16_t wav_channels_ = 2;
    std::vector<uint8_t> raw_buf_;

    // DSF decimator state
    unsigned dsf_decim_ = 32;
    unsigned dsf_channels_ = 2;
    uint32_t dsf_block_bytes_ = 4096;
    bool dsf_lsb_first_ = true;
    uint64_t dsf_total_bits_ = 0;
    uint64_t dsf_cur_block_ = 0;
    size_t dsf_bit_pos_ = 0;
    bool dsf_block_loaded_ = false;
    std::vector<uint8_t> dsf_buf_;
    std::vector<double> dsf_taps_;
    std::vector<double> dsf_hist_l_;
    std::vector<double> dsf_hist_r_;
    size_t dsf_hist_pos_ = 0;

    // Media Foundation state
    bool mf_started_ = false;
    IMFSourceReader* mf_reader_ = nullptr;
    unsigned mf_channels_ = 2;
    std::vector<Frame> mf_leftover_;
    size_t mf_leftover_pos_ = 0;
};

} // namespace dsd
