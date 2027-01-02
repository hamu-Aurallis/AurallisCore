#pragma once

#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "theme.hpp"

namespace aurallis {

struct TrackInfo {
    std::wstring file_path;
    std::wstring title;
    std::wstring artist;
    std::wstring album;
    int track_number = 0;
    double duration_sec = 0.0;
    int sample_rate = 0;
    int bit_depth = 0;
    int bitrate_kbps = 0;
    std::wstring codec;
    std::wstring cue_path;       // Non-empty for CUE tracks (.cue file path or backing file for embedded CUE)
    double cue_start_sec = 0.0;  // Start offset in backing audio file
    double cue_end_sec = 0.0;    // End offset in backing audio file (<= 0 means play to EOF)
    bool is_cue_track = false;

    std::wstring TrackId() const {
        if (!is_cue_track) return file_path;
        const std::wstring& base = cue_path.empty() ? file_path : cue_path;
        return base + L"#track=" + std::to_wstring(track_number);
    }

    bool IsDsd() const {
        return sample_rate >= 1000000 || codec == L"DSF" || codec == L"DFF";
    }

    bool IsHiRes() const {
        if (IsDsd()) return true;
        if (sample_rate > 48000) return true;
        if (bit_depth >= 24) return true;
        return false;
    }

    std::wstring FormatBadge(bool include_bitrate = false) const {
        std::wstring out;
        auto append = [&](const std::wstring& s) {
            if (s.empty()) return;
            if (!out.empty()) out += L" · ";
            out += s;
        };
        append(codec);
        if (bit_depth > 1) append(std::to_wstring(bit_depth) + L"-bit");
        if (sample_rate > 0) {
            wchar_t buf[32];
            if (sample_rate >= 1000000)
                std::swprintf(buf, 32, L"%.2f MHz", sample_rate / 1000000.0);
            else if (sample_rate % 1000 == 0)
                std::swprintf(buf, 32, L"%d kHz", sample_rate / 1000);
            else
                std::swprintf(buf, 32, L"%.1f kHz", sample_rate / 1000.0);
            append(buf);
        }
        if (include_bitrate && bitrate_kbps > 0) {
            append(std::to_wstring(bitrate_kbps) + L" kbps");
        }
        return out;
    }

    static std::wstring FormatTime(double sec) {
        if (sec < 0.0 || !std::isfinite(sec)) sec = 0.0;
        int total = static_cast<int>(std::floor(sec + 0.001));
        int h = total / 3600;
        int m = (total % 3600) / 60;
        int s = total % 60;
        wchar_t buf[32];
        if (h > 0) std::swprintf(buf, 32, L"%d:%02d:%02d", h, m, s);
        else std::swprintf(buf, 32, L"%02d:%02d", m, s);
        return buf;
    }
};

namespace audio_tags {

inline bool IsCueFile(const std::filesystem::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext == L".cue";
}

inline std::wstring NormPathKey(const std::wstring& p) {
    std::wstring s = p;
    for (auto& c : s) {
        if (c == L'/') c = L'\\';
        c = static_cast<wchar_t>(towlower(c));
    }
    return s;
}

inline bool IsSupportedAudio(const std::filesystem::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext == L".flac" || ext == L".wav" || ext == L".wave" || ext == L".dsf" || ext == L".dff" ||
           ext == L".aif" || ext == L".aiff" || ext == L".aifc" || ext == L".mp3" ||
           ext == L".m4a" || ext == L".mp4" || ext == L".aac" || ext == L".wma" ||
           ext == L".ogg" || ext == L".opus";
}

// =========================================================================
// Corrupted '????' Tag Detection & Path-Based Auto-Healing (Multi-Disc Aware)
// =========================================================================
inline std::wstring TrimWideStr(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (iswspace(s[a]) || s[a] == 0xFEFF || s[a] == L'\0')) ++a;
    size_t b = s.size();
    while (b > a && (iswspace(s[b - 1]) || s[b - 1] == L'\0')) --b;
    return s.substr(a, b - a);
}

// Detects tags whose non-ASCII characters (e.g. Japanese) were destroyed into literal '?' (0x3F)
// during ISO-8859-1 / ANSI ID3v2/ID3v1 ripping (e.g. "????" or "???!????? (BGM Version)"),
// while preserving legitimate single-'?' titles such as "Why Don't You Be a Cinderella? (M33A)".
inline bool IsCorruptedQuestionTag(const std::wstring& raw) {
    std::wstring s = TrimWideStr(raw);
    if (s.empty()) return false;
    if (s.find(static_cast<wchar_t>(0xFFFD)) != std::wstring::npos) return true;

    int q_count = 0;
    bool has_non_q_word_char = false;
    for (wchar_t c : s) {
        if (c == L'?') {
            ++q_count;
        } else if (!iswspace(c) &&
                   std::wcschr(L"/-_.,!()[]:;~・", c) == nullptr) {
            has_non_q_word_char = true;
        }
    }
    if (q_count == 0) return false;
    if (!has_non_q_word_char && q_count >= 2) return true;
    if (s.find(L"???") != std::wstring::npos) return true;
    if (s.find(L"??") != std::wstring::npos && q_count >= 3) return true;
    return false;
}

inline void AssignTagSmart(std::wstring& dst, const std::wstring& raw) {
    std::wstring s = TrimWideStr(raw);
    if (s.empty() || _wcsicmp(s.c_str(), L"<unknown>") == 0) return;
    const bool new_bad = IsCorruptedQuestionTag(s);
    if (!new_bad) {
        dst = std::move(s);
    } else if (dst.empty()) {
        // Keep corrupted marker only when empty so HealTrackMetadata triggers path-based recovery
        dst = std::move(s);
    }
}

inline void AssignTagIfEmptySmart(std::wstring& dst, const std::wstring& raw) {
    std::wstring s = TrimWideStr(raw);
    if (s.empty() || _wcsicmp(s.c_str(), L"<unknown>") == 0) return;
    if (dst.empty() || (IsCorruptedQuestionTag(dst) && !IsCorruptedQuestionTag(s))) {
        dst = std::move(s);
    }
}

inline std::wstring CleanFilenameTitle(const std::filesystem::path& path) {
    std::wstring stem = TrimWideStr(path.stem().wstring());
    if (stem.empty()) return L"";
    // Strip leading track number: ^\s*\d{1,3}\s*[.\-_\s]+\s*(.+)$
    size_t i = 0;
    while (i < stem.size() && iswspace(stem[i])) ++i;
    size_t d0 = i;
    while (i < stem.size() && stem[i] >= L'0' && stem[i] <= L'9' && (i - d0) < 3) ++i;
    if (i > d0 && i < stem.size()) {
        size_t s0 = i;
        while (i < stem.size() && (stem[i] == L'.' || stem[i] == L'-' || stem[i] == L'_' || iswspace(stem[i]))) ++i;
        if (i > s0 && i < stem.size()) {
            std::wstring rest = TrimWideStr(stem.substr(i));
            if (!rest.empty()) return rest;
        }
    }
    return stem;
}

inline bool IsMultiDiscFolderName(const std::wstring& seg) {
    std::wstring s = TrimWideStr(seg);
    if (s.size() < 3 || s.size() > 16) return false;
    std::wstring lo;
    lo.reserve(s.size());
    for (wchar_t c : s) lo.push_back(static_cast<wchar_t>(towlower(c)));
    size_t p = 0;
    if (lo.rfind(L"disc", 0) == 0 || lo.rfind(L"disk", 0) == 0) p = 4;
    else if (lo.rfind(L"cd", 0) == 0) p = 2;
    else return false;
    while (p < lo.size() && iswspace(lo[p])) ++p;
    size_t d0 = p;
    while (p < lo.size() && lo[p] >= L'0' && lo[p] <= L'9') ++p;
    if (p == d0) return false;
    if (p < lo.size() && lo[p] >= L'a' && lo[p] <= L'z') ++p;
    return p == lo.size();
}

inline void InferAlbumAndArtistFromPath(const std::filesystem::path& file_path,
                                        const std::wstring& known_album,
                                        std::wstring& out_album,
                                        std::wstring& out_artist) {
    std::vector<std::wstring> segs;
    std::filesystem::path cur = file_path.parent_path();
    for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
        std::wstring fn = TrimWideStr(cur.filename().wstring());
        if (fn.empty() || fn == L"\\" || fn == L"/" || (fn.size() == 2 && fn[1] == L':')) break;
        segs.push_back(fn);
        auto parent = cur.parent_path();
        if (parent == cur) break;
        cur = parent;
    }
    // segs[0] is immediate parent folder, segs[1] is grandparent, etc.
    // Skip trailing multi-disc folders (e.g. "DISC 1", "CD 2", "Disk 03").
    size_t idx = 0;
    while (idx < segs.size() && IsMultiDiscFolderName(segs[idx])) ++idx;

    std::wstring clean_known = TrimWideStr(known_album);
    if (!clean_known.empty() && !IsCorruptedQuestionTag(clean_known)) {
        out_album = clean_known;
    } else if (idx < segs.size()) {
        out_album = segs[idx];
    } else {
        out_album.clear();
    }

    auto is_generic_root = [](const std::wstring& s) -> bool {
        return _wcsicmp(s.c_str(), L"music") == 0 ||
               _wcsicmp(s.c_str(), L"users") == 0 ||
               _wcsicmp(s.c_str(), L"downloads") == 0 ||
               _wcsicmp(s.c_str(), L"desktop") == 0 ||
               _wcsicmp(s.c_str(), L"documents") == 0 ||
               s == L"ミュージック" || s == L"音楽" || s == L"端末ライブラリ";
    };

    out_artist.clear();
    for (size_t k = idx; k < segs.size(); ++k) {
        if (!out_album.empty() && _wcsicmp(segs[k].c_str(), out_album.c_str()) == 0) continue;
        if (is_generic_root(segs[k])) continue;
        out_artist = segs[k];
        break;
    }
}

inline void HealTrackMetadata(TrackInfo& t) {
    const bool bad_title = t.title.empty() || IsCorruptedQuestionTag(t.title);
    const bool bad_artist = IsCorruptedQuestionTag(t.artist);
    const bool bad_album = IsCorruptedQuestionTag(t.album);
    const bool missing_album = t.album.empty();
    if (!bad_title && !bad_artist && !bad_album && !missing_album) return;

    std::wstring inf_album, inf_artist;
    InferAlbumAndArtistFromPath(t.file_path, bad_album ? L"" : t.album, inf_album, inf_artist);

    if (bad_title && !t.is_cue_track) {
        std::wstring clean = CleanFilenameTitle(t.file_path);
        if (!clean.empty()) t.title = std::move(clean);
    }
    if (bad_album || missing_album) {
        if (!inf_album.empty()) t.album = inf_album;
    }
    if (bad_artist) {
        t.artist = inf_artist;
    }
}

inline std::wstring DecodeSmartBytes(const uint8_t* data, size_t len) {
    while (len > 0 && data[len - 1] == 0) --len;
    if (len == 0) return L"";
    // UTF-8 BOM
    if (len >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
        data += 3; len -= 3;
    }
    // UTF-16 BOM
    if (len >= 2 && ((data[0] == 0xFF && data[1] == 0xFE) || (data[0] == 0xFE && data[1] == 0xFF))) {
        bool be = (data[0] == 0xFE);
        std::wstring w;
        for (size_t i = 2; i + 1 < len; i += 2) {
            wchar_t ch = be ? static_cast<wchar_t>((data[i] << 8) | data[i + 1])
                            : static_cast<wchar_t>(data[i] | (data[i + 1] << 8));
            if (ch == 0) break;
            w.push_back(ch);
        }
        return w;
    }
    auto try_cp = [&](UINT cp, DWORD flags) -> std::wstring {
        int n = MultiByteToWideChar(cp, flags, reinterpret_cast<const char*>(data), static_cast<int>(len), nullptr, 0);
        if (n <= 0) return L"";
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(cp, flags, reinterpret_cast<const char*>(data), static_cast<int>(len), out.data(), n);
        while (!out.empty() && out.back() == L'\0') out.pop_back();
        return out;
    };
    if (auto u8 = try_cp(CP_UTF8, MB_ERR_INVALID_CHARS); !u8.empty()) return u8;
    if (auto sj = try_cp(932, MB_ERR_INVALID_CHARS); !sj.empty()) return sj;
    return try_cp(1252, 0);
}

