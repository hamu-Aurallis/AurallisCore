#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace dsd {

// Clean, standalone C++20 Apple Lossless (ALAC) in MP4/M4A container decoder.
// Decodes 16/20/24/32-bit ALAC bit-exact to int32 / IEEE 754 FP64 stereo frames,
// independent of Android MediaCodec (which lacks an audio/alac decoder on most devices).
class AlacMp4Decoder {
public:
    struct StreamCallbacks {
        std::function<size_t(void* dst, size_t bytes)> read;
        std::function<bool(uint64_t abs_offset)> seek;
        std::function<uint64_t()> tell;
    };

    struct Info {
        uint32_t sample_rate = 0;
        uint32_t channels = 0;
        uint32_t bits_per_sample = 0;
        uint64_t total_frames = 0;
        double duration_sec = 0.0;
    };

    bool open(StreamCallbacks cb) {
        close();
        cb_ = std::move(cb);
        if (!cb_.read || !cb_.seek || !cb_.tell) return false;
        if (!parse_mp4_container()) {
            close();
            return false;
        }
        return true;
    }

    void close() {
        is_open_ = false;
        info_ = {};
        cfg_ = {};
        packets_.clear();
        pkt_buf_.clear();
        decoded_l_.clear();
        decoded_r_.clear();
        decoded_pos_ = 0;
        decoded_len_ = 0;
        cur_packet_ = 0;
        cur_frame_ = 0;
        cb_ = {};
    }

    bool is_open() const { return is_open_; }
    const Info& info() const { return info_; }

    // Seek to exact PCM frame position.
    bool seek_to_frame(uint64_t target_frame) {
        if (!is_open_ || packets_.empty()) return false;
        if (target_frame >= info_.total_frames) {
            cur_packet_ = packets_.size();
            cur_frame_ = info_.total_frames;
            decoded_pos_ = 0;
            decoded_len_ = 0;
            return true;
        }

        // Binary search packet whose [start_frame, start_frame + frame_count) covers target_frame
        size_t lo = 0;
        size_t hi = packets_.size();
        while (lo + 1 < hi) {
            size_t mid = lo + ((hi - lo) >> 1);
            if (packets_[mid].start_frame <= target_frame) lo = mid;
            else hi = mid;
        }
        cur_packet_ = lo;
        decoded_pos_ = 0;
        decoded_len_ = 0;

        if (!decode_next_packet()) return false;
        const uint64_t skip = (target_frame > packets_[lo].start_frame)
            ? (target_frame - packets_[lo].start_frame)
            : 0;
        decoded_pos_ = static_cast<size_t>(std::min<uint64_t>(skip, decoded_len_));
        cur_frame_ = packets_[lo].start_frame + decoded_pos_;
        return true;
    }

    // Reads up to max_frames stereo int32 samples (native bit-depth signed, unshifted).
    // Returns number of frames decoded.
    size_t read_stereo_s32(int32_t* out_interleaved_lr, size_t max_frames) {
        if (!is_open_ || !out_interleaved_lr || max_frames == 0) return 0;
        size_t written = 0;
        while (written < max_frames) {
            if (decoded_pos_ >= decoded_len_) {
                if (!decode_next_packet()) break;
                if (decoded_len_ == 0) continue;
            }
            const size_t take = std::min(max_frames - written, decoded_len_ - decoded_pos_);
            for (size_t i = 0; i < take; ++i) {
                out_interleaved_lr[2 * (written + i)]     = decoded_l_[decoded_pos_ + i];
                out_interleaved_lr[2 * (written + i) + 1] = decoded_r_[decoded_pos_ + i];
            }
            decoded_pos_ += take;
            written += take;
            cur_frame_ += take;
        }
        return written;
    }

    // Reads up to max_frames stereo FP64 frames normalized to [-1.0, +1.0).
    template <typename FrameT>
    size_t read_stereo_fp64(std::vector<FrameT>& out, size_t max_frames) {
        out.clear();
        if (!is_open_ || max_frames == 0) return 0;
        out.reserve(max_frames);
        const double inv_scale = 1.0 / std::ldexp(1.0, static_cast<int>(cfg_.bit_depth) - 1);
        while (out.size() < max_frames) {
            if (decoded_pos_ >= decoded_len_) {
                if (!decode_next_packet()) break;
                if (decoded_len_ == 0) continue;
            }
            const size_t take = std::min(max_frames - out.size(), decoded_len_ - decoded_pos_);
            for (size_t i = 0; i < take; ++i) {
                out.push_back(FrameT{
                    static_cast<double>(decoded_l_[decoded_pos_ + i]) * inv_scale,
                    static_cast<double>(decoded_r_[decoded_pos_ + i]) * inv_scale
                });
            }
            decoded_pos_ += take;
            cur_frame_ += take;
        }
        return out.size();
    }

private:
    struct AlacConfig {
        uint32_t frame_length = 4096;
        uint8_t compatible_version = 0;
        uint8_t bit_depth = 16;
        uint8_t pb = 40;
        uint8_t mb = 10;
        uint8_t kb = 14;
        uint8_t num_channels = 2;
        uint16_t max_run = 255;
        uint32_t max_frame_bytes = 0;
        uint32_t avg_bit_rate = 0;
        uint32_t sample_rate = 44100;
    };