inline uint16_t ReadBe16(const uint8_t* p) {
    return static_cast<uint16_t>((uint16_t(p[0]) << 8) | uint16_t(p[1]));
}
inline uint32_t ReadBe32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
inline uint64_t ReadBe64(const uint8_t* p) {
    return (uint64_t(ReadBe32(p)) << 32) | uint64_t(ReadBe32(p + 4));
}
inline uint32_t ReadLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint64_t ReadLe64(const uint8_t* p) {
    return uint64_t(ReadLe32(p)) | (uint64_t(ReadLe32(p + 4)) << 32);
}

inline void ParseId3v2At(std::ifstream& f, std::streamoff offset, TrackInfo& t, std::vector<uint8_t>* art_out,
                         uint32_t* out_tag_total = nullptr, std::wstring* lyrics_out = nullptr) {
    uint8_t hdr[10]{};
    f.clear();
    f.seekg(offset);
    if (!f.read(reinterpret_cast<char*>(hdr), 10)) return;
    if (std::memcmp(hdr, "ID3", 3) != 0) return;
    uint8_t ver = hdr[3];
    uint32_t tag_size = ((hdr[6] & 0x7Fu) << 21) | ((hdr[7] & 0x7Fu) << 14) |
                        ((hdr[8] & 0x7Fu) << 7) | (hdr[9] & 0x7Fu);
    if (out_tag_total) *out_tag_total = 10u + tag_size + ((hdr[5] & 0x10u) ? 10u : 0u);
    if (tag_size > 16 * 1024 * 1024) tag_size = 16 * 1024 * 1024;
    std::vector<uint8_t> buf(tag_size);
    if (!f.read(reinterpret_cast<char*>(buf.data()), tag_size)) return;

    auto decode_enc = [](uint8_t enc, const uint8_t* p, size_t n) -> std::wstring {
        if (n == 0) return L"";
        if (enc == 2) {
            std::wstring w;
            for (size_t i = 0; i + 1 < n; i += 2) {
                wchar_t c = static_cast<wchar_t>((p[i] << 8) | p[i + 1]);
                if (c == 0) break;
                w.push_back(c);
            }
            return w;
        }
        return DecodeSmartBytes(p, n);
    };

    size_t pos = 0;
    while (pos + 10 <= buf.size()) {
        if (buf[pos] == 0) break;
        std::string id(reinterpret_cast<const char*>(&buf[pos]), 4);
        uint32_t fsz = (ver == 4)
            ? (((buf[pos + 4] & 0x7Fu) << 21) | ((buf[pos + 5] & 0x7Fu) << 14) |
               ((buf[pos + 6] & 0x7Fu) << 7) | (buf[pos + 7] & 0x7Fu))
            : ReadBe32(&buf[pos + 4]);
        pos += 10;
        if (fsz == 0 || pos + fsz > buf.size()) break;

        auto decode_text = [&]() -> std::wstring {
            if (fsz <= 1) return L"";
            return decode_enc(buf[pos], &buf[pos + 1], fsz - 1);
        };

        if (id == "TIT2") { AssignTagSmart(t.title, decode_text()); }
        else if (id == "TPE1") { AssignTagSmart(t.artist, decode_text()); }
        else if (id == "TPE2") { AssignTagIfEmptySmart(t.artist, decode_text()); }
        else if (id == "TALB") { AssignTagSmart(t.album, decode_text()); }
        else if (id == "TRCK") {
            auto v = decode_text();
            try { t.track_number = std::stoi(v); } catch (...) {}
        } else if (id == "USLT" && lyrics_out && lyrics_out->empty() && fsz > 5) {
            uint8_t enc = buf[pos];
            size_t q = pos + 4; // skip encoding (1) + language (3)
            if (enc == 1 || enc == 2) {
                while (q + 1 < pos + fsz && !(buf[q] == 0 && buf[q + 1] == 0)) q += 2;
                q += 2;
            } else {
                while (q < pos + fsz && buf[q] != 0) ++q;
                q += 1;
            }
            if (q < pos + fsz) {
                std::wstring lyr = TrimWideStr(decode_enc(enc, &buf[q], pos + fsz - q));
                if (!lyr.empty()) *lyrics_out = std::move(lyr);
            }
        } else if (id == "TXXX" && lyrics_out && lyrics_out->empty() && fsz > 2) {
            uint8_t enc = buf[pos];
            size_t q = pos + 1;
            size_t desc_start = q;
            if (enc == 1 || enc == 2) {
                while (q + 1 < pos + fsz && !(buf[q] == 0 && buf[q + 1] == 0)) q += 2;
                std::wstring desc = decode_enc(enc, &buf[desc_start], q - desc_start);
                q += 2;
                if (q < pos + fsz && (_wcsicmp(desc.c_str(), L"LYRICS") == 0 ||
                                      _wcsicmp(desc.c_str(), L"UNSYNCEDLYRICS") == 0 ||
                                      _wcsicmp(desc.c_str(), L"SYNCEDLYRICS") == 0)) {
                    std::wstring lyr = TrimWideStr(decode_enc(enc, &buf[q], pos + fsz - q));
                    if (!lyr.empty()) *lyrics_out = std::move(lyr);
                }
            } else {
                while (q < pos + fsz && buf[q] != 0) ++q;
                std::wstring desc = decode_enc(enc, &buf[desc_start], q - desc_start);
                q += 1;
                if (q < pos + fsz && (_wcsicmp(desc.c_str(), L"LYRICS") == 0 ||
                                      _wcsicmp(desc.c_str(), L"UNSYNCEDLYRICS") == 0 ||
                                      _wcsicmp(desc.c_str(), L"SYNCEDLYRICS") == 0)) {
                    std::wstring lyr = TrimWideStr(decode_enc(enc, &buf[q], pos + fsz - q));
                    if (!lyr.empty()) *lyrics_out = std::move(lyr);
                }
            }
        } else if (id == "APIC" && art_out && art_out->empty() && fsz > 16) {
            uint8_t enc = buf[pos];
            size_t q = pos + 1;
            while (q < pos + fsz && buf[q] != 0) ++q; // mime
            q += 2; // null + pic type
            if (enc == 1 || enc == 2) {
                while (q + 1 < pos + fsz && !(buf[q] == 0 && buf[q + 1] == 0)) q += 2;
                q += 2;
            } else {
                while (q < pos + fsz && buf[q] != 0) ++q;
                q += 1;
            }
            if (q < pos + fsz) {
                art_out->assign(&buf[q], &buf[pos + fsz]);
            }
        }
        pos += fsz;
    }
}

inline void ParseMp3(std::ifstream& f, uint64_t file_size, TrackInfo& t, std::vector<uint8_t>* art_out,
                     std::wstring* lyrics_out = nullptr) {
    uint32_t tag_bytes = 0;
    ParseId3v2At(f, 0, t, art_out, &tag_bytes, lyrics_out);
    f.clear();
    f.seekg(static_cast<std::streamoff>(tag_bytes));
    uint8_t probe[4096]{};
    f.read(reinterpret_cast<char*>(probe), sizeof(probe));
    size_t got = static_cast<size_t>(f.gcount());
    static constexpr int kBrV1L3[16] = { 0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0 };
    static constexpr int kBrV2L3[16] = { 0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0 };
    static constexpr int kSrV1[4] = { 44100,48000,32000,0 };
    static constexpr int kSrV2[4] = { 22050,24000,16000,0 };
    for (size_t i = 0; i + 4 <= got; ++i) {
        if (probe[i] == 0xFF && (probe[i + 1] & 0xE0) == 0xE0) {
            int ver_bits = (probe[i + 1] >> 3) & 3;
            int layer = (probe[i + 1] >> 1) & 3;
            int br_idx = (probe[i + 2] >> 4) & 0xF;
            int sr_idx = (probe[i + 2] >> 2) & 3;
            if (ver_bits == 1 || layer == 0 || br_idx == 0 || br_idx == 15 || sr_idx == 3) continue;
            bool v1 = (ver_bits == 3);
            int br = v1 ? kBrV1L3[br_idx] : kBrV2L3[br_idx];
            int sr = v1 ? kSrV1[sr_idx] : kSrV2[sr_idx];
            if (br > 0 && sr > 0) {
                t.sample_rate = sr;
                t.bitrate_kbps = br;
                if (file_size > tag_bytes) {
                    t.duration_sec = double(file_size - tag_bytes) * 8.0 / (double(br) * 1000.0);
                }
                break;
            }
        }
    }
}

inline void ParseMp4Boxes(std::ifstream& f, uint64_t start, uint64_t end, int depth,
                          TrackInfo& t, std::vector<uint8_t>* art_out, std::wstring* lyrics_out = nullptr) {
    if (depth > 8 || start + 8 > end) return;
    uint64_t pos = start;
    while (pos + 8 <= end) {
        f.clear();
        f.seekg(static_cast<std::streamoff>(pos));
        uint8_t hdr[8]{};
        if (!f.read(reinterpret_cast<char*>(hdr), 8)) break;
        uint64_t sz = ReadBe32(hdr);
        uint64_t hdr_len = 8;
        if (sz == 1 && pos + 16 <= end) {
            uint8_t ext[8]{};
            if (!f.read(reinterpret_cast<char*>(ext), 8)) break;
            sz = ReadBe64(ext);
            hdr_len = 16;
        } else if (sz == 0) {
            sz = end - pos;
        }
        if (sz < hdr_len || pos + sz > end) break;

        uint64_t body = pos + hdr_len;
        uint64_t body_len = sz - hdr_len;
        const char* tp = reinterpret_cast<const char*>(hdr + 4);

        auto is4 = [&](const char* s) { return std::memcmp(tp, s, 4) == 0; };
        if (is4("moov") || is4("trak") || is4("mdia") || is4("minf") || is4("stbl") || is4("udta") || is4("ilst")) {
            ParseMp4Boxes(f, body, pos + sz, depth + 1, t, art_out, lyrics_out);
        } else if (is4("meta") && body_len > 4) {
            // FullBox: 4-byte version/flags followed by child boxes (ilst)
            ParseMp4Boxes(f, body + 4, pos + sz, depth + 1, t, art_out, lyrics_out);
        } else if (is4("mvhd") && body_len >= 20 && t.duration_sec <= 0.0) {
            uint8_t b[32]{};
            size_t rn = static_cast<size_t>(std::min<uint64_t>(body_len, sizeof(b)));
            f.seekg(static_cast<std::streamoff>(body));
            if (f.read(reinterpret_cast<char*>(b), static_cast<std::streamsize>(rn))) {
                if (b[0] == 0 && rn >= 20) {
                    uint32_t ts = ReadBe32(&b[12]), dur = ReadBe32(&b[16]);
                    if (ts > 0) t.duration_sec = double(dur) / double(ts);
                } else if (b[0] == 1 && rn >= 32) {
                    uint32_t ts = ReadBe32(&b[20]); uint64_t dur = ReadBe64(&b[24]);
                    if (ts > 0) t.duration_sec = double(dur) / double(ts);
                }
            }
        } else if (is4("stsd") && body_len >= 36) {
            uint8_t b[64]{};
            size_t rn = static_cast<size_t>(std::min<uint64_t>(body_len, sizeof(b)));
            f.seekg(static_cast<std::streamoff>(body));
            if (f.read(reinterpret_cast<char*>(b), static_cast<std::streamsize>(rn)) && rn >= 44) {
                // stsd FullBox(4) + entry_count(4) + entry_size(4) + format(4) + AudioSampleEntry
                const char* fmt = reinterpret_cast<const char*>(&b[12]);
                if (std::memcmp(fmt, "alac", 4) == 0 || std::memcmp(fmt, "mp4a", 4) == 0 ||
                    std::memcmp(fmt, "fLaC", 4) == 0) {
                    if (std::memcmp(fmt, "alac", 4) == 0) t.codec = L"ALAC";
                    else if (std::memcmp(fmt, "mp4a", 4) == 0 && t.codec == L"M4A") t.codec = L"M4A";
                    uint16_t ssize = ReadBe16(&b[26]);
                    uint32_t sr_fixed = ReadBe32(&b[32]);
                    int sr = static_cast<int>(sr_fixed >> 16);
                    if (sr >= 8000 && sr <= 384000) t.sample_rate = sr;
                    if (ssize == 16 || ssize == 24 || ssize == 32) t.bit_depth = ssize;
                    // Check ALAC magic cookie for true 24-bit depth and high sample rate
                    if (std::memcmp(fmt, "alac", 4) == 0 && body_len >= 68) {
                        uint8_t al[36]{};
                        f.seekg(static_cast<std::streamoff>(body + 44));
                        if (f.read(reinterpret_cast<char*>(al), sizeof(al))) {
                            // inner alac box: size(4)+'alac'(4)+ver(4)+frameLen(4)+compat(1)+bitDepth(1)...+sr(4 at +32)
                            if (std::memcmp(&al[4], "alac", 4) == 0) {
                                int bd = al[17];
                                uint32_t asr = ReadBe32(&al[32]);
                                if (bd == 16 || bd == 24 || bd == 32) t.bit_depth = bd;
                                if (asr >= 8000 && asr <= 384000) t.sample_rate = static_cast<int>(asr);
                            }
                        }
                    }
                }
            }
        } else if (depth >= 2 && (is4("\xA9" "nam") || is4("\xA9" "ART") || is4("\xA9" "alb") || is4("\xA9" "lyr") || is4("trkn") || is4("covr"))) {
            // Find nested 'data' atom inside this ilst item
            uint64_t ip = body;
            while (ip + 16 <= pos + sz) {
                f.seekg(static_cast<std::streamoff>(ip));
                uint8_t dh[16]{};
                if (!f.read(reinterpret_cast<char*>(dh), 16)) break;
                uint64_t dsz = ReadBe32(dh);
                if (dsz < 16 || ip + dsz > pos + sz) break;
                if (std::memcmp(dh + 4, "data", 4) == 0) {
                    uint64_t plen = dsz - 16;
                    if (is4("covr")) {
                        if (art_out && art_out->empty() && plen > 32 && plen < 12 * 1024 * 1024) {
                            art_out->resize(static_cast<size_t>(plen));
                            f.read(reinterpret_cast<char*>(art_out->data()), static_cast<std::streamsize>(plen));
                        }
                    } else if (is4("\xA9" "lyr")) {
                        if (lyrics_out && lyrics_out->empty() && plen > 0 && plen < 512 * 1024) {
                            std::vector<uint8_t> tb(static_cast<size_t>(plen));
                            if (f.read(reinterpret_cast<char*>(tb.data()), static_cast<std::streamsize>(plen))) {
                                std::wstring lyr = TrimWideStr(DecodeSmartBytes(tb.data(), tb.size()));
                                if (!lyr.empty()) *lyrics_out = std::move(lyr);
                            }
                        }
                    } else if (is4("trkn")) {
                        if (plen >= 4) {
                            uint8_t tb[8]{};
                            f.read(reinterpret_cast<char*>(tb), static_cast<std::streamsize>(std::min<uint64_t>(plen, 8)));
                            t.track_number = ReadBe16(&tb[2]);
                        }
                    } else if (plen > 0 && plen < 4096) {
                        std::vector<uint8_t> tb(static_cast<size_t>(plen));
                        if (f.read(reinterpret_cast<char*>(tb.data()), static_cast<std::streamsize>(plen))) {
                            std::wstring wv = DecodeSmartBytes(tb.data(), tb.size());
                            if (is4("\xA9" "nam")) AssignTagSmart(t.title, wv);
                            else if (is4("\xA9" "ART")) AssignTagSmart(t.artist, wv);
                            else if (is4("\xA9" "alb")) AssignTagSmart(t.album, wv);
                        }
                    }
                    break;
                }
                ip += dsz;
            }
        }
        pos += sz;
    }
}

inline void ParseMp4(std::ifstream& f, uint64_t file_size, TrackInfo& t, std::vector<uint8_t>* art_out,
                     std::wstring* lyrics_out = nullptr) {
    ParseMp4Boxes(f, 0, file_size, 0, t, art_out, lyrics_out);
}

inline void ParseFlac(std::ifstream& f, TrackInfo& t, std::vector<uint8_t>* art_out,
                      uint64_t* audio_start_out = nullptr, std::wstring* embedded_cue_out = nullptr,
                      std::wstring* lyrics_out = nullptr) {
    char magic[4]{};
    f.clear();
    f.seekg(0);
    if (!f.read(magic, 4)) return;

    std::streamoff flac_off = 0;
    if (std::memcmp(magic, "ID3", 3) == 0) {
        // Some rippers (e.g. Exact Audio Copy) prepend an ID3v2 tag before "fLaC".
        // Parse the ID3v2 tag first (preserving TIT2/TPE1/TALB/TRCK/APIC), then locate "fLaC".
        uint32_t id3_total = 0;
        ParseId3v2At(f, 0, t, art_out, &id3_total, lyrics_out);
        flac_off = static_cast<std::streamoff>(id3_total);
        f.clear();
        f.seekg(flac_off);
        char probe[4096]{};
        f.read(probe, sizeof(probe));
        const size_t got = static_cast<size_t>(f.gcount());
        bool found = false;
        for (size_t i = 0; i + 4 <= got; ++i) {
            if (std::memcmp(probe + i, "fLaC", 4) == 0) {
                flac_off += static_cast<std::streamoff>(i);
                found = true;
                break;
            }
        }
        if (!found) return;
        f.clear();
        f.seekg(flac_off + 4);
    } else if (std::memcmp(magic, "fLaC", 4) != 0) {
        return;
    }

    t.codec = L"FLAC";
    for (int block = 0; block < 128; ++block) {
        uint8_t hdr[4]{};
        if (!f.read(reinterpret_cast<char*>(hdr), 4)) break;
        bool last = (hdr[0] & 0x80) != 0;
        uint8_t type = hdr[0] & 0x7F;
        uint32_t len = (uint32_t(hdr[1]) << 16) | (uint32_t(hdr[2]) << 8) | uint32_t(hdr[3]);
        std::streampos next_pos = f.tellg() + static_cast<std::streamoff>(len);

        if (type == 0 && len >= 34) {
            uint8_t si[34]{};
            if (f.read(reinterpret_cast<char*>(si), 34)) {
                uint32_t sr = (uint32_t(si[10]) << 12) | (uint32_t(si[11]) << 4) | ((si[12] >> 4) & 0x0F);
                int bps = (((si[12] & 0x01) << 4) | ((si[13] >> 4) & 0x0F)) + 1;
                uint64_t total_samples = (uint64_t(si[13] & 0x0F) << 32) | ReadBe32(&si[14]);
                t.sample_rate = static_cast<int>(sr);
                t.bit_depth = bps;
                if (sr > 0) t.duration_sec = static_cast<double>(total_samples) / static_cast<double>(sr);
            }
        } else if (type == 4 && len < 2 * 1024 * 1024) {
            std::vector<uint8_t> vc(len);
            if (f.read(reinterpret_cast<char*>(vc.data()), len) && vc.size() >= 8) {
                uint32_t vlen = ReadLe32(&vc[0]);
                size_t p = 4 + vlen;
                if (p + 4 <= vc.size()) {
                    uint32_t count = ReadLe32(&vc[p]);
                    p += 4;
                    for (uint32_t i = 0; i < count && p + 4 <= vc.size(); ++i) {
                        uint32_t clen = ReadLe32(&vc[p]);
                        p += 4;
                        if (p + clen > vc.size()) break;
                        std::string kv(reinterpret_cast<const char*>(&vc[p]), clen);
                        p += clen;
                        auto eq = kv.find('=');
                        if (eq == std::string::npos) continue;
                        std::string key = kv.substr(0, eq);
                        for (auto& c : key) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
                        std::string val = kv.substr(eq + 1);
                        std::wstring wv = DecodeSmartBytes(reinterpret_cast<const uint8_t*>(val.data()), val.size());
                        if (key == "CUESHEET" && embedded_cue_out && !wv.empty()) { *embedded_cue_out = wv; continue; }
                        if ((key == "LYRICS" || key == "UNSYNCEDLYRICS" || key == "SYNCEDLYRICS") && lyrics_out && lyrics_out->empty()) {
                            std::wstring lyr = TrimWideStr(wv);
                            if (!lyr.empty()) *lyrics_out = std::move(lyr);
                            continue;
                        }
                        if (key == "TITLE") AssignTagSmart(t.title, wv);
                        else if (key == "ARTIST") AssignTagSmart(t.artist, wv);
                        else if (key == "ALBUMARTIST") AssignTagIfEmptySmart(t.artist, wv);
                        else if (key == "ALBUM") AssignTagSmart(t.album, wv);
                        else if (key == "TRACKNUMBER") { try { t.track_number = std::stoi(val); } catch (...) {} }
                    }
                }
            }
        } else if (type == 6 && art_out && len < 24 * 1024 * 1024) {
            std::vector<uint8_t> pic(len);
            if (f.read(reinterpret_cast<char*>(pic.data()), len) && pic.size() >= 32) {
                size_t p = 4;
                uint32_t mlen = ReadBe32(&pic[p]); p += 4 + mlen;
                if (p + 4 <= pic.size()) {
                    uint32_t dlen = ReadBe32(&pic[p]); p += 4 + dlen + 16;
                    if (p + 4 <= pic.size()) {
                        uint32_t ilen = ReadBe32(&pic[p]); p += 4;
                        if (p + ilen <= pic.size() && ilen > 0) art_out->assign(&pic[p], &pic[p + ilen]);
                    }
                }
            }
        }
        if (last) {
            if (audio_start_out && next_pos > std::streampos(0)) {
                *audio_start_out = static_cast<uint64_t>(next_pos);
            }
            break;
        }
        f.seekg(next_pos);
    }
}

inline void ParseWav(std::ifstream& f, TrackInfo& t, std::vector<uint8_t>* art_out = nullptr,
                     std::wstring* lyrics_out = nullptr) {
    uint8_t hdr[12]{};
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(hdr), 12) || std::memcmp(hdr, "RIFF", 4) != 0) return;
    t.codec = L"WAV";
    uint32_t byte_rate = 0, data_bytes = 0;
    while (f) {
        uint8_t ch[8]{};
        if (!f.read(reinterpret_cast<char*>(ch), 8)) break;
        uint32_t sz = ReadLe32(&ch[4]);
        std::streampos next = f.tellg() + static_cast<std::streamoff>(sz + (sz & 1u));
        if (std::memcmp(ch, "fmt ", 4) == 0 && sz >= 16) {
            uint8_t fmt[16]{};
            if (f.read(reinterpret_cast<char*>(fmt), 16)) {
                t.sample_rate = static_cast<int>(ReadLe32(&fmt[4]));
                byte_rate = ReadLe32(&fmt[8]);
                t.bit_depth = fmt[14] | (fmt[15] << 8);
            }
        } else if (std::memcmp(ch, "data", 4) == 0) {
            data_bytes = sz;
        } else if ((std::memcmp(ch, "id3 ", 4) == 0 || std::memcmp(ch, "ID3 ", 4) == 0) && sz >= 10) {
            ParseId3v2At(f, f.tellg(), t, art_out, nullptr, lyrics_out);
        }
        f.seekg(next);
    }
    if (byte_rate > 0 && data_bytes > 0) {
        t.duration_sec = static_cast<double>(data_bytes) / static_cast<double>(byte_rate);
        t.bitrate_kbps = static_cast<int>(std::llround(double(byte_rate) * 8.0 / 1000.0));
    }
}

inline void ParseDsf(std::ifstream& f, TrackInfo& t, std::vector<uint8_t>* art_out,
                     std::wstring* lyrics_out = nullptr) {
    uint8_t hdr[80]{};
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(hdr), 80)) return;
    if (std::memcmp(hdr, "DSD ", 4) != 0 || std::memcmp(&hdr[28], "fmt ", 4) != 0) return;
    t.codec = L"DSF";
    t.bit_depth = 1;
    uint32_t ch = ReadLe32(&hdr[52]);
    t.sample_rate = static_cast<int>(ReadLe32(&hdr[56]));
    uint64_t samples = ReadLe64(&hdr[64]);
    if (t.sample_rate > 0) {
        t.duration_sec = static_cast<double>(samples) / static_cast<double>(t.sample_rate);
        t.bitrate_kbps = static_cast<int>(std::llround(double(t.sample_rate) * double(std::max(1u, ch)) / 1000.0));
    }
    uint64_t meta_off = ReadLe64(&hdr[20]);
    if (meta_off > 80) {
        ParseId3v2At(f, static_cast<std::streamoff>(meta_off), t, art_out, nullptr, lyrics_out);
    }
}