    struct PacketEntry {
        uint64_t offset = 0;
        uint32_t size = 0;
        uint64_t start_frame = 0;
        uint32_t frame_count = 0;
    };

    struct SttsEntry {
        uint32_t count = 0;
        uint32_t delta = 0;
    };

    struct StscEntry {
        uint32_t first_chunk = 0;
        uint32_t samples_per_chunk = 0;
        uint32_t sample_desc_idx = 0;
    };

    class BitReader {
    public:
        BitReader(const uint8_t* data, size_t size) : data_(data), size_(size), bit_pos_(0), total_bits_(size * 8) {}

        size_t bits_left() const {
            return (bit_pos_ < total_bits_) ? (total_bits_ - bit_pos_) : 0;
        }

        uint32_t peek_bits(int n) const {
            if (n <= 0) return 0;
            uint64_t acc = 0;
            size_t p = bit_pos_;
            int rem = n;
            while (rem > 0) {
                const size_t byte_idx = p >> 3;
                const int bit_off = static_cast<int>(p & 7);
                const uint8_t cur = (byte_idx < size_) ? data_[byte_idx] : 0u;
                const int avail = 8 - bit_off;
                const int take = std::min(rem, avail);
                const uint8_t shifted = static_cast<uint8_t>((cur >> (avail - take)) & ((1u << take) - 1u));
                acc = (acc << take) | shifted;
                p += static_cast<size_t>(take);
                rem -= take;
            }
            return static_cast<uint32_t>(acc);
        }

        void skip_bits(size_t n) {
            bit_pos_ = std::min(total_bits_, bit_pos_ + n);
        }

        uint32_t read_bits(int n) {
            const uint32_t v = peek_bits(n);
            skip_bits(static_cast<size_t>(n));
            return v;
        }

        void align_byte() {
            const size_t rem = bit_pos_ & 7u;
            if (rem != 0) skip_bits(8u - rem);
        }

        // Counts consecutive 1-bits up to max_ones (e.g. 9).
        // If fewer than max_ones ones are found, consumes the terminating 0-bit as well.
        uint32_t read_unary_ones(uint32_t max_ones) {
            uint32_t count = 0;
            while (count < max_ones && bit_pos_ < total_bits_) {
                const uint8_t b = data_[bit_pos_ >> 3];
                const int bit = (b >> (7 - static_cast<int>(bit_pos_ & 7))) & 1;
                ++bit_pos_;
                if (bit == 0) return count;
                ++count;
            }
            return count;
        }

    private:
        const uint8_t* data_;
        size_t size_;
        size_t bit_pos_;
        size_t total_bits_;
    };