inline void ParseDff(std::ifstream& f, uint64_t file_size, TrackInfo& t, std::vector<uint8_t>* art_out,
                     std::wstring* lyrics_out = nullptr) {
    uint8_t frm[16]{};
    f.clear();
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(frm), 16)) return;
    if (std::memcmp(frm, "FRM8", 4) != 0 || std::memcmp(&frm[12], "DSD ", 4) != 0) return;

    t.codec = L"DFF";
    t.bit_depth = 1;
    uint64_t form_sz = ReadBe64(&frm[4]);
    uint64_t limit = (file_size > 0) ? file_size : (1ull << 60);
    uint64_t form_end = std::min<uint64_t>(limit, (form_sz > 4) ? (12ull + form_sz) : limit);

    uint32_t dsd_rate = 0;
    uint16_t ch = 2;
    uint64_t dsd_data_bytes = 0;
    uint64_t pos = 16;
    int guard = 0;

    while (pos + 12ull <= form_end && guard++ < 64) {
        f.clear();
        f.seekg(static_cast<std::streamoff>(pos));
        uint8_t chdr[12]{};
        if (!f.read(reinterpret_cast<char*>(chdr), 12)) break;
        uint64_t csz = ReadBe64(&chdr[4]);
        uint64_t cdata = pos + 12ull;
        if (cdata > form_end) break;

        if (std::memcmp(chdr, "PROP", 4) == 0 && csz >= 4) {
            uint8_t ptype[4]{};
            if (f.read(reinterpret_cast<char*>(ptype), 4) && std::memcmp(ptype, "SND ", 4) == 0) {
                uint64_t sp = cdata + 4ull;
                uint64_t pend = std::min<uint64_t>(form_end, cdata + csz);
                int sguard = 0;
                while (sp + 12ull <= pend && sguard++ < 32) {
                    f.clear();
                    f.seekg(static_cast<std::streamoff>(sp));
                    uint8_t shdr[12]{};
                    if (!f.read(reinterpret_cast<char*>(shdr), 12)) break;
                    uint64_t ssz = ReadBe64(&shdr[4]);
                    uint64_t sdata = sp + 12ull;
                    if (std::memcmp(shdr, "FS  ", 4) == 0 && ssz >= 4) {
                        uint8_t b[4]{};
                        if (f.read(reinterpret_cast<char*>(b), 4)) dsd_rate = ReadBe32(b);
                    } else if (std::memcmp(shdr, "CHNL", 4) == 0 && ssz >= 2) {
                        uint8_t b[2]{};
                        if (f.read(reinterpret_cast<char*>(b), 2)) {
                            uint16_t c = ReadBe16(b);
                            if (c >= 1 && c <= 8) ch = c;
                        }
                    }
                    uint64_t next_sp = sdata + ssz + (ssz & 1ull);
                    if (next_sp <= sp) break;
                    sp = next_sp;
                }
            }
        } else if (std::memcmp(chdr, "DSD ", 4) == 0 && csz > 0) {
            dsd_data_bytes = std::min<uint64_t>(csz, form_end - cdata);
        } else if (std::memcmp(chdr, "DIIN", 4) == 0 && csz >= 12) {
            uint64_t sp = cdata;
            uint64_t dend = std::min<uint64_t>(form_end, cdata + csz);
            int sguard = 0;
            while (sp + 12ull <= dend && sguard++ < 32) {
                f.clear();
                f.seekg(static_cast<std::streamoff>(sp));
                uint8_t shdr[12]{};
                if (!f.read(reinterpret_cast<char*>(shdr), 12)) break;
                uint64_t ssz = ReadBe64(&shdr[4]);
                uint64_t sdata = sp + 12ull;
                bool is_diar = (std::memcmp(shdr, "DIAR", 4) == 0);
                bool is_diti = (std::memcmp(shdr, "DITI", 4) == 0);
                if ((is_diar || is_diti) && ssz >= 5 && ssz <= 4096) {
                    std::vector<uint8_t> b(static_cast<size_t>(ssz));
                    if (f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()))) {
                        uint32_t slen = std::min<uint32_t>(ReadBe32(b.data()), static_cast<uint32_t>(b.size() - 4));
                        std::wstring txt = DecodeSmartBytes(b.data() + 4, slen);
                        if (is_diar) AssignTagIfEmptySmart(t.artist, txt);
                        if (is_diti) AssignTagSmart(t.title, txt);
                    }
                }
                uint64_t next_sp = sdata + ssz + (ssz & 1ull);
                if (next_sp <= sp) break;
                sp = next_sp;
            }
        } else if (std::memcmp(chdr, "ID3 ", 4) == 0 && csz >= 10) {
            ParseId3v2At(f, static_cast<std::streamoff>(cdata), t, art_out, nullptr, lyrics_out);
        }

        uint64_t next_pos = cdata + csz + (csz & 1ull);
        if (next_pos <= pos) break;
        pos = next_pos;
    }

    if (dsd_rate > 0) {
        t.sample_rate = static_cast<int>(dsd_rate);
        if (dsd_data_bytes > 0 && ch > 0) {
            t.duration_sec = (double(dsd_data_bytes / ch) * 8.0) / double(dsd_rate);
        }
        t.bitrate_kbps = static_cast<int>(std::llround(double(dsd_rate) * double(std::max<uint16_t>(1, ch)) / 1000.0));
    }
}

inline void ParseOggLyrics(std::ifstream& f, std::wstring& lyrics_out) {
    f.clear();
    f.seekg(0);
    std::vector<uint8_t> buf(131072);
    f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    size_t got = static_cast<size_t>(f.gcount());
    if (got < 32) return;
    buf.resize(got);
    size_t start = std::string::npos;
    for (size_t i = 0; i + 8 < buf.size(); ++i) {
        if (buf[i] == 0x03 && std::memcmp(&buf[i + 1], "vorbis", 6) == 0) { start = i + 7; break; }
        if (std::memcmp(&buf[i], "OpusTags", 8) == 0) { start = i + 8; break; }
    }
    if (start == std::string::npos || start + 8 > buf.size()) return;
    uint32_t vlen = ReadLe32(&buf[start]);
    size_t p = start + 4 + vlen;
    if (p + 4 > buf.size()) return;
    uint32_t count = ReadLe32(&buf[p]);
    p += 4;
    for (uint32_t i = 0; i < count && p + 4 <= buf.size(); ++i) {
        uint32_t clen = ReadLe32(&buf[p]);
        p += 4;
        if (p + clen > buf.size()) break;
        std::string kv(reinterpret_cast<const char*>(&buf[p]), clen);
        p += clen;
        auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string key = kv.substr(0, eq);
        for (auto& c : key) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        if (key == "LYRICS" || key == "UNSYNCEDLYRICS" || key == "SYNCEDLYRICS") {
            std::string val = kv.substr(eq + 1);
            std::wstring wv = TrimWideStr(DecodeSmartBytes(reinterpret_cast<const uint8_t*>(val.data()), val.size()));
            if (!wv.empty()) { lyrics_out = std::move(wv); return; }
        }
    }
}

inline TrackInfo ReadTrack(const std::filesystem::path& path, std::vector<uint8_t>* art_out = nullptr,
                           std::wstring* embedded_cue_out = nullptr, std::wstring* lyrics_out = nullptr) {
    TrackInfo t;
    t.file_path = path.wstring();
    t.title = CleanFilenameTitle(path);
    if (t.title.empty()) t.title = path.stem().wstring();
    std::wstring ext = path.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    if (!ext.empty() && ext[0] == L'.') {
        t.codec = ext.substr(1);
        for (auto& c : t.codec) c = static_cast<wchar_t>(towupper(c));
    }

    std::error_code ec;
    uint64_t fsz = std::filesystem::file_size(path, ec);
    if (ec) fsz = 0;

    std::ifstream f(path, std::ios::binary);
    if (!f) {
        HealTrackMetadata(t);
        return t;
    }
    uint64_t flac_audio_start = 0;
    if (ext == L".flac") ParseFlac(f, t, art_out, &flac_audio_start, embedded_cue_out, lyrics_out);
    else if (ext == L".wav" || ext == L".wave") ParseWav(f, t, art_out, lyrics_out);
    else if (ext == L".dsf") ParseDsf(f, t, art_out, lyrics_out);
    else if (ext == L".dff") ParseDff(f, fsz, t, art_out, lyrics_out);
    else if (ext == L".mp3") ParseMp3(f, fsz, t, art_out, lyrics_out);
    else if (ext == L".m4a" || ext == L".mp4" || ext == L".aac") ParseMp4(f, fsz, t, art_out, lyrics_out);
    else if ((ext == L".ogg" || ext == L".opus") && lyrics_out) ParseOggLyrics(f, *lyrics_out);

    HealTrackMetadata(t);

    if (t.bitrate_kbps <= 0 && t.duration_sec > 0.2 && fsz > 0) {
        const uint64_t payload = (flac_audio_start > 0 && flac_audio_start < fsz) ? (fsz - flac_audio_start) : fsz;
        t.bitrate_kbps = static_cast<int>(std::llround((double(payload) * 8.0) / (t.duration_sec * 1000.0)));
    }
    return t;
}

inline std::wstring ReadEmbeddedLyrics(const std::filesystem::path& path) {
    std::wstring lyr;
    ReadTrack(path, nullptr, nullptr, &lyr);
    return lyr;
}

// =========================================================================
// CUE Sheet Parser (External .cue files + Embedded FLAC CUESHEET comments)
// =========================================================================
inline std::wstring TrimCueStr(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n' || s[a] == 0xFEFF)) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

inline std::wstring UnquoteCueArg(const std::wstring& s) {
    std::wstring t = TrimCueStr(s);
    if (t.size() >= 2 && t.front() == L'"') {
        size_t close = t.find(L'"', 1);
        if (close != std::wstring::npos) return t.substr(1, close - 1);
        return t.substr(1);
    }
    return t;
}

inline bool ParseCueTimeToSeconds(const std::wstring& s, double& out_sec) {
    std::wstring t = TrimCueStr(s);
    auto c1 = t.find(L':');
    if (c1 == std::wstring::npos) return false;
    auto c2 = t.find(L':', c1 + 1);
    if (c2 == std::wstring::npos) return false;
    try {
        int mm = std::stoi(t.substr(0, c1));
        int ss = std::stoi(t.substr(c1 + 1, c2 - c1 - 1));
        int ff = std::stoi(t.substr(c2 + 1));
        if (mm < 0 || ss < 0 || ff < 0) return false;
        out_sec = double(mm) * 60.0 + double(ss) + double(ff) / 75.0;
        return true;
    } catch (...) {
        return false;
    }
}

inline std::filesystem::path ResolveCueAudioPath(const std::filesystem::path& cue_dir,
                                                 const std::wstring& raw_file,
                                                 const std::filesystem::path& cue_path) {
    std::error_code ec;
    std::filesystem::path ref(raw_file);
    std::vector<std::filesystem::path> direct_cands;
    if (!raw_file.empty()) {
        if (ref.is_absolute()) direct_cands.push_back(ref);
        direct_cands.push_back(cue_dir / ref);
        if (ref.has_filename()) direct_cands.push_back(cue_dir / ref.filename());
    }
    for (const auto& c : direct_cands) {
        if (std::filesystem::exists(c, ec) && std::filesystem::is_regular_file(c, ec) && IsSupportedAudio(c)) {
            return c;
        }
    }
    // Common real-world case: EAC CUE says FILE "Album.wav" WAVE, but audio was compressed to Album.flac / .m4a / etc.
    static const wchar_t* kExts[] = {
        L".flac", L".wav", L".wave", L".aiff", L".aif", L".m4a", L".mp4", L".dsf", L".dff", L".mp3", L".ogg", L".opus", L".wma"
    };
    std::vector<std::wstring> stems;
    if (!raw_file.empty()) {
        std::wstring st = ref.stem().wstring();
        if (!st.empty()) stems.push_back(st);
    }
    if (!cue_path.empty()) {
        std::wstring cst = cue_path.stem().wstring();
        if (!cst.empty() && (stems.empty() || _wcsicmp(stems[0].c_str(), cst.c_str()) != 0)) {
            stems.push_back(cst);
        }
    }
    for (const auto& st : stems) {
        for (const wchar_t* ext : kExts) {
            auto cand = cue_dir / (st + ext);
            if (std::filesystem::exists(cand, ec) && std::filesystem::is_regular_file(cand, ec)) {
                return cand;
            }
        }
    }
    return {};
}

inline std::vector<TrackInfo> ParseCueText(const std::wstring& cue_text,
                                           const std::filesystem::path& cue_dir,
                                           const std::wstring& source_cue_path,
                                           const std::filesystem::path* forced_audio_path = nullptr,
                                           std::vector<std::wstring>* claimed_audio_paths = nullptr,
                                           const TrackInfo* forced_base_track = nullptr) {
    struct RawCueTrack {
        int number = 0;
        bool is_audio = true;
        std::wstring title;
        std::wstring performer;
        std::filesystem::path audio_file;
        bool has_idx01 = false;
        double idx01_sec = 0.0;
        bool has_idx00 = false;
        double idx00_sec = 0.0;
    };

    std::wstring disc_title, disc_performer;
    std::filesystem::path current_file = forced_audio_path ? *forced_audio_path : std::filesystem::path{};
    std::vector<std::wstring> distinct_file_refs;
    std::vector<RawCueTrack> raw_tracks;
    bool in_track = false;

    std::filesystem::path cue_p(source_cue_path);
    size_t pos = 0;
    while (pos < cue_text.size()) {
        size_t nl = cue_text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? cue_text.substr(pos) : cue_text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? cue_text.size() : (nl + 1);
        line = TrimCueStr(line);
        if (line.empty()) continue;

        size_t sp = line.find_first_of(L" \t");
        std::wstring cmd = (sp == std::wstring::npos) ? line : line.substr(0, sp);
        std::wstring rest = (sp == std::wstring::npos) ? L"" : TrimCueStr(line.substr(sp + 1));
        for (auto& c : cmd) c = static_cast<wchar_t>(towupper(c));

        if (cmd == L"REM") {
            size_t sp2 = rest.find_first_of(L" \t");
            if (sp2 != std::wstring::npos) {
                std::wstring rk = rest.substr(0, sp2);
                std::wstring rv = UnquoteCueArg(rest.substr(sp2 + 1));
                for (auto& c : rk) c = static_cast<wchar_t>(towupper(c));
                if (!in_track && !rv.empty()) {
                    if (rk == L"ALBUM" && disc_title.empty()) disc_title = rv;
                    else if ((rk == L"ALBUMARTIST" || rk == L"ARTIST") && disc_performer.empty()) disc_performer = rv;
                }
            }
        } else if (cmd == L"FILE") {
            std::wstring fname;
            if (!rest.empty() && rest.front() == L'"') {
                size_t q = rest.find(L'"', 1);
                fname = (q != std::wstring::npos) ? rest.substr(1, q - 1) : rest.substr(1);
            } else {
                size_t s2 = rest.find_first_of(L" \t");
                fname = (s2 == std::wstring::npos) ? rest : rest.substr(0, s2);
            }
            if (!fname.empty()) {
                std::wstring ref_key = NormPathKey(std::filesystem::path(fname).filename().wstring());
                if (!ref_key.empty() &&
                    std::find(distinct_file_refs.begin(), distinct_file_refs.end(), ref_key) == distinct_file_refs.end()) {
                    distinct_file_refs.push_back(std::move(ref_key));
                }
            }
            if (!forced_audio_path) {
                current_file = ResolveCueAudioPath(cue_dir, fname, cue_p);
            }
        } else if (cmd == L"TRACK") {
            size_t s2 = rest.find_first_of(L" \t");
            std::wstring num_s = (s2 == std::wstring::npos) ? rest : rest.substr(0, s2);
            std::wstring mode_s = (s2 == std::wstring::npos) ? L"AUDIO" : TrimCueStr(rest.substr(s2 + 1));
            for (auto& c : mode_s) c = static_cast<wchar_t>(towupper(c));
            int num = 0;
            try { num = std::stoi(num_s); } catch (...) {}
            if (num <= 0) num = static_cast<int>(raw_tracks.size()) + 1;
            RawCueTrack rt;
            rt.number = num;
            rt.is_audio = (mode_s.empty() || mode_s == L"AUDIO");
            rt.audio_file = current_file;
            raw_tracks.push_back(std::move(rt));
            in_track = true;
        } else if (cmd == L"TITLE") {
            std::wstring v = UnquoteCueArg(rest);
            if (!in_track) {
                if (!v.empty()) disc_title = v;
            } else if (!raw_tracks.empty() && !v.empty()) {
                raw_tracks.back().title = v;
            }
        } else if (cmd == L"PERFORMER") {
            std::wstring v = UnquoteCueArg(rest);
            if (!in_track) {
                if (!v.empty()) disc_performer = v;
            } else if (!raw_tracks.empty() && !v.empty()) {
                raw_tracks.back().performer = v;
            }
        } else if (cmd == L"INDEX" && in_track && !raw_tracks.empty()) {
            size_t s2 = rest.find_first_of(L" \t");
            if (s2 != std::wstring::npos) {
                int idx_num = -1;
                try { idx_num = std::stoi(rest.substr(0, s2)); } catch (...) {}
                double sec = 0.0;
                if (ParseCueTimeToSeconds(rest.substr(s2 + 1), sec)) {
                    if (idx_num == 1) { raw_tracks.back().has_idx01 = true; raw_tracks.back().idx01_sec = sec; }
                    else if (idx_num == 0) { raw_tracks.back().has_idx00 = true; raw_tracks.back().idx00_sec = sec; }
                }
            }
        }
    }

    // Embedded CUESHEET in a single audio file cannot legitimately reference multiple distinct FILEs
    if (forced_audio_path && distinct_file_refs.size() >= 2) return {};

    // Filter valid audio tracks with existing backing audio files
    std::vector<RawCueTrack> valid;
    valid.reserve(raw_tracks.size());
    for (auto& rt : raw_tracks) {
        if (!rt.is_audio || rt.audio_file.empty()) continue;
        if (!rt.has_idx01 && !rt.has_idx00) continue;
        valid.push_back(std::move(rt));
    }
    if (valid.empty()) return {};
    if (forced_audio_path && valid.size() < 2) return {};

    // Read each backing audio file header once (or reuse forced_base_track)
    std::unordered_map<std::wstring, TrackInfo> base_cache;
    for (const auto& rt : valid) {
        std::wstring k = NormPathKey(rt.audio_file.wstring());
        if (base_cache.find(k) == base_cache.end()) {
            if (forced_audio_path && forced_base_track) {
                base_cache[k] = *forced_base_track;
            } else {
                base_cache[k] = ReadTrack(rt.audio_file);
            }
        }
    }

    // Validate timestamps against backing audio duration & reject stale album CUESHEET tags copied into split tracks
    if (forced_audio_path) {
        std::wstring k = NormPathKey(forced_audio_path->wstring());
        const TrackInfo& base = base_cache[k];
        double prev_start = -1.0;
        for (size_t i = 0; i < valid.size(); ++i) {
            const double start_sec = valid[i].has_idx01 ? valid[i].idx01_sec : valid[i].idx00_sec;
            if (i > 0 && start_sec <= prev_start + 0.1) return {};
            if (base.duration_sec > 0.0 && start_sec >= base.duration_sec - 0.5) return {};
            prev_start = start_sec;
        }
        // Individual split tracks (e.g. Track 2 of a 2-track album longer than Track 1) carry their own TRACKNUMBER/TITLE
        if (base.track_number >= 2 && valid.front().number < base.track_number) return {};
        if (base.track_number > 0 && !disc_title.empty() && !base.title.empty() &&
            _wcsicmp(base.title.c_str(), disc_title.c_str()) != 0) {
            for (const auto& rt : valid) {
                if (!rt.title.empty() && _wcsicmp(rt.title.c_str(), base.title.c_str()) == 0) {
                    return {};
                }
            }
        }
    } else {
        // For external .cue sheets, drop any backing file whose audio duration cannot contain its assigned track offsets
        std::unordered_map<std::wstring, double> last_start_by_file;
        std::unordered_map<std::wstring, bool> bad_backing;
        for (const auto& rt : valid) {
            std::wstring k = NormPathKey(rt.audio_file.wstring());
            const TrackInfo& base = base_cache[k];
            const double start_sec = rt.has_idx01 ? rt.idx01_sec : rt.idx00_sec;
            if (base.duration_sec > 0.0 && start_sec >= base.duration_sec - 0.5) {
                bad_backing[k] = true;
            }
            auto it_prev = last_start_by_file.find(k);
            if (it_prev != last_start_by_file.end() && start_sec <= it_prev->second + 0.1) {
                bad_backing[k] = true;
            }
            last_start_by_file[k] = start_sec;
        }
        if (!bad_backing.empty()) {
            std::vector<RawCueTrack> filtered;
            filtered.reserve(valid.size());
            for (auto& rt : valid) {
                if (!bad_backing.count(NormPathKey(rt.audio_file.wstring()))) {
                    filtered.push_back(std::move(rt));
                }
            }
            valid = std::move(filtered);
            if (valid.empty()) return {};
        }
    }

    if (claimed_audio_paths) {
        std::unordered_map<std::wstring, bool> seen_claimed;
        for (const auto& rt : valid) {
            std::wstring k = NormPathKey(rt.audio_file.wstring());
            if (!seen_claimed.count(k)) {
                seen_claimed[k] = true;
                claimed_audio_paths->push_back(rt.audio_file.wstring());
            }
        }
    }

    std::vector<TrackInfo> out;
    out.reserve(valid.size());
    for (size_t i = 0; i < valid.size(); ++i) {
        const auto& rt = valid[i];
        std::wstring k = NormPathKey(rt.audio_file.wstring());
        const TrackInfo& base = base_cache[k];

        TrackInfo tr;
        tr.file_path = rt.audio_file.wstring();
        tr.cue_path = source_cue_path;
        tr.is_cue_track = true;
        tr.track_number = rt.number;
        tr.sample_rate = base.sample_rate;
        tr.bit_depth = base.bit_depth;
        tr.bitrate_kbps = base.bitrate_kbps;
        tr.codec = base.codec;

        const double start_sec = rt.has_idx01 ? rt.idx01_sec : rt.idx00_sec;
        tr.cue_start_sec = start_sec;

        bool next_same_file = (i + 1 < valid.size()) &&
            (NormPathKey(valid[i + 1].audio_file.wstring()) == k);
        if (next_same_file) {
            const double next_start = valid[i + 1].has_idx01 ? valid[i + 1].idx01_sec : valid[i + 1].idx00_sec;
            if (next_start > start_sec) {
                tr.cue_end_sec = next_start;
                tr.duration_sec = next_start - start_sec;
            } else {
                tr.cue_end_sec = 0.0;
                tr.duration_sec = std::max(0.0, base.duration_sec - start_sec);
            }
        } else {
            tr.cue_end_sec = 0.0;
            tr.duration_sec = std::max(0.0, base.duration_sec - start_sec);
        }

        if (!rt.title.empty()) tr.title = rt.title;
        else {
            wchar_t tb[32];
            std::swprintf(tb, 32, L"Track %02d", rt.number);
            tr.title = tb;
        }
        if (!rt.performer.empty()) tr.artist = rt.performer;
        else if (!disc_performer.empty()) tr.artist = disc_performer;
        else tr.artist = base.artist;

        if (!disc_title.empty()) tr.album = disc_title;
        else if (!base.album.empty()) tr.album = base.album;
        else tr.album = cue_p.stem().wstring();

        HealTrackMetadata(tr);
        out.push_back(std::move(tr));
    }
    return out;
}

inline std::vector<TrackInfo> ParseCueFile(const std::filesystem::path& cue_path,
                                           std::vector<std::wstring>* claimed_audio_paths = nullptr) {
    std::ifstream f(cue_path, std::ios::binary);
    if (!f) return {};
    f.seekg(0, std::ios::end);
    std::streamoff sz = f.tellg();
    if (sz <= 0 || sz > 4 * 1024 * 1024) return {};
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    if (!f.read(reinterpret_cast<char*>(bytes.data()), sz)) return {};
    std::wstring text = DecodeSmartBytes(bytes.data(), bytes.size());
    if (text.empty()) return {};
    return ParseCueText(text, cue_path.parent_path(), cue_path.wstring(), nullptr, claimed_audio_paths);
}

inline std::vector<TrackInfo> ReadTracksForAudioFile(const std::filesystem::path& path) {
    std::wstring embedded_cue;
    TrackInfo single = ReadTrack(path, nullptr, &embedded_cue);
    if (!embedded_cue.empty()) {
        auto cue_tracks = ParseCueText(embedded_cue, path.parent_path(), path.wstring(), &path, nullptr, &single);
        if (cue_tracks.size() >= 2) return cue_tracks;
    }
    return { std::move(single) };
}

inline bool ResolveTrackId(const std::wstring& track_id, TrackInfo& out) {
    static const std::wstring kMarker = L"#track=";
    auto pos = track_id.rfind(kMarker);
    if (pos != std::wstring::npos) {
        std::wstring base_s = track_id.substr(0, pos);
        int trk_num = 0;
        try { trk_num = std::stoi(track_id.substr(pos + kMarker.size())); } catch (...) { return false; }
        std::filesystem::path bp(base_s);
        std::error_code ec;
        if (!std::filesystem::exists(bp, ec)) return false;
        std::vector<TrackInfo> list = IsCueFile(bp) ? ParseCueFile(bp) : ReadTracksForAudioFile(bp);
        for (auto& t : list) {
            if (t.track_number == trk_num) {
                out = std::move(t);
                return true;
            }
        }
        return false;
    }
    std::filesystem::path p(track_id);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return false;
    out = ReadTrack(p);
    return true;
}

inline bool IsSupportedImage(const std::filesystem::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext == L".jpg" || ext == L".jpeg" || ext == L".png" || ext == L".bmp" || ext == L".webp";
}

inline std::wstring FindFolderCover(const std::filesystem::path& track_path) {
    std::error_code ec;
    auto dir = track_path.parent_path();
    static const wchar_t* kPriority[] = {
        L"cover.jpg", L"cover.png", L"cover.jpeg",
        L"folder.jpg", L"folder.png", L"folder.jpeg",
        L"front.jpg", L"front.png", L"album.jpg", L"album.png",
        L"jacket.jpg", L"jacket.png", L"artwork.jpg", L"artwork.png"
    };
    for (const wchar_t* name : kPriority) {
        auto p = dir / name;
        if (std::filesystem::exists(p, ec)) return p.wstring();
    }
    // Fallback: pick any image file present inside the album folder (sorted alphabetically)
    std::wstring best;
    for (const auto& entry : std::filesystem::directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) { ec.clear(); continue; }
        if (!entry.is_regular_file(ec)) continue;
        if (IsSupportedImage(entry.path())) {
            std::wstring cand = entry.path().wstring();
            if (best.empty() || _wcsicmp(cand.c_str(), best.c_str()) < 0) best = std::move(cand);
        }
    }
    return best;
}