    static uint16_t rd_u16_be(const uint8_t* p) {
        return static_cast<uint16_t>((uint16_t(p[0]) << 8) | uint16_t(p[1]));
    }
    static uint32_t rd_u32_be(const uint8_t* p) {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    static uint64_t rd_u64_be(const uint8_t* p) {
        return (uint64_t(rd_u32_be(p)) << 32) | uint64_t(rd_u32_be(p + 4));
    }
    static int32_t sign_extend(uint32_t val, int bits) {
        if (bits <= 0 || bits >= 32) return static_cast<int32_t>(val);
        const int shift = 32 - bits;
        return static_cast<int32_t>(val << shift) >> shift;
    }
    static int clz32(uint32_t v) {
        if (v == 0) return 32;
#if defined(__GNUC__) || defined(__clang__)
        return __builtin_clz(v);
#else
        int n = 0;
        while ((v & 0x80000000u) == 0) { v <<= 1; ++n; }
        return n;
#endif
    }
    static int floor_log2(uint32_t v) {
        return (v == 0) ? 0 : (31 - clz32(v));
    }

    bool read_exact(void* dst, size_t n) {
        return cb_.read(dst, n) == n;
    }

    struct BoxHeader {
        uint64_t start = 0;
        uint64_t body_offset = 0;
        uint64_t end = 0;
        char type[4]{};
    };

    bool read_box_header(uint64_t pos, uint64_t limit, BoxHeader& out) {
        if (pos + 8 > limit) return false;
        if (!cb_.seek(pos)) return false;
        uint8_t h[8]{};
        if (!read_exact(h, 8)) return false;
        uint64_t sz = rd_u32_be(h);
        uint64_t hdr_len = 8;
        if (sz == 1) {
            if (pos + 16 > limit) return false;
            uint8_t ext[8]{};
            if (!read_exact(ext, 8)) return false;
            sz = rd_u64_be(ext);
            hdr_len = 16;
        } else if (sz == 0) {
            sz = limit - pos;
        }
        if (sz < hdr_len) return false;
        const uint64_t box_end = (pos + sz <= limit) ? (pos + sz) : limit;
        out.start = pos;
        out.body_offset = pos + hdr_len;
        out.end = box_end;
        std::memcpy(out.type, h + 4, 4);
        return true;
    }

    static bool is_type(const BoxHeader& b, const char t[5]) {
        return std::memcmp(b.type, t, 4) == 0;
    }

    bool parse_alac_config_bytes(const uint8_t* p, size_t len, AlacConfig& out) {
        if (len < 24) return false;
        AlacConfig c{};
        c.frame_length       = rd_u32_be(p + 0);
        c.compatible_version = p[4];
        c.bit_depth          = p[5];
        c.pb                 = p[6];
        c.mb                 = p[7];
        c.kb                 = p[8];
        c.num_channels       = p[9];
        c.max_run            = rd_u16_be(p + 10);
        c.max_frame_bytes    = rd_u32_be(p + 12);
        c.avg_bit_rate       = rd_u32_be(p + 16);
        c.sample_rate        = rd_u32_be(p + 20);
        if (c.compatible_version != 0) return false;
        if (c.frame_length == 0 || c.frame_length > 65536) return false;
        if (c.bit_depth != 16 && c.bit_depth != 20 && c.bit_depth != 24 && c.bit_depth != 32) return false;
        if (c.num_channels < 1 || c.num_channels > 8) return false;
        if (c.sample_rate < 8000 || c.sample_rate > 768000) return false;
        out = c;
        return true;
    }

    bool parse_stsd_for_alac(uint64_t body_off, uint64_t body_end, AlacConfig& out_cfg) {
        if (body_off + 8 > body_end) return false;
        const size_t sz = static_cast<size_t>(std::min<uint64_t>(body_end - body_off, 65536));
        std::vector<uint8_t> buf(sz);
        if (!cb_.seek(body_off) || !read_exact(buf.data(), sz)) return false;

        // FullBox: version/flags (4) + entry_count (4)
        const uint32_t entry_count = rd_u32_be(buf.data() + 4);
        size_t pos = 8;
        for (uint32_t e = 0; e < entry_count && pos + 8 <= sz; ++e) {
            const uint32_t entry_sz = rd_u32_be(buf.data() + pos);
            if (entry_sz < 8 || pos + entry_sz > sz) break;
            if (std::memcmp(buf.data() + pos + 4, "alac", 4) == 0 && entry_sz >= 36) {
                // AudioSampleEntry is 36 bytes (8B header + 28B fields).
                // Child box(es) start at pos + 36 (usually a 36-byte 'alac' FullBox containing 24B ALACSpecificConfig).
                size_t cpos = pos + 36;
                const size_t cend = pos + entry_sz;
                while (cpos + 8 <= cend) {
                    const uint32_t csz = rd_u32_be(buf.data() + cpos);
                    if (csz < 8 || cpos + csz > cend) break;
                    if (std::memcmp(buf.data() + cpos + 4, "alac", 4) == 0) {
                        // Standard ISO/Apple layout: 8B box header + 4B version/flags (0) + 24B ALACSpecificConfig
                        if (csz >= 36 && parse_alac_config_bytes(buf.data() + cpos + 12, csz - 12, out_cfg)) {
                            return true;
                        }
                        // Legacy variant without 4B version/flags
                        if (csz >= 32 && parse_alac_config_bytes(buf.data() + cpos + 8, csz - 8, out_cfg)) {
                            return true;
                        }
                    }
                    cpos += csz;
                }
                // Fallback: some non-standard muxers omit nested box header and place 24B config directly at +36
                if (entry_sz >= 36 + 24 && parse_alac_config_bytes(buf.data() + pos + 36, entry_sz - 36, out_cfg)) {
                    return true;
                }
            }
            pos += entry_sz;
        }
        return false;
    }

    bool parse_stbl(uint64_t stbl_off, uint64_t stbl_end) {
        AlacConfig found_cfg{};
        bool has_alac = false;
        std::vector<SttsEntry> stts;
        std::vector<StscEntry> stsc;
        uint32_t const_sample_size = 0;
        uint32_t stsz_count = 0;
        std::vector<uint32_t> sample_sizes;
        std::vector<uint64_t> chunk_offsets;

        uint64_t pos = stbl_off;
        int guard = 0;
        while (pos + 8 <= stbl_end && guard++ < 64) {
            BoxHeader b{};
            if (!read_box_header(pos, stbl_end, b)) break;
            if (is_type(b, "stsd")) {
                has_alac = parse_stsd_for_alac(b.body_offset, b.end, found_cfg);
            } else if (is_type(b, "stts")) {
                if (b.body_offset + 8 <= b.end) {
                    uint8_t h[8]{};
                    if (cb_.seek(b.body_offset) && read_exact(h, 8)) {
                        const uint32_t cnt = rd_u32_be(h + 4);
                        const uint64_t avail = (b.end - (b.body_offset + 8)) / 8;
                        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(cnt, std::min<uint64_t>(avail, 2000000)));
                        std::vector<uint8_t> raw(static_cast<size_t>(n) * 8);
                        if (read_exact(raw.data(), raw.size())) {
                            stts.resize(n);
                            for (uint32_t i = 0; i < n; ++i) {
                                stts[i] = {rd_u32_be(raw.data() + i * 8), rd_u32_be(raw.data() + i * 8 + 4)};
                            }
                        }
                    }
                }
            } else if (is_type(b, "stsc")) {
                if (b.body_offset + 8 <= b.end) {
                    uint8_t h[8]{};
                    if (cb_.seek(b.body_offset) && read_exact(h, 8)) {
                        const uint32_t cnt = rd_u32_be(h + 4);
                        const uint64_t avail = (b.end - (b.body_offset + 8)) / 12;
                        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(cnt, std::min<uint64_t>(avail, 2000000)));
                        std::vector<uint8_t> raw(static_cast<size_t>(n) * 12);
                        if (read_exact(raw.data(), raw.size())) {
                            stsc.resize(n);
                            for (uint32_t i = 0; i < n; ++i) {
                                stsc[i] = {
                                    rd_u32_be(raw.data() + i * 12),
                                    rd_u32_be(raw.data() + i * 12 + 4),
                                    rd_u32_be(raw.data() + i * 12 + 8)
                                };
                            }
                        }
                    }
                }
            } else if (is_type(b, "stsz")) {
                if (b.body_offset + 12 <= b.end) {
                    uint8_t h[12]{};
                    if (cb_.seek(b.body_offset) && read_exact(h, 12)) {
                        const_sample_size = rd_u32_be(h + 4);
                        stsz_count = rd_u32_be(h + 8);
                        if (const_sample_size == 0 && stsz_count > 0) {
                            const uint64_t avail = (b.end - (b.body_offset + 12)) / 4;
                            const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(stsz_count, std::min<uint64_t>(avail, 4000000)));
                            std::vector<uint8_t> raw(static_cast<size_t>(n) * 4);
                            if (read_exact(raw.data(), raw.size())) {
                                sample_sizes.resize(n);
                                for (uint32_t i = 0; i < n; ++i) {
                                    sample_sizes[i] = rd_u32_be(raw.data() + i * 4);
                                }
                            }
                        }
                    }
                }
            } else if (is_type(b, "stco")) {
                if (b.body_offset + 8 <= b.end) {
                    uint8_t h[8]{};
                    if (cb_.seek(b.body_offset) && read_exact(h, 8)) {
                        const uint32_t cnt = rd_u32_be(h + 4);
                        const uint64_t avail = (b.end - (b.body_offset + 8)) / 4;
                        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(cnt, std::min<uint64_t>(avail, 4000000)));
                        std::vector<uint8_t> raw(static_cast<size_t>(n) * 4);
                        if (read_exact(raw.data(), raw.size())) {
                            chunk_offsets.resize(n);
                            for (uint32_t i = 0; i < n; ++i) {
                                chunk_offsets[i] = rd_u32_be(raw.data() + i * 4);
                            }
                        }
                    }
                }
            } else if (is_type(b, "co64")) {
                if (b.body_offset + 8 <= b.end) {
                    uint8_t h[8]{};
                    if (cb_.seek(b.body_offset) && read_exact(h, 8)) {
                        const uint32_t cnt = rd_u32_be(h + 4);
                        const uint64_t avail = (b.end - (b.body_offset + 8)) / 8;
                        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(cnt, std::min<uint64_t>(avail, 4000000)));
                        std::vector<uint8_t> raw(static_cast<size_t>(n) * 8);
                        if (read_exact(raw.data(), raw.size())) {
                            chunk_offsets.resize(n);
                            for (uint32_t i = 0; i < n; ++i) {
                                chunk_offsets[i] = rd_u64_be(raw.data() + i * 8);
                            }
                        }
                    }
                }
            }
            if (b.end <= pos) break;
            pos = b.end;
        }

        if (!has_alac || stsz_count == 0 || chunk_offsets.empty() || stsc.empty()) return false;
        if (const_sample_size == 0 && sample_sizes.size() < stsz_count) return false;

        // Build per-packet frame counts from stts (defaulting to cfg.frame_length if missing)
        std::vector<uint32_t> pkt_frames;
        pkt_frames.reserve(stsz_count);
        for (const auto& e : stts) {
            const uint32_t dur = (e.delta > 0 && e.delta <= found_cfg.frame_length * 2) ? e.delta : found_cfg.frame_length;
            for (uint32_t k = 0; k < e.count && pkt_frames.size() < stsz_count; ++k) {
                pkt_frames.push_back(dur);
            }
        }
        while (pkt_frames.size() < stsz_count) {
            pkt_frames.push_back(found_cfg.frame_length);
        }

        // Expand stsc + chunk_offsets + sample_sizes into flat PacketEntry table
        packets_.clear();
        packets_.reserve(stsz_count);
        uint32_t sample_idx = 0;
        uint64_t frame_cursor = 0;
        const size_t num_chunks = chunk_offsets.size();

        for (size_t sc = 0; sc < stsc.size() && sample_idx < stsz_count; ++sc) {
            const uint32_t first_chunk_1 = stsc[sc].first_chunk;
            if (first_chunk_1 == 0) continue;
            const size_t start_chunk = static_cast<size_t>(first_chunk_1 - 1);
            const size_t end_chunk = (sc + 1 < stsc.size() && stsc[sc + 1].first_chunk > first_chunk_1)
                ? std::min(num_chunks, static_cast<size_t>(stsc[sc + 1].first_chunk - 1))
                : num_chunks;
            const uint32_t spc = stsc[sc].samples_per_chunk;
            for (size_t c = start_chunk; c < end_chunk && sample_idx < stsz_count; ++c) {
                uint64_t off = chunk_offsets[c];
                for (uint32_t s = 0; s < spc && sample_idx < stsz_count; ++s) {
                    const uint32_t sz = (const_sample_size != 0) ? const_sample_size : sample_sizes[sample_idx];
                    const uint32_t fc = pkt_frames[sample_idx];
                    packets_.push_back({off, sz, frame_cursor, fc});
                    off += sz;
                    frame_cursor += fc;
                    ++sample_idx;
                }
            }
        }

        if (packets_.empty()) return false;

        cfg_ = found_cfg;
        info_.sample_rate = cfg_.sample_rate;
        info_.channels = cfg_.num_channels;
        info_.bits_per_sample = cfg_.bit_depth;
        info_.total_frames = frame_cursor;
        info_.duration_sec = (cfg_.sample_rate > 0) ? (double(frame_cursor) / double(cfg_.sample_rate)) : 0.0;
        cur_packet_ = 0;
        cur_frame_ = 0;
        decoded_pos_ = 0;
        decoded_len_ = 0;
        is_open_ = true;
        return true;
    }

    bool parse_trak(uint64_t trak_off, uint64_t trak_end) {
        uint64_t pos = trak_off;
        int guard = 0;
        while (pos + 8 <= trak_end && guard++ < 64) {
            BoxHeader b{};
            if (!read_box_header(pos, trak_end, b)) break;
            if (is_type(b, "mdia")) {
                uint64_t mpos = b.body_offset;
                int mguard = 0;
                while (mpos + 8 <= b.end && mguard++ < 64) {
                    BoxHeader mb{};
                    if (!read_box_header(mpos, b.end, mb)) break;
                    if (is_type(mb, "minf")) {
                        uint64_t ipos = mb.body_offset;
                        int iguard = 0;
                        while (ipos + 8 <= mb.end && iguard++ < 64) {
                            BoxHeader ib{};
                            if (!read_box_header(ipos, mb.end, ib)) break;
                            if (is_type(ib, "stbl")) {
                                if (parse_stbl(ib.body_offset, ib.end)) return true;
                            }
                            if (ib.end <= ipos) break;
                            ipos = ib.end;
                        }
                    }
                    if (mb.end <= mpos) break;
                    mpos = mb.end;
                }
            }
            if (b.end <= pos) break;
            pos = b.end;
        }
        return false;
    }

    bool parse_moov(uint64_t moov_off, uint64_t moov_end) {
        uint64_t pos = moov_off;
        int guard = 0;
        while (pos + 8 <= moov_end && guard++ < 128) {
            BoxHeader b{};
            if (!read_box_header(pos, moov_end, b)) break;
            if (is_type(b, "trak")) {
                if (parse_trak(b.body_offset, b.end)) return true;
            }
            if (b.end <= pos) break;
            pos = b.end;
        }
        return false;
    }

    bool parse_mp4_container() {
        if (!cb_.seek(0)) return false;
        // Verify MP4/QuickTime signature at start (ftyp, moov, mdat, free, wide, skip)
        uint8_t first[12]{};
        if (!read_exact(first, 12)) return false;
        const bool looks_mp4 =
            std::memcmp(first + 4, "ftyp", 4) == 0 ||
            std::memcmp(first + 4, "moov", 4) == 0 ||
            std::memcmp(first + 4, "mdat", 4) == 0 ||
            std::memcmp(first + 4, "free", 4) == 0 ||
            std::memcmp(first + 4, "wide", 4) == 0;
        if (!looks_mp4) return false;

        constexpr uint64_t kMaxFile = 1ull << 60;
        uint64_t pos = 0;
        int guard = 0;
        while (guard++ < 128) {
            BoxHeader b{};
            if (!read_box_header(pos, kMaxFile, b)) break;
            if (is_type(b, "moov")) {
                if (parse_moov(b.body_offset, b.end)) return true;
            }
            if (b.end <= pos || b.end >= kMaxFile) break;
            pos = b.end;
        }
        return false;
    }

    // ---- ALAC Entropy & Prediction Core ----

    static uint32_t decode_scalar(BitReader& br, int k, int bps) {
        uint32_t x = br.read_unary_ones(9);
        if (x > 8) {
            // Escape: 9 consecutive 1-bits followed by raw bps-bit unsigned value
            return br.read_bits(bps);
        }
        if (k <= 1) {
            return x;
        }
        const uint32_t extrabits = br.peek_bits(k);
        const uint32_t m = (1u << k) - 1u;
        if (extrabits > 1) {
            br.skip_bits(static_cast<size_t>(k));
            return x * m + extrabits - 1u;
        }
        br.skip_bits(static_cast<size_t>(k - 1));
        return x * m;
    }

    void rice_decompress(BitReader& br, int32_t* out, uint32_t num_samples, int chan_bits, int pb_factor) const {
        uint32_t history = cfg_.mb;
        uint32_t sign_modifier = 0;
        const uint32_t history_mult = (static_cast<uint32_t>(cfg_.pb) * static_cast<uint32_t>(pb_factor)) >> 2;
        const int k_max = cfg_.kb;

        for (uint32_t i = 0; i < num_samples; ++i) {
            int k = floor_log2((history >> 9) + 3u);
            if (k > k_max) k = k_max;

            uint32_t x = decode_scalar(br, k, chan_bits);
            x += sign_modifier;
            sign_modifier = 0;

            int32_t val = static_cast<int32_t>((x + 1u) >> 1);
            if (x & 1u) val = -val;
            out[i] = val;

            // Update adaptive history
            if (x > 0xFFFFu) {
                history = 0xFFFFu;
            } else {
                history += x * history_mult - ((history * history_mult) >> 9);
            }

            // Zero-run decoding when history drops below 128
            if (history < 128u && i + 1 < num_samples) {
                int zk = clz32(history) - 24 + static_cast<int>((history + 16u) >> 6);
                if (zk > k_max) zk = k_max;
                if (zk < 1) zk = 1;
                const uint32_t block_size = decode_scalar(br, zk, 16);
                if (block_size > 0) {
                    const uint32_t run = std::min(block_size, num_samples - 1u - i);
                    for (uint32_t r = 0; r < run; ++r) {
                        out[++i] = 0;
                    }
                }
                if (block_size < 0xFFFFu) {
                    sign_modifier = 1;
                }
                history = 0;
            }
        }
    }

    static void lpc_prediction(
        const int32_t* err_buf,
        int32_t* out,
        uint32_t num_samples,
        int chan_bits,
        int16_t* coefs,
        int order,
        int quant
    ) {
        if (num_samples == 0) return;

        // Order 0: identity copy
        if (order == 0) {
            if (out != err_buf) std::memcpy(out, err_buf, num_samples * sizeof(int32_t));
            return;
        }

        // Order 31: simple 1st-order delta predictor
        if (order == 31) {
            out[0] = err_buf[0];
            for (uint32_t i = 1; i < num_samples; ++i) {
                out[i] = sign_extend(static_cast<uint32_t>(out[i - 1] + err_buf[i]), chan_bits);
            }
            return;
        }

        // Warmup: first (1 + order) samples use 1st-order delta
        out[0] = err_buf[0];
        const uint32_t warmup = std::min<uint32_t>(num_samples, static_cast<uint32_t>(order) + 1u);
        for (uint32_t i = 1; i < warmup; ++i) {
            out[i] = sign_extend(static_cast<uint32_t>(out[i - 1] + err_buf[i]), chan_bits);
        }

        const int64_t bias = (quant > 0) ? (int64_t(1) << (quant - 1)) : 0;

        for (uint32_t i = warmup; i < num_samples; ++i) {
            const int32_t top = out[i - static_cast<uint32_t>(order) - 1u];
            int64_t sum = bias;
            for (int j = 0; j < order; ++j) {
                sum += int64_t(out[i - 1u - static_cast<uint32_t>(j)] - top) * int64_t(coefs[j]);
            }
            int32_t err = err_buf[i];
            const int32_t predicted = top + static_cast<int32_t>(sum >> quant);
            out[i] = sign_extend(static_cast<uint32_t>(predicted + err), chan_bits);

            if (err > 0) {
                for (int j = 0; j < order && err > 0; ++j) {
                    const int cidx = order - 1 - j;
                    int32_t val = top - out[i - static_cast<uint32_t>(order) + static_cast<uint32_t>(j)];
                    const int32_t s = (val > 0) ? 1 : (val < 0 ? -1 : 0);
                    coefs[cidx] = static_cast<int16_t>(coefs[cidx] - s);
                    val *= s;
                    err -= (val >> quant) * (j + 1);
                }
            } else if (err < 0) {
                for (int j = 0; j < order && err < 0; ++j) {
                    const int cidx = order - 1 - j;
                    int32_t val = top - out[i - static_cast<uint32_t>(order) + static_cast<uint32_t>(j)];
                    const int32_t s = (val > 0) ? 1 : (val < 0 ? -1 : 0);
                    coefs[cidx] = static_cast<int16_t>(coefs[cidx] + s);
                    val *= -s; // <= 0, so arithmetic right shift matches Apple dp_dec.c floor rounding!
                    err -= (val >> quant) * (j + 1);
                }
            }
        }
    }

    bool decode_element(BitReader& br, int elem_ch, uint32_t& out_frames, std::vector<int32_t>& ch0, std::vector<int32_t>& ch1) {
        if (br.bits_left() < 20) return false;
        br.skip_bits(4);  // element_instance_tag
        br.skip_bits(12); // unused header bits
        const uint32_t has_size = br.read_bits(1);
        const uint32_t extra_bits_bytes = br.read_bits(2);
        const uint32_t is_uncompressed = br.read_bits(1);

        const uint32_t num_samples = has_size ? br.read_bits(32) : cfg_.frame_length;
        if (num_samples == 0 || num_samples > 65536) return false;

        ch0.resize(num_samples);
        if (elem_ch == 2) ch1.resize(num_samples);

        const int bit_depth = cfg_.bit_depth;

        if (is_uncompressed) {
            for (uint32_t i = 0; i < num_samples; ++i) {
                const uint32_t raw0 = (bit_depth <= 24)
                    ? br.read_bits(bit_depth)
                    : ((br.read_bits(16) << 16) | br.read_bits(16));
                ch0[i] = sign_extend(raw0, bit_depth);
                if (elem_ch == 2) {
                    const uint32_t raw1 = (bit_depth <= 24)
                        ? br.read_bits(bit_depth)
                        : ((br.read_bits(16) << 16) | br.read_bits(16));
                    ch1[i] = sign_extend(raw1, bit_depth);
                }
            }
            out_frames = num_samples;
            return true;
        }

        const uint32_t mix_bits = br.read_bits(8);
        const uint32_t mix_res = br.read_bits(8);

        int mode[2]{};
        int quant[2]{};
        int pb_factor[2]{};
        int order[2]{};
        int16_t coefs[2][32]{};

        for (int c = 0; c < elem_ch; ++c) {
            mode[c] = static_cast<int>(br.read_bits(4));
            quant[c] = static_cast<int>(br.read_bits(4));
            pb_factor[c] = static_cast<int>(br.read_bits(3));
            order[c] = static_cast<int>(br.read_bits(5));
            for (int j = 0; j < order[c]; ++j) {
                coefs[c][j] = static_cast<int16_t>(br.read_bits(16));
            }
        }

        const int shift_bits = static_cast<int>(extra_bits_bytes) * 8;
        if (shift_bits >= bit_depth) return false;

        if (shift_bits > 0) {
            extra0_.resize(num_samples);
            if (elem_ch == 2) extra1_.resize(num_samples);
            for (uint32_t i = 0; i < num_samples; ++i) {
                extra0_[i] = br.read_bits(shift_bits);
                if (elem_ch == 2) extra1_[i] = br.read_bits(shift_bits);
            }
        }

        int chan_bits = bit_depth - shift_bits + ((elem_ch == 2) ? 1 : 0);
        if (chan_bits > 32) chan_bits = 32;

        err_buf_.resize(num_samples);
        for (int c = 0; c < elem_ch; ++c) {
            rice_decompress(br, err_buf_.data(), num_samples, chan_bits, pb_factor[c]);
            int32_t* dst = (c == 0) ? ch0.data() : ch1.data();
            if (mode[c] == 15) {
                // Mode 15: first-order delta followed by standard LPC prediction (or vice-versa per Apple ALAC spec:
                // Apple ALACDecoder.cpp runs unpc_block(..., 31, ...) THEN unpc_block(..., order, ...))
                tmp_buf_.resize(num_samples);
                lpc_prediction(err_buf_.data(), tmp_buf_.data(), num_samples, chan_bits, nullptr, 31, 0);
                lpc_prediction(tmp_buf_.data(), dst, num_samples, chan_bits, coefs[c], order[c], quant[c]);
            } else {
                lpc_prediction(err_buf_.data(), dst, num_samples, chan_bits, coefs[c], order[c], quant[c]);
            }
        }

        // Stereo decorrelation (unmix)
        if (elem_ch == 2 && mix_res != 0) {
            const int32_t weight = static_cast<int32_t>(mix_res);
            for (uint32_t i = 0; i < num_samples; ++i) {
                const int32_t u = ch0[i];
                const int32_t v = ch1[i];
                const int32_t r = u - ((v * weight) >> mix_bits);
                const int32_t l = r + v;
                ch0[i] = l;
                ch1[i] = r;
            }
        }

        // Recombine shifted extra LSBs (for 20 / 24 / 32-bit lossless)
        if (shift_bits > 0) {
            for (uint32_t i = 0; i < num_samples; ++i) {
                const uint32_t l = (static_cast<uint32_t>(ch0[i]) << shift_bits) | extra0_[i];
                ch0[i] = sign_extend(l, bit_depth);
                if (elem_ch == 2) {
                    const uint32_t r = (static_cast<uint32_t>(ch1[i]) << shift_bits) | extra1_[i];
                    ch1[i] = sign_extend(r, bit_depth);
                }
            }
        } else {
            for (uint32_t i = 0; i < num_samples; ++i) {
                ch0[i] = sign_extend(static_cast<uint32_t>(ch0[i]), bit_depth);
                if (elem_ch == 2) {
                    ch1[i] = sign_extend(static_cast<uint32_t>(ch1[i]), bit_depth);
                }
            }
        }

        out_frames = num_samples;
        return true;
    }

    bool decode_next_packet() {
        if (cur_packet_ >= packets_.size()) return false;
        const auto& pkt = packets_[cur_packet_++];
        if (pkt.size == 0 || pkt.size > 4u * 1024u * 1024u) return false;

        pkt_buf_.resize(pkt.size);
        if (!cb_.seek(pkt.offset) || !read_exact(pkt_buf_.data(), pkt.size)) return false;

        BitReader br(pkt_buf_.data(), pkt_buf_.size());
        bool got_stereo_pair = false;
        bool got_mono = false;
        uint32_t frames = 0;
        std::vector<int32_t> tmp0, tmp1;

        while (br.bits_left() >= 3) {
            const uint32_t tag = br.read_bits(3);
            if (tag == 7u) break; // ID_END

            if (tag == 0u || tag == 3u) { // ID_SCE or ID_LFE
                uint32_t n = 0;
                if (!decode_element(br, 1, n, tmp0, tmp1)) return false;
                if (!got_stereo_pair && !got_mono) {
                    decoded_l_ = tmp0;
                    decoded_r_ = tmp0;
                    frames = n;
                    got_mono = true;
                }
            } else if (tag == 1u) { // ID_CPE (Stereo pair)
                uint32_t n = 0;
                if (!decode_element(br, 2, n, tmp0, tmp1)) return false;
                if (!got_stereo_pair) {
                    decoded_l_ = tmp0;
                    decoded_r_ = tmp1;
                    frames = n;
                    got_stereo_pair = true;
                }
            } else if (tag == 4u) { // ID_DSE (Data Stream Element - skip)
                if (br.bits_left() < 13) break;
                br.skip_bits(4); // instance tag
                const uint32_t align_flag = br.read_bits(1);
                uint32_t count = br.read_bits(8);
                if (count == 255u) count += br.read_bits(8);
                if (align_flag) br.align_byte();
                br.skip_bits(static_cast<size_t>(count) * 8u);
            } else if (tag == 6u) { // ID_FIL (Fill Element - skip)
                if (br.bits_left() < 4) break;
                uint32_t count = br.read_bits(4);
                if (count == 15u) count += br.read_bits(8) - 1u;
                br.skip_bits(static_cast<size_t>(count) * 8u);
            } else {
                break;
            }
        }

        if (!got_stereo_pair && !got_mono) return false;
        decoded_pos_ = 0;
        decoded_len_ = frames;
        return true;
    }

    StreamCallbacks cb_{};
    bool is_open_ = false;
    Info info_{};
    AlacConfig cfg_{};
    std::vector<PacketEntry> packets_;
    std::vector<uint8_t> pkt_buf_;
    std::vector<int32_t> decoded_l_;
    std::vector<int32_t> decoded_r_;
    std::vector<int32_t> err_buf_;
    std::vector<int32_t> tmp_buf_;
    std::vector<uint32_t> extra0_;
    std::vector<uint32_t> extra1_;
    size_t decoded_pos_ = 0;
    size_t decoded_len_ = 0;
    size_t cur_packet_ = 0;
    uint64_t cur_frame_ = 0;
};

} // namespace dsd