struct PlayerPlaylist {
    std::wstring name = L"お気に入り";
    std::vector<std::wstring> tracks;
    bool is_favorites = false;
};

struct PlayerLibraryData {
    std::vector<std::wstring> root_folders;
    std::vector<PlayerPlaylist> playlists;
    int left_tab = 0;   // 0=Folders, 1=Playlists
    int view_mode = 0;  // 0=Albums, 1=Tracks, 2=Artists
    int album_tile_px = 146; // 104..260 (縮小 / 拡大)

    static std::wstring NormPathKey(const std::wstring& p) {
        std::wstring s = p;
        for (auto& c : s) {
            if (c == L'/') c = L'\\';
            c = static_cast<wchar_t>(towlower(c));
        }
        return s;
    }

    void EnsureDefaults() {
        // Ensure permanent Favorites playlist is always at index 0
        int fav_idx = -1;
        for (size_t i = 0; i < playlists.size(); ++i) {
            if (playlists[i].is_favorites || playlists[i].name == L"お気に入り" || playlists[i].name == L"Favorites") {
                fav_idx = static_cast<int>(i);
                break;
            }
        }
        if (fav_idx < 0) {
            playlists.insert(playlists.begin(), PlayerPlaylist{ L"お気に入り", {}, true });
        } else {
            if (fav_idx > 0) {
                PlayerPlaylist fav = std::move(playlists[static_cast<size_t>(fav_idx)]);
                playlists.erase(playlists.begin() + fav_idx);
                playlists.insert(playlists.begin(), std::move(fav));
            }
            playlists[0].is_favorites = true;
            if (playlists[0].name == L"Favorites" || playlists[0].name.empty()) {
                playlists[0].name = L"お気に入り";
            }
        }
        for (size_t i = 1; i < playlists.size(); ++i) playlists[i].is_favorites = false;
        left_tab = std::clamp(left_tab, 0, 1);
        view_mode = std::clamp(view_mode, 0, 2);
        album_tile_px = std::clamp(album_tile_px, 104, 260);
    }

    bool IsFavorite(const std::wstring& path) const {
        if (playlists.empty()) return false;
        std::wstring key = NormPathKey(path);
        for (const auto& t : playlists[0].tracks) {
            if (NormPathKey(t) == key) return true;
        }
        return false;
    }

    // Returns true if now favorited, false if removed (newest added at top like Android version)
    bool ToggleFavoriteTrack(const std::wstring& path) {
        EnsureDefaults();
        auto& fav = playlists[0].tracks;
        std::wstring key = NormPathKey(path);
        for (auto it = fav.begin(); it != fav.end(); ++it) {
            if (NormPathKey(*it) == key) {
                fav.erase(it);
                return false;
            }
        }
        fav.insert(fav.begin(), path);
        return true;
    }

    int AddTracksToPlaylist(size_t pl_idx, const std::vector<std::wstring>& paths, bool prepend_new = false) {
        EnsureDefaults();
        if (pl_idx >= playlists.size()) return 0;
        auto& dst = playlists[pl_idx].tracks;
        int added = 0;
        if (prepend_new) {
            // Preserve album order when prepending to Favorites
            std::vector<std::wstring> to_add;
            for (const auto& p : paths) {
                std::wstring key = NormPathKey(p);
                bool exists = false;
                for (const auto& ex : dst) if (NormPathKey(ex) == key) { exists = true; break; }
                if (!exists) { to_add.push_back(p); ++added; }
            }
            if (!to_add.empty()) dst.insert(dst.begin(), to_add.begin(), to_add.end());
        } else {
            for (const auto& p : paths) {
                std::wstring key = NormPathKey(p);
                bool exists = false;
                for (const auto& ex : dst) if (NormPathKey(ex) == key) { exists = true; break; }
                if (!exists) { dst.push_back(p); ++added; }
            }
        }
        return added;
    }

    void Save(const std::wstring& path) const {
        std::filesystem::path p(path);
        std::error_code ec;
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << "left_tab=" << left_tab << "\n"
          << "view_mode=" << view_mode << "\n"
          << "album_tile_px=" << album_tile_px << "\n";
        for (const auto& rf : root_folders) {
            f << "folder=" << theme::WideToUtf8(rf) << "\n";
        }
        for (size_t i = 0; i < playlists.size(); ++i) {
            f << "pl_name=" << theme::WideToUtf8(playlists[i].name) << "\n";
            for (const auto& t : playlists[i].tracks) {
                f << "pl_track=" << theme::WideToUtf8(t) << "\n";
            }
        }
    }

    void Load(const std::wstring& path) {
        root_folders.clear();
        playlists.clear();
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) { EnsureDefaults(); return; }
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            if (k == "left_tab") { try { left_tab = std::stoi(v); } catch (...) {} }
            else if (k == "view_mode") { try { view_mode = std::stoi(v); } catch (...) {} }
            else if (k == "album_tile_px") { try { album_tile_px = std::stoi(v); } catch (...) {} }
            else if (k == "folder" && !v.empty()) root_folders.push_back(theme::Utf8ToWide(v));
            else if (k == "pl_name" && !v.empty()) playlists.push_back(PlayerPlaylist{ theme::Utf8ToWide(v), {} });
            else if (k == "pl_track" && !v.empty() && !playlists.empty()) playlists.back().tracks.push_back(theme::Utf8ToWide(v));
        }
        EnsureDefaults();
    }

    static std::vector<std::wstring> LoadM3u(const std::wstring& m3u_path) {
        std::vector<std::wstring> res;
        std::ifstream f(std::filesystem::path(m3u_path), std::ios::binary);
        if (!f) return res;
        auto base = std::filesystem::path(m3u_path).parent_path();
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::filesystem::path p(theme::Utf8ToWide(line));
            if (p.is_relative()) p = base / p;
            std::error_code ec;
            if (std::filesystem::exists(p, ec) && IsSupportedAudio(p)) res.push_back(p.wstring());
        }
        return res;
    }

    static bool SaveM3u(const std::wstring& m3u_path, const std::vector<std::wstring>& tracks) {
        std::ofstream f(std::filesystem::path(m3u_path), std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << "#EXTM3U\n";
        for (const auto& t : tracks) f << theme::WideToUtf8(t) << "\n";
        return true;
    }
};

struct AlbumGroup {
    std::wstring album_name;
    std::wstring artist_name;
    std::wstring cover_track_path;
    std::vector<int> track_indices;
    bool is_hires = false;
    bool is_dsd = false;
};

// =========================================================================
// Persistent Library Metadata Cache & Fast Incremental Delta Scanner
// =========================================================================
struct FileStat {
    uint64_t size = 0;
    int64_t mtime = 0;
    bool valid = false;
};

inline FileStat QueryFileStat(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return {};
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return {};
    FileStat st;
    st.size = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | static_cast<uint64_t>(fad.nFileSizeLow);
    st.mtime = (static_cast<int64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
               static_cast<int64_t>(fad.ftLastWriteTime.dwLowDateTime);
    st.valid = true;
    return st;
}

inline bool HasExtensionInsensitive(const wchar_t* name, const wchar_t* dot_ext) {
    if (!name || !dot_ext) return false;
    const wchar_t* dot = std::wcsrchr(name, L'.');
    if (!dot) return false;
    return _wcsicmp(dot, dot_ext) == 0;
}

inline bool IsCueFilename(const wchar_t* name) {
    return HasExtensionInsensitive(name, L".cue");
}

inline bool IsSupportedAudioFilename(const wchar_t* name) {
    if (!name) return false;
    const wchar_t* dot = std::wcsrchr(name, L'.');
    if (!dot) return false;
    return _wcsicmp(dot, L".flac") == 0 || _wcsicmp(dot, L".wav") == 0 || _wcsicmp(dot, L".wave") == 0 ||
           _wcsicmp(dot, L".dsf") == 0 || _wcsicmp(dot, L".dff") == 0 ||
           _wcsicmp(dot, L".aif") == 0 || _wcsicmp(dot, L".aiff") == 0 || _wcsicmp(dot, L".aifc") == 0 ||
           _wcsicmp(dot, L".mp3") == 0 || _wcsicmp(dot, L".m4a") == 0 || _wcsicmp(dot, L".mp4") == 0 ||
           _wcsicmp(dot, L".aac") == 0 || _wcsicmp(dot, L".wma") == 0 ||
           _wcsicmp(dot, L".ogg") == 0 || _wcsicmp(dot, L".opus") == 0;
}

inline bool TracksVisuallyEqual(const std::vector<TrackInfo>& a, const std::vector<TrackInfo>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto& x = a[i];
        const auto& y = b[i];
        if (x.track_number != y.track_number ||
            x.sample_rate != y.sample_rate ||
            x.bit_depth != y.bit_depth ||
            x.is_cue_track != y.is_cue_track ||
            std::fabs(x.duration_sec - y.duration_sec) > 0.05 ||
            std::fabs(x.cue_start_sec - y.cue_start_sec) > 0.01 ||
            std::fabs(x.cue_end_sec - y.cue_end_sec) > 0.01 ||
            x.file_path != y.file_path ||
            x.title != y.title ||
            x.artist != y.artist ||
            x.album != y.album ||
            x.codec != y.codec) {
            return false;
        }
    }
    return true;
}

struct CachedCueBacking {
    std::wstring path_key;
    uint64_t size = 0;
    int64_t mtime = 0;
};

struct CachedFileEntry {
    uint64_t file_size = 0;
    int64_t mtime = 0;
    bool is_cue = false;
    std::vector<CachedCueBacking> cue_backings;
    std::vector<TrackInfo> tracks;
};

struct CachedFolderSnapshot {
    bool hit_limit = false;
    bool unlimited = false;
    std::vector<std::wstring> file_keys;
};

class LibraryMetadataCache {
public:
    static constexpr uint32_t kMagic = 0x434C4341u; // "ACLC"
    static constexpr uint32_t kVersion = 2u;

    bool Load(const std::wstring& path) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (!f) return false;
        f.seekg(0, std::ios::end);
        std::streamoff fsz = f.tellg();
        if (fsz < 16 || fsz > 128 * 1024 * 1024) return false;
        f.seekg(0, std::ios::beg);
        std::vector<uint8_t> buf(static_cast<size_t>(fsz));
        if (!f.read(reinterpret_cast<char*>(buf.data()), fsz)) return false;

        size_t pos = 0;
        auto rd_u8 = [&](uint8_t& out) -> bool {
            if (pos + 1 > buf.size()) return false;
            out = buf[pos++];
            return true;
        };
        auto rd_u32 = [&](uint32_t& out) -> bool {
            if (pos + 4 > buf.size()) return false;
            std::memcpy(&out, buf.data() + pos, 4);
            pos += 4;
            return true;
        };
        auto rd_i32 = [&](int32_t& out) -> bool {
            if (pos + 4 > buf.size()) return false;
            std::memcpy(&out, buf.data() + pos, 4);
            pos += 4;
            return true;
        };
        auto rd_u64 = [&](uint64_t& out) -> bool {
            if (pos + 8 > buf.size()) return false;
            std::memcpy(&out, buf.data() + pos, 8);
            pos += 8;
            return true;
        };
        auto rd_i64 = [&](int64_t& out) -> bool {
            if (pos + 8 > buf.size()) return false;
            std::memcpy(&out, buf.data() + pos, 8);
            pos += 8;
            return true;
        };
        auto rd_f64 = [&](double& out) -> bool {
            if (pos + 8 > buf.size()) return false;
            std::memcpy(&out, buf.data() + pos, 8);
            pos += 8;
            return true;
        };
        auto rd_wstr = [&](std::wstring& out) -> bool {
            uint32_t len = 0;
            if (!rd_u32(len) || len > 32768u || pos + len > buf.size()) return false;
            if (len == 0) { out.clear(); return true; }
            std::string u8(reinterpret_cast<const char*>(buf.data() + pos), len);
            pos += len;
            out = theme::Utf8ToWide(u8);
            return true;
        };

        uint32_t magic = 0, ver = 0, file_cnt = 0, folder_cnt = 0;
        if (!rd_u32(magic) || !rd_u32(ver) || magic != kMagic || ver != kVersion) return false;
        if (!rd_u32(file_cnt) || file_cnt > 500000u) return false;

        std::unordered_map<std::wstring, CachedFileEntry> loaded_files;
        loaded_files.reserve(file_cnt);
        for (uint32_t i = 0; i < file_cnt; ++i) {
            std::wstring key;
            CachedFileEntry ent;
            uint8_t flags = 0;
            uint32_t bcnt = 0, tcnt = 0;
            if (!rd_wstr(key) || !rd_u64(ent.file_size) || !rd_i64(ent.mtime) || !rd_u8(flags)) return false;
            ent.is_cue = (flags & 1u) != 0;
            if (!rd_u32(bcnt) || bcnt > 256u) return false;
            ent.cue_backings.resize(bcnt);
            for (uint32_t b = 0; b < bcnt; ++b) {
                if (!rd_wstr(ent.cue_backings[b].path_key) ||
                    !rd_u64(ent.cue_backings[b].size) ||
                    !rd_i64(ent.cue_backings[b].mtime)) return false;
            }
            if (!rd_u32(tcnt) || tcnt > 512u) return false;
            ent.tracks.resize(tcnt);
            for (uint32_t t = 0; t < tcnt; ++t) {
                auto& tr = ent.tracks[t];
                int32_t tn = 0, sr = 0, bd = 0, br = 0;
                uint8_t tflags = 0;
                if (!rd_wstr(tr.file_path) || !rd_wstr(tr.title) || !rd_wstr(tr.artist) || !rd_wstr(tr.album) ||
                    !rd_i32(tn) || !rd_f64(tr.duration_sec) || !rd_i32(sr) || !rd_i32(bd) || !rd_i32(br) ||
                    !rd_wstr(tr.codec) || !rd_wstr(tr.cue_path) ||
                    !rd_f64(tr.cue_start_sec) || !rd_f64(tr.cue_end_sec) || !rd_u8(tflags)) return false;
                tr.track_number = tn;
                tr.sample_rate = sr;
                tr.bit_depth = bd;
                tr.bitrate_kbps = br;
                tr.is_cue_track = (tflags & 1u) != 0;
            }
            loaded_files.emplace(std::move(key), std::move(ent));
        }

        if (!rd_u32(folder_cnt) || folder_cnt > 10000u) return false;
        std::unordered_map<std::wstring, CachedFolderSnapshot> loaded_folders;
        loaded_folders.reserve(folder_cnt);
        for (uint32_t i = 0; i < folder_cnt; ++i) {
            std::wstring fkey;
            CachedFolderSnapshot snap;
            uint8_t fflags = 0;
            uint32_t kcnt = 0;
            if (!rd_wstr(fkey) || !rd_u8(fflags) || !rd_u32(kcnt) || kcnt > 200000u) return false;
            snap.hit_limit = (fflags & 1u) != 0;
            snap.unlimited = (fflags & 2u) != 0;
            snap.file_keys.resize(kcnt);
            for (uint32_t k = 0; k < kcnt; ++k) {
                if (!rd_wstr(snap.file_keys[k])) return false;
            }
            loaded_folders.emplace(std::move(fkey), std::move(snap));
        }

        std::lock_guard<std::mutex> lk(mu_);
        files_ = std::move(loaded_files);
        folders_ = std::move(loaded_folders);
        return true;
    }

    bool Save(const std::wstring& path) const {
        std::vector<uint8_t> buf;
        auto wr_raw = [&](const void* p, size_t n) {
            const auto* b = static_cast<const uint8_t*>(p);
            buf.insert(buf.end(), b, b + n);
        };
        auto wr_u8 = [&](uint8_t v) { buf.push_back(v); };
        auto wr_u32 = [&](uint32_t v) { wr_raw(&v, 4); };
        auto wr_i32 = [&](int32_t v) { wr_raw(&v, 4); };
        auto wr_u64 = [&](uint64_t v) { wr_raw(&v, 8); };
        auto wr_i64 = [&](int64_t v) { wr_raw(&v, 8); };
        auto wr_f64 = [&](double v) { wr_raw(&v, 8); };
        auto wr_wstr = [&](const std::wstring& ws) {
            std::string u8 = theme::WideToUtf8(ws);
            uint32_t len = static_cast<uint32_t>(std::min<size_t>(u8.size(), 32768u));
            wr_u32(len);
            if (len > 0) wr_raw(u8.data(), len);
        };

        {
            std::lock_guard<std::mutex> lk(mu_);
            buf.reserve(files_.size() * 220 + folders_.size() * 64 + 64);
            wr_u32(kMagic);
            wr_u32(kVersion);
            wr_u32(static_cast<uint32_t>(files_.size()));
            for (const auto& [key, ent] : files_) {
                wr_wstr(key);
                wr_u64(ent.file_size);
                wr_i64(ent.mtime);
                wr_u8(ent.is_cue ? 1u : 0u);
                wr_u32(static_cast<uint32_t>(ent.cue_backings.size()));
                for (const auto& b : ent.cue_backings) {
                    wr_wstr(b.path_key);
                    wr_u64(b.size);
                    wr_i64(b.mtime);
                }
                wr_u32(static_cast<uint32_t>(ent.tracks.size()));
                for (const auto& tr : ent.tracks) {
                    wr_wstr(tr.file_path);
                    wr_wstr(tr.title);
                    wr_wstr(tr.artist);
                    wr_wstr(tr.album);
                    wr_i32(static_cast<int32_t>(tr.track_number));
                    wr_f64(tr.duration_sec);
                    wr_i32(static_cast<int32_t>(tr.sample_rate));
                    wr_i32(static_cast<int32_t>(tr.bit_depth));
                    wr_i32(static_cast<int32_t>(tr.bitrate_kbps));
                    wr_wstr(tr.codec);
                    wr_wstr(tr.cue_path);
                    wr_f64(tr.cue_start_sec);
                    wr_f64(tr.cue_end_sec);
                    wr_u8(tr.is_cue_track ? 1u : 0u);
                }
            }
            wr_u32(static_cast<uint32_t>(folders_.size()));
            for (const auto& [fkey, snap] : folders_) {
                wr_wstr(fkey);
                uint8_t ff = (snap.hit_limit ? 1u : 0u) | (snap.unlimited ? 2u : 0u);
                wr_u8(ff);
                wr_u32(static_cast<uint32_t>(snap.file_keys.size()));
                for (const auto& fk : snap.file_keys) wr_wstr(fk);
            }
        }

        std::filesystem::path dst(path);
        std::error_code ec;
        if (dst.has_parent_path()) std::filesystem::create_directories(dst.parent_path(), ec);
        std::wstring tmp_path = path + L".tmp";
        {
            std::ofstream f(std::filesystem::path(tmp_path), std::ios::binary | std::ios::trunc);
            if (!f) return false;
            f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            if (!f.good()) return false;
        }
        if (!MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmp_path.c_str());
            return false;
        }
        return true;
    }

    bool HasFolderSnapshot(const std::wstring& folder) const {
        std::wstring fkey = NormPathKey(folder);
        std::wstring trimmed = fkey;
        while (trimmed.size() > 3 && trimmed.back() == L'\\') trimmed.pop_back();
        std::lock_guard<std::mutex> lk(mu_);
        if (folders_.find(fkey) != folders_.end()) return true;
        if (trimmed != fkey && folders_.find(trimmed) != folders_.end()) return true;
        return false;
    }

    // Instant in-memory reconstruction of a previously scanned folder (0 disk I/O!)
    bool TryBuildFolderFromCache(const std::wstring& folder,
                                 std::vector<TrackInfo>& out_tracks,
                                 bool& out_hit_limit) const {
        out_tracks.clear();
        out_hit_limit = false;
        std::wstring fkey = NormPathKey(folder);
        std::wstring trimmed = fkey;
        while (trimmed.size() > 3 && trimmed.back() == L'\\') trimmed.pop_back();
        std::lock_guard<std::mutex> lk(mu_);
        auto it = folders_.find(fkey);
        if (it == folders_.end() && trimmed != fkey) it = folders_.find(trimmed);
        if (it == folders_.end()) return false;
        const auto& snap = it->second;
        out_hit_limit = snap.hit_limit;
        out_tracks.reserve(snap.file_keys.size());
        for (const auto& k : snap.file_keys) {
            auto fit = files_.find(k);
            if (fit == files_.end()) continue;
            for (const auto& tr : fit->second.tracks) out_tracks.push_back(tr);
        }
        SortTracks(out_tracks);
        return true;
    }

    // Remove cached folder snapshot when a root folder is deleted from the library
    bool RemoveFolderSnapshot(const std::wstring& folder) {
        std::wstring fkey = NormPathKey(folder);
        while (fkey.size() > 3 && fkey.back() == L'\\') fkey.pop_back();
        std::lock_guard<std::mutex> lk(mu_);
        bool removed = false;
        for (auto it = folders_.begin(); it != folders_.end(); ) {
            std::wstring k = it->first;
            while (k.size() > 3 && k.back() == L'\\') k.pop_back();
            if (k == fkey || (k.size() > fkey.size() && k.rfind(fkey + L"\\", 0) == 0)) {
                it = folders_.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        return removed;
    }

    // Instant in-memory lookup for playlist preview (0 disk I/O!)
    bool TryLookupTrackIdInMemory(const std::wstring& track_id, TrackInfo& out) const {
        static const std::wstring kMarker = L"#track=";
        auto pos = track_id.rfind(kMarker);
        std::wstring base_key;
        int want_trk = -1;
        if (pos != std::wstring::npos) {
            base_key = NormPathKey(track_id.substr(0, pos));
            try { want_trk = std::stoi(track_id.substr(pos + kMarker.size())); } catch (...) { return false; }
        } else {
            base_key = NormPathKey(track_id);
        }
        std::lock_guard<std::mutex> lk(mu_);
        auto it = files_.find(base_key);
        if (it == files_.end() || it->second.tracks.empty()) return false;
        if (want_trk >= 0) {
            for (const auto& t : it->second.tracks) {
                if (t.track_number == want_trk) { out = t; return true; }
            }
            return false;
        }
        out = it->second.tracks[0];
        return true;
    }

    // Fast incremental stat-checked playlist track resolver (parses disk ONLY on cache miss / file change)
    bool ResolveTrackIdCached(const std::wstring& track_id, TrackInfo& out, bool& out_cache_dirty) {
        static const std::wstring kMarker = L"#track=";
        auto pos = track_id.rfind(kMarker);
        std::wstring base_path = (pos != std::wstring::npos) ? track_id.substr(0, pos) : track_id;
        int want_trk = -1;
        if (pos != std::wstring::npos) {
            try { want_trk = std::stoi(track_id.substr(pos + kMarker.size())); } catch (...) { return false; }
        }
        FileStat st = QueryFileStat(base_path);
        if (!st.valid) return false;
        std::wstring base_key = NormPathKey(base_path);
        const bool is_cue = IsCueFilename(base_path.c_str());

        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = files_.find(base_key);
            if (it != files_.end() && it->second.is_cue == is_cue &&
                it->second.file_size == st.size && it->second.mtime == st.mtime) {
                bool backings_ok = true;
                if (is_cue) {
                    for (const auto& b : it->second.cue_backings) {
                        FileStat bst = QueryFileStat(b.path_key);
                        if (!bst.valid || bst.size != b.size || bst.mtime != b.mtime) {
                            backings_ok = false;
                            break;
                        }
                    }
                }
                if (backings_ok && !it->second.tracks.empty()) {
                    if (want_trk >= 0) {
                        for (const auto& t : it->second.tracks) {
                            if (t.track_number == want_trk) { out = t; return true; }
                        }
                        return false;
                    }
                    out = it->second.tracks[0];
                    return true;
                }
            }
        }

        // Cache miss or modified file: parse only this file
        CachedFileEntry fresh;
        fresh.file_size = st.size;
        fresh.mtime = st.mtime;
        fresh.is_cue = is_cue;
        std::filesystem::path bp(base_path);
        if (is_cue) {
            std::vector<std::wstring> claimed;
            fresh.tracks = ParseCueFile(bp, &claimed);
            for (const auto& cp : claimed) {
                FileStat bst = QueryFileStat(cp);
                fresh.cue_backings.push_back({ NormPathKey(cp), bst.size, bst.mtime });
            }
        } else {
            fresh.tracks = ReadTracksForAudioFile(bp);
        }

        bool found = false;
        if (!fresh.tracks.empty()) {
            if (want_trk >= 0) {
                for (const auto& t : fresh.tracks) {
                    if (t.track_number == want_trk) { out = t; found = true; break; }
                }
            } else {
                out = fresh.tracks[0];
                found = true;
            }
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            files_[base_key] = std::move(fresh);
        }
        out_cache_dirty = true;
        return found;
    }

    // Ultra-fast incremental delta scan using FindFirstFileExW (reuses unchanged cached files with 0 opens)
    bool ScanFolderIncremental(const std::wstring& folder,
                               bool unlim,
                               const std::atomic<uint64_t>* cancel_gen,
                               uint64_t my_gen,
                               std::vector<TrackInfo>& out_tracks,
                               bool& out_hit_limit,
                               bool& out_cache_dirty,
                               int& out_parsed_count) {
        out_tracks.clear();
        out_hit_limit = false;
        out_cache_dirty = false;
        out_parsed_count = 0;

        auto cancelled = [&]() -> bool {
            return cancel_gen && cancel_gen->load(std::memory_order_relaxed) != my_gen;
        };

        const int max_tracks = unlim ? 100000 : 3000;
        const int max_depth = unlim ? 8 : 4;

        struct DiscoveredFile {
            std::wstring path;
            std::wstring key;
            uint64_t size = 0;
            int64_t mtime = 0;
        };
        std::vector<DiscoveredFile> cue_files;
        std::vector<DiscoveredFile> audio_files;
        std::unordered_map<std::wstring, FileStat> audio_stats;

        struct DirFrame {
            std::wstring dir;
            int depth = 0;
        };
        std::vector<DirFrame> stack;
        stack.push_back({ folder, 0 });

        while (!stack.empty()) {
            if (cancelled()) return false;
            DirFrame cur = std::move(stack.back());
            stack.pop_back();

            std::wstring base = cur.dir;
            while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) base.pop_back();
            std::wstring pattern = base + L"\\*";
            if (pattern.size() >= 240 && pattern.rfind(L"\\\\?\\", 0) != 0) {
                pattern = L"\\\\?\\" + pattern;
            }

            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                        FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (h == INVALID_HANDLE_VALUE) continue;

            std::vector<std::wstring> subdirs;
            do {
                if (cancelled()) { FindClose(h); return false; }
                const wchar_t* name = fd.cFileName;
                if (name[0] == L'.' && (name[1] == L'\0' || (name[1] == L'.' && name[2] == L'\0'))) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (cur.depth < max_depth && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                        subdirs.push_back(base + L"\\" + name);
                    }
                    continue;
                }
                const bool is_cue = IsCueFilename(name);
                const bool is_aud = !is_cue && IsSupportedAudioFilename(name);
                if (!is_cue && !is_aud) continue;

                DiscoveredFile df;
                df.path = base + L"\\" + name;
                df.key = NormPathKey(df.path);
                df.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | static_cast<uint64_t>(fd.nFileSizeLow);
                df.mtime = (static_cast<int64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) |
                           static_cast<int64_t>(fd.ftLastWriteTime.dwLowDateTime);
                if (is_cue) {
                    cue_files.push_back(std::move(df));
                } else {
                    audio_stats[df.key] = FileStat{ df.size, df.mtime, true };
                    audio_files.push_back(std::move(df));
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);

            // Push subdirectories in reverse alphabetical order so DFS visits alphabetically
            std::sort(subdirs.begin(), subdirs.end(), [](const std::wstring& a, const std::wstring& b) {
                return _wcsicmp(a.c_str(), b.c_str()) > 0;
            });
            for (auto& sd : subdirs) {
                stack.push_back({ std::move(sd), cur.depth + 1 });
            }
        }

        if (cancelled()) return false;

        // Snapshot existing cache entries for lock-free reads during parsing
        std::unordered_map<std::wstring, CachedFileEntry> local_updates;
        std::unordered_set<std::wstring> cue_claimed;
        std::vector<std::wstring> new_folder_keys;
        new_folder_keys.reserve(cue_files.size() + audio_files.size());

        auto try_get_cached = [&](const std::wstring& key, CachedFileEntry& out_ent) -> bool {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = files_.find(key);
            if (it == files_.end()) return false;
            out_ent = it->second;
            return true;
        };

        // 1. Process external .cue sheets first
        for (const auto& cf : cue_files) {
            if (cancelled()) return false;
            if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }

            CachedFileEntry cached;
            bool hit = false;
            if (try_get_cached(cf.key, cached) && cached.is_cue &&
                cached.file_size == cf.size && cached.mtime == cf.mtime) {
                hit = true;
                for (const auto& b : cached.cue_backings) {
                    auto sit = audio_stats.find(b.path_key);
                    FileStat bst = (sit != audio_stats.end()) ? sit->second : QueryFileStat(b.path_key);
                    if (!bst.valid || bst.size != b.size || bst.mtime != b.mtime) {
                        hit = false;
                        break;
                    }
                }
            }

            if (hit) {
                if (!cached.tracks.empty()) {
                    for (const auto& b : cached.cue_backings) cue_claimed.insert(b.path_key);
                    new_folder_keys.push_back(cf.key);
                    for (const auto& ct : cached.tracks) {
                        if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }
                        out_tracks.push_back(ct);
                    }
                }
            } else {
                std::vector<std::wstring> claimed;
                auto cts = ParseCueFile(std::filesystem::path(cf.path), &claimed);
                ++out_parsed_count;
                CachedFileEntry fresh;
                fresh.file_size = cf.size;
                fresh.mtime = cf.mtime;
                fresh.is_cue = true;
                for (const auto& cl : claimed) {
                    std::wstring ck = NormPathKey(cl);
                    cue_claimed.insert(ck);
                    auto sit = audio_stats.find(ck);
                    FileStat bst = (sit != audio_stats.end()) ? sit->second : QueryFileStat(cl);
                    fresh.cue_backings.push_back({ ck, bst.size, bst.mtime });
                }
                if (!cts.empty()) {
                    new_folder_keys.push_back(cf.key);
                    for (const auto& ct : cts) {
                        if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }
                        out_tracks.push_back(ct);
                    }
                }
                fresh.tracks = std::move(cts);
                local_updates[cf.key] = std::move(fresh);
                out_cache_dirty = true;
            }
        }

        // 2. Process audio files (skipping any backing files already claimed by .cue sheets)
        for (const auto& af : audio_files) {
            if (cancelled()) return false;
            if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }
            if (cue_claimed.count(af.key)) continue;

            CachedFileEntry cached;
            bool hit = try_get_cached(af.key, cached) && !cached.is_cue &&
                       cached.file_size == af.size && cached.mtime == af.mtime && !cached.tracks.empty();

            if (hit) {
                new_folder_keys.push_back(af.key);
                for (const auto& at : cached.tracks) {
                    if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }
                    out_tracks.push_back(at);
                }
            } else {
                auto ats = ReadTracksForAudioFile(std::filesystem::path(af.path));
                ++out_parsed_count;
                new_folder_keys.push_back(af.key);
                for (const auto& at : ats) {
                    if (static_cast<int>(out_tracks.size()) >= max_tracks) { out_hit_limit = true; break; }
                    out_tracks.push_back(at);
                }
                CachedFileEntry fresh;
                fresh.file_size = af.size;
                fresh.mtime = af.mtime;
                fresh.is_cue = false;
                fresh.tracks = std::move(ats);
                local_updates[af.key] = std::move(fresh);
                out_cache_dirty = true;
            }
        }

        if (cancelled()) return false;

        SortTracks(out_tracks);

        // Merge updates and folder snapshot into shared cache
        std::wstring fkey = NormPathKey(folder);
        std::unordered_set<std::wstring> active_keys(new_folder_keys.begin(), new_folder_keys.end());
        std::vector<std::wstring> old_removed_keys;
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& [k, v] : local_updates) {
                files_[k] = std::move(v);
            }
            auto prev_it = folders_.find(fkey);
            bool snap_changed = (prev_it == folders_.end()) ||
                                (prev_it->second.hit_limit != out_hit_limit) ||
                                (prev_it->second.unlimited != unlim) ||
                                (prev_it->second.file_keys != new_folder_keys);
            if (prev_it != folders_.end()) {
                for (const auto& ok : prev_it->second.file_keys) {
                    if (!active_keys.count(ok)) old_removed_keys.push_back(ok);
                }
            }
            if (snap_changed) {
                folders_[fkey] = CachedFolderSnapshot{ out_hit_limit, unlim, std::move(new_folder_keys) };
                out_cache_dirty = true;
            }
        }
        // Prune deleted files from files_ cache if they no longer exist on disk
        if (!old_removed_keys.empty()) {
            std::vector<std::wstring> truly_gone;
            for (const auto& ok : old_removed_keys) {
                if (GetFileAttributesW(ok.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    truly_gone.push_back(ok);
                }
            }
            if (!truly_gone.empty()) {
                std::lock_guard<std::mutex> lk(mu_);
                for (const auto& gk : truly_gone) files_.erase(gk);
                out_cache_dirty = true;
            }
        }
        return true;
    }

    static void SortTracks(std::vector<TrackInfo>& tracks) {
        std::sort(tracks.begin(), tracks.end(), [](const TrackInfo& a, const TrackInfo& b) {
            if (a.album != b.album) return a.album < b.album;
            if (a.track_number != b.track_number) return a.track_number < b.track_number;
            if (a.file_path != b.file_path) return a.file_path < b.file_path;
            return a.cue_start_sec < b.cue_start_sec;
        });
    }

private:
    mutable std::mutex mu_;
    std::unordered_map<std::wstring, CachedFileEntry> files_;
    std::unordered_map<std::wstring, CachedFolderSnapshot> folders_;
};

} // namespace audio_tags
} // namespace aurallis
