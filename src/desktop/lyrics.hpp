#pragma once

#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "audio_tags.hpp"
#include "theme.hpp"

namespace aurallis {

constexpr UINT WM_LYRICS_READY = WM_APP + 14;

struct LyricLine {
    double time_sec = 0.0;
    std::wstring text;
};

struct TrackLyrics {
    std::vector<LyricLine> synced_lines;
    std::wstring plain_text;
    bool is_synced = false;
    std::wstring source_label;
};

namespace lyrics {

inline constexpr const wchar_t* kLrclibUserAgent = L"AurallisCore/2.0.0 (https://github.com/hamu-Aurallis/AurallisCore)";

inline std::string Sha256Hex32(const std::string& input) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string out;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        DWORD obj_len = 0, cb = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb, 0) == 0) {
            std::vector<uint8_t> obj(obj_len);
            if (BCryptCreateHash(alg, &hash, obj.data(), obj_len, nullptr, 0, 0) == 0) {
                BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())),
                               static_cast<ULONG>(input.size()), 0);
                uint8_t digest[32]{};
                if (BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
                    char buf[65]{};
                    for (int i = 0; i < 16; ++i) std::snprintf(buf + i * 2, 3, "%02x", digest[i]);
                    out.assign(buf, 32);
                }
                BCryptDestroyHash(hash);
            }
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    if (out.empty()) {
        // Fallback FNV-1a hex if CNG unavailable
        uint64_t h = 14695981039346656037ull;
        for (unsigned char c : input) { h ^= c; h *= 1099511628211ull; }
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
        out = buf;
    }
    return out;
}

inline std::string UrlEncodeUtf8(const std::string& s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

inline std::string EscapeJsonUtf8(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) {
            char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b;
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

// Parse JSON string literal starting right AFTER opening '"'
inline bool ParseJsonStringLiteral(const std::string& s, size_t& pos, std::string& out) {
    out.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '"') return true;
        if (c != '\\') { out.push_back(c); continue; }
        if (pos >= s.size()) return false;
        char n = s[pos++];
        if (n == '"') out.push_back('"');
        else if (n == '\\') out.push_back('\\');
        else if (n == '/') out.push_back('/');
        else if (n == 'n') out.push_back('\n');
        else if (n == 'r') out.push_back('\r');
        else if (n == 't') out.push_back('\t');
        else if (n == 'b') out.push_back('\b');
        else if (n == 'f') out.push_back('\f');
        else if (n == 'u' && pos + 4 <= s.size()) {
            unsigned code = 0;
            if (std::sscanf(s.substr(pos, 4).c_str(), "%4x", &code) == 1) {
                pos += 4;
                std::wstring w(1, static_cast<wchar_t>(code));
                if (code >= 0xD800 && code <= 0xDBFF && pos + 6 <= s.size() &&
                    s[pos] == '\\' && s[pos + 1] == 'u') {
                    unsigned lo = 0;
                    if (std::sscanf(s.substr(pos + 2, 4).c_str(), "%4x", &lo) == 1) {
                        pos += 6;
                        w.push_back(static_cast<wchar_t>(lo));
                    }
                }
                out += theme::WideToUtf8(w);
            }
        } else {
            out.push_back(n);
        }
    }
    return false;
}

inline void SkipJsonWs(const std::string& s, size_t& pos) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
}

inline void SkipJsonValue(const std::string& s, size_t& pos) {
    SkipJsonWs(s, pos);
    if (pos >= s.size()) return;
    char c = s[pos];
    if (c == '"') {
        ++pos;
        std::string tmp;
        ParseJsonStringLiteral(s, pos, tmp);
        return;
    }
    if (c == '{' || c == '[') {
        char open = c, close = (c == '{') ? '}' : ']';
        int depth = 0;
        while (pos < s.size()) {
            char ch = s[pos++];
            if (ch == '"') { std::string tmp; ParseJsonStringLiteral(s, pos, tmp); continue; }
            if (ch == open) ++depth;
            else if (ch == close) { if (--depth <= 0) return; }
        }
        return;
    }
    while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']' &&
           s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n') ++pos;
}

struct LrclibItem {
    std::string track_name;
    std::string artist_name;
    std::string album_name;
    double duration = 0.0;
    std::string synced_lyrics;
    std::string plain_lyrics;
    bool instrumental = false;
};

inline bool ParseLrclibObject(const std::string& s, size_t& pos, LrclibItem& out) {
    SkipJsonWs(s, pos);
    if (pos >= s.size() || s[pos] != '{') return false;
    ++pos;
    out = {};
    while (pos < s.size()) {
        SkipJsonWs(s, pos);
        if (pos >= s.size()) break;
        if (s[pos] == '}') { ++pos; return true; }
        if (s[pos] == ',') { ++pos; continue; }
        if (s[pos] != '"') { SkipJsonValue(s, pos); continue; }
        ++pos;
        std::string key;
        if (!ParseJsonStringLiteral(s, pos, key)) return false;
        SkipJsonWs(s, pos);
        if (pos >= s.size() || s[pos] != ':') return false;
        ++pos;
        SkipJsonWs(s, pos);
        if (pos >= s.size()) return false;

        if (s[pos] == '"') {
            ++pos;
            std::string val;
            if (!ParseJsonStringLiteral(s, pos, val)) return false;
            if (key == "trackName") out.track_name = std::move(val);
            else if (key == "artistName") out.artist_name = std::move(val);
            else if (key == "albumName") out.album_name = std::move(val);
            else if (key == "syncedLyrics") out.synced_lyrics = std::move(val);
            else if (key == "plainLyrics") out.plain_lyrics = std::move(val);
        } else if (key == "duration" && (std::isdigit(static_cast<unsigned char>(s[pos])) || s[pos] == '-')) {
            char* endp = nullptr;
            out.duration = std::strtod(s.c_str() + pos, &endp);
            if (endp && endp > s.c_str() + pos) pos = static_cast<size_t>(endp - s.c_str());
            else SkipJsonValue(s, pos);
        } else if (key == "instrumental") {
            if (s.compare(pos, 4, "true") == 0) { out.instrumental = true; pos += 4; }
            else if (s.compare(pos, 5, "false") == 0) { out.instrumental = false; pos += 5; }
            else SkipJsonValue(s, pos);
        } else {
            SkipJsonValue(s, pos);
        }
    }
    return false;
}

inline std::vector<LrclibItem> ParseLrclibArray(const std::string& body) {
    std::vector<LrclibItem> out;
    size_t pos = 0;
    SkipJsonWs(body, pos);
    if (pos >= body.size() || body[pos] != '[') return out;
    ++pos;
    while (pos < body.size()) {
        SkipJsonWs(body, pos);
        if (pos >= body.size() || body[pos] == ']') break;
        if (body[pos] == ',') { ++pos; continue; }
        LrclibItem item;
        if (ParseLrclibObject(body, pos, item)) out.push_back(std::move(item));
        else break;
    }
    return out;
}

// Parse LRC format: [mm:ss.xx] / [mm:ss.xxx] / [mm:ss], multi-tag lines, [offset:+/-ms]
inline std::vector<LyricLine> ParseLrc(const std::wstring& raw) {
    std::vector<LyricLine> out;
    if (raw.empty()) return out;

    double offset_sec = 0.0;
    // Scan for [offset:...]
    for (size_t i = 0; i + 8 < raw.size(); ++i) {
        if (raw[i] == L'[' && _wcsnicmp(raw.c_str() + i + 1, L"offset:", 7) == 0) {
            size_t j = i + 8;
            while (j < raw.size() && (raw[j] == L' ' || raw[j] == L'\t')) ++j;
            size_t k = j;
            if (k < raw.size() && (raw[k] == L'+' || raw[k] == L'-')) ++k;
            while (k < raw.size() && raw[k] >= L'0' && raw[k] <= L'9') ++k;
            if (k > j) {
                try { offset_sec = std::stod(raw.substr(j, k - j)) / 1000.0; } catch (...) {}
            }
            break;
        }
    }

    size_t line_start = 0;
    while (line_start <= raw.size()) {
        size_t nl = raw.find(L'\n', line_start);
        std::wstring line = (nl == std::wstring::npos) ? raw.substr(line_start) : raw.substr(line_start, nl - line_start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();

        std::vector<double> times;
        std::wstring clean;
        clean.reserve(line.size());

        size_t i = 0;
        while (i < line.size()) {
            if (line[i] == L'[') {
                size_t close = line.find(L']', i + 1);
                if (close != std::wstring::npos && close - i >= 5 && close - i <= 12) {
                    std::wstring inner = line.substr(i + 1, close - i - 1);
                    size_t colon = inner.find(L':');
                    if (colon != std::wstring::npos && colon >= 1 && colon <= 3 && colon + 3 <= inner.size()) {
                        bool ok = true;
                        for (size_t k = 0; k < colon; ++k) if (inner[k] < L'0' || inner[k] > L'9') ok = false;
                        if (inner[colon + 1] < L'0' || inner[colon + 1] > L'9' ||
                            inner[colon + 2] < L'0' || inner[colon + 2] > L'9') ok = false;
                        double frac = 0.0;
                        if (ok && colon + 3 < inner.size()) {
                            wchar_t sep = inner[colon + 3];
                            if (sep != L'.' && sep != L':') ok = false;
                            else {
                                size_t flen = inner.size() - (colon + 4);
                                if (flen < 1 || flen > 3) ok = false;
                                else {
                                    int fval = 0;
                                    for (size_t k = colon + 4; k < inner.size(); ++k) {
                                        if (inner[k] < L'0' || inner[k] > L'9') { ok = false; break; }
                                        fval = fval * 10 + (inner[k] - L'0');
                                    }
                                    if (ok) {
                                        if (flen == 1) frac = fval / 10.0;
                                        else if (flen == 2) frac = fval / 100.0;
                                        else frac = fval / 1000.0;
                                    }
                                }
                            }
                        }
                        if (ok) {
                            int mm = std::stoi(inner.substr(0, colon));
                            int ss = std::stoi(inner.substr(colon + 1, 2));
                            double tsec = std::max(0.0, mm * 60.0 + ss + frac - offset_sec);
                            times.push_back(tsec);
                            i = close + 1;
                            continue;
                        }
                    }
                }
            }
            clean.push_back(line[i++]);
        }

        std::wstring trimmed = audio_tags::TrimWideStr(clean);
        if (!times.empty() && !trimmed.empty()) {
            for (double t : times) out.push_back(LyricLine{ t, trimmed });
        }

        if (nl == std::wstring::npos) break;
        line_start = nl + 1;
    }

    std::stable_sort(out.begin(), out.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.time_sec < b.time_sec;
    });
    return out;
}

inline bool RawToTrackLyrics(const std::wstring& raw, const std::wstring& source_label, TrackLyrics& out) {
    std::wstring trimmed = audio_tags::TrimWideStr(raw);
    if (trimmed.empty()) return false;
    auto synced = ParseLrc(trimmed);
    if (!synced.empty()) {
        std::wstring plain;
        for (size_t i = 0; i < synced.size(); ++i) {
            if (i > 0) plain += L"\n";
            plain += synced[i].text;
        }
        out.synced_lines = std::move(synced);
        out.plain_text = std::move(plain);
        out.is_synced = true;
        out.source_label = source_label;
        return true;
    }
    out.synced_lines.clear();
    out.plain_text = std::move(trimmed);
    out.is_synced = false;
    out.source_label = source_label;
    return true;
}

inline bool ItemToTrackLyrics(const LrclibItem& item, TrackLyrics& out) {
    std::wstring sr = audio_tags::TrimWideStr(theme::Utf8ToWide(item.synced_lyrics));
    std::wstring pr = audio_tags::TrimWideStr(theme::Utf8ToWide(item.plain_lyrics));
    if (sr.empty() && pr.empty()) return false;
    auto synced = sr.empty() ? std::vector<LyricLine>{} : ParseLrc(sr);
    if (pr.empty() && !synced.empty()) {
        for (size_t i = 0; i < synced.size(); ++i) {
            if (i > 0) pr += L"\n";
            pr += synced[i].text;
        }
    }
    out.synced_lines = std::move(synced);
    out.plain_text = std::move(pr);
    out.is_synced = !out.synced_lines.empty();
    out.source_label = L"LRCLIB";
    return true;
}

inline bool IsLikelyTruncated(const TrackLyrics& lyr, double target_duration_sec) {
    if (!lyr.is_synced || lyr.synced_lines.empty() || target_duration_sec < 90.0) return false;
    return lyr.synced_lines.back().time_sec < target_duration_sec * 0.58;
}

inline std::wstring CleanQueryTitle(const std::wstring& title) {
    std::wstring s = audio_tags::TrimWideStr(title);
    // Strip leading track number like "01 - ", "01. ", "1) "
    size_t i = 0;
    while (i < s.size() && s[i] >= L'0' && s[i] <= L'9' && i < 3) ++i;
    if (i > 0 && i < s.size()) {
        size_t j = i;
        while (j < s.size() && iswspace(s[j])) ++j;
        if (j < s.size() && (s[j] == L'-' || s[j] == L'.' || s[j] == L'_' || s[j] == L')')) {
            ++j;
            while (j < s.size() && iswspace(s[j])) ++j;
            if (j < s.size()) s = s.substr(j);
        }
    }
    // Strip trailing audio extension
    static const wchar_t* kExts[] = { L".flac", L".wav", L".mp3", L".m4a", L".dsf", L".dff", L".aiff", L".aif", L".ogg", L".opus" };
    for (const wchar_t* ext : kExts) {
        size_t el = std::wcslen(ext);
        if (s.size() > el && _wcsicmp(s.c_str() + s.size() - el, ext) == 0) {
            s.resize(s.size() - el);
            break;
        }
    }
    return audio_tags::TrimWideStr(s);
}

inline std::wstring CleanQueryArtist(const std::wstring& artist) {
    std::wstring s = audio_tags::TrimWideStr(artist);
    if (_wcsicmp(s.c_str(), L"Unknown Artist") == 0 || _wcsicmp(s.c_str(), L"Various Artists") == 0) return L"";
    return s;
}

inline std::wstring NormalizeCompare(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (iswspace(c) || std::wcschr(L"-_()[]'\"’‘・/", c) != nullptr) continue;
        out.push_back(static_cast<wchar_t>(towlower(c)));
    }
    return out;
}

inline bool PickBestSearchMatch(const std::string& body,
                                const std::wstring& target_title,
                                const std::wstring& target_artist,
                                double target_duration_sec,
                                bool require_duration_or_exact,
                                TrackLyrics& out) {
    auto items = ParseLrclibArray(body);
    if (items.empty()) return false;
    std::wstring norm_title = NormalizeCompare(target_title);
    std::wstring norm_artist = NormalizeCompare(target_artist);

    int best_score = (std::numeric_limits<int>::min)();
    bool has_best = false;
    TrackLyrics best;

    for (const auto& item : items) {
        TrackLyrics parsed;
        if (!ItemToTrackLyrics(item, parsed)) continue;
        std::wstring cand_title = NormalizeCompare(theme::Utf8ToWide(item.track_name));
        std::wstring cand_artist = NormalizeCompare(theme::Utf8ToWide(item.artist_name));
        double cand_dur = item.duration;

        bool title_exact = (!norm_title.empty() && cand_title == norm_title);
        bool title_loose = title_exact || (norm_title.size() >= 2 &&
            (cand_title.find(norm_title) != std::wstring::npos || norm_title.find(cand_title) != std::wstring::npos));
        bool artist_match = !norm_artist.empty() &&
            (cand_artist == norm_artist || cand_artist.find(norm_artist) != std::wstring::npos ||
             norm_artist.find(cand_artist) != std::wstring::npos);
        bool has_dur = (target_duration_sec > 5.0 && cand_dur > 5.0);
        double dur_diff = has_dur ? std::fabs(cand_dur - target_duration_sec) : 1e9;

        if (require_duration_or_exact && !artist_match) {
            if (!title_loose) continue;
            if (has_dur && dur_diff > 8.0) continue;
            if (!has_dur && !title_exact) continue;
        }

        int score = 0;
        if (parsed.is_synced) {
            score += 100;
            double eff_dur = (target_duration_sec > 5.0) ? target_duration_sec : cand_dur;
            if (eff_dur >= 90.0 && !parsed.synced_lines.empty()) {
                double cov = parsed.synced_lines.back().time_sec / eff_dur;
                if (cov >= 0.72) score += 95;
                else if (cov >= 0.58) score += 55;
                else if (cov < 0.45) score -= 110;
                else score -= 45;
            }
            score += std::min<int>(static_cast<int>(parsed.synced_lines.size()), 45);
        }
        if (title_exact) score += 70;
        else if (title_loose) score += 30;
        if (artist_match) score += 60;
        if (has_dur) {
            if (dur_diff <= 2.5) score += 55;
            else if (dur_diff <= 5.5) score += 30;
            else if (dur_diff <= 10.0) score += 10;
            else score -= 40;
        }
        if (score > best_score) {
            best_score = score;
            best = std::move(parsed);
            has_best = true;
        }
    }
    if (!has_best) return false;
    out = std::move(best);
    return true;
}

inline bool HttpGetLrclib(const std::wstring& path_and_query, std::string& out_body) {
    out_body.clear();
    HINTERNET h_sess = WinHttpOpen(kLrclibUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h_sess) return false;
    WinHttpSetTimeouts(h_sess, 6000, 6000, 7000, 8000);
    HINTERNET h_conn = WinHttpConnect(h_sess, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!h_conn) { WinHttpCloseHandle(h_sess); return false; }

    HINTERNET h_req = WinHttpOpenRequest(h_conn, L"GET", path_and_query.c_str(), nullptr,
                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!h_req) { WinHttpCloseHandle(h_conn); WinHttpCloseHandle(h_sess); return false; }

    WinHttpAddRequestHeaders(h_req, L"Accept: application/json\r\n", static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);

    bool ok = false;
    if (WinHttpSendRequest(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(h_req, nullptr)) {
        DWORD status = 0, slen = sizeof(status);
        WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
        if (status >= 200 && status <= 299) {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(h_req, &avail) && avail > 0) {
                if (out_body.size() > 2 * 1024 * 1024) break;
                size_t prev = out_body.size();
                out_body.resize(prev + avail);
                DWORD rd = 0;
                if (!WinHttpReadData(h_req, out_body.data() + prev, avail, &rd) || rd == 0) {
                    out_body.resize(prev);
                    break;
                }
                out_body.resize(prev + rd);
            }
            ok = !out_body.empty();
        }
    }
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_conn);
    WinHttpCloseHandle(h_sess);
    return ok;
}

inline bool LoadLocalLrc(const TrackInfo& tr, TrackLyrics& out) {
    std::error_code ec;
    std::filesystem::path audio_p(tr.file_path);
    std::filesystem::path dir = audio_p.parent_path();
    if (dir.empty()) return false;

    std::vector<std::filesystem::path> cands;
    if (!tr.is_cue_track) {
        cands.push_back(dir / (audio_p.stem().wstring() + L".lrc"));
    } else if (!tr.title.empty()) {
        cands.push_back(dir / (tr.title + L".lrc"));
    }

    std::filesystem::path found;
    for (const auto& c : cands) {
        if (std::filesystem::exists(c, ec) && std::filesystem::is_regular_file(c, ec)) {
            found = c; break;
        }
    }
    if (found.empty()) return false;
    std::ifstream f(found, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (bytes.empty() || bytes.size() > 512 * 1024) return false;
    std::wstring text = audio_tags::DecodeSmartBytes(bytes.data(), bytes.size());
    return RawToTrackLyrics(text, L"ローカル .lrc", out);
}

inline bool LoadEmbedded(const TrackInfo& tr, TrackLyrics& out) {
    if (tr.file_path.empty()) return false;
    std::wstring raw = audio_tags::ReadEmbeddedLyrics(tr.file_path);
    if (raw.empty()) return false;
    return RawToTrackLyrics(raw, L"埋め込み歌詞", out);
}

inline std::string CacheKeyFor(const TrackInfo& tr, double dur_sec) {
    int d = static_cast<int>(std::llround(dur_sec > 1.0 ? dur_sec : tr.duration_sec));
    std::string raw = theme::WideToUtf8(tr.TrackId()) + "|" +
                      theme::WideToUtf8(tr.title) + "|" +
                      theme::WideToUtf8(tr.artist) + "|" +
                      theme::WideToUtf8(tr.album) + "|" + std::to_string(d);
    return Sha256Hex32(raw);
}

inline bool ReadDiskCache(const std::wstring& cache_dir, const std::string& key, TrackLyrics& out) {
    auto p = std::filesystem::path(cache_dir) / (theme::Utf8ToWide(key) + L".json");
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (body.empty()) return false;

    size_t pos = 0;
    SkipJsonWs(body, pos);
    if (pos >= body.size() || body[pos] != '{') return false;
    ++pos;
    out = {};
    while (pos < body.size()) {
        SkipJsonWs(body, pos);
        if (pos >= body.size() || body[pos] == '}') break;
        if (body[pos] == ',') { ++pos; continue; }
        if (body[pos] != '"') { SkipJsonValue(body, pos); continue; }
        ++pos;
        std::string k;
        if (!ParseJsonStringLiteral(body, pos, k)) return false;
        SkipJsonWs(body, pos);
        if (pos >= body.size() || body[pos] != ':') return false;
        ++pos;
        SkipJsonWs(body, pos);
        if (k == "plainText" && pos < body.size() && body[pos] == '"') {
            ++pos; std::string v; ParseJsonStringLiteral(body, pos, v);
            out.plain_text = theme::Utf8ToWide(v);
        } else if (k == "sourceLabel" && pos < body.size() && body[pos] == '"') {
            ++pos; std::string v; ParseJsonStringLiteral(body, pos, v);
            out.source_label = theme::Utf8ToWide(v);
        } else if (k == "isSynced") {
            if (body.compare(pos, 4, "true") == 0) { out.is_synced = true; pos += 4; }
            else if (body.compare(pos, 5, "false") == 0) { out.is_synced = false; pos += 5; }
            else SkipJsonValue(body, pos);
        } else if (k == "syncedLines" && pos < body.size() && body[pos] == '[') {
            ++pos;
            while (pos < body.size()) {
                SkipJsonWs(body, pos);
                if (pos >= body.size() || body[pos] == ']') { if (pos < body.size()) ++pos; break; }
                if (body[pos] == ',') { ++pos; continue; }
                if (body[pos] != '{') { SkipJsonValue(body, pos); continue; }
                ++pos;
                LyricLine ln{};
                while (pos < body.size()) {
                    SkipJsonWs(body, pos);
                    if (pos >= body.size() || body[pos] == '}') { if (pos < body.size()) ++pos; break; }
                    if (body[pos] == ',') { ++pos; continue; }
                    if (body[pos] != '"') { SkipJsonValue(body, pos); continue; }
                    ++pos; std::string fk; ParseJsonStringLiteral(body, pos, fk);
                    SkipJsonWs(body, pos);
                    if (pos < body.size() && body[pos] == ':') ++pos;
                    SkipJsonWs(body, pos);
                    if (fk == "t") {
                        char* ep = nullptr;
                        ln.time_sec = std::strtod(body.c_str() + pos, &ep);
                        if (ep && ep > body.c_str() + pos) pos = static_cast<size_t>(ep - body.c_str());
                        else SkipJsonValue(body, pos);
                    } else if (fk == "s" && pos < body.size() && body[pos] == '"') {
                        ++pos; std::string sv; ParseJsonStringLiteral(body, pos, sv);
                        ln.text = theme::Utf8ToWide(sv);
                    } else {
                        SkipJsonValue(body, pos);
                    }
                }
                if (!ln.text.empty()) out.synced_lines.push_back(std::move(ln));
            }
        } else {
            SkipJsonValue(body, pos);
        }
    }
    out.is_synced = out.is_synced && !out.synced_lines.empty();
    if (out.source_label.empty()) out.source_label = L"LRCLIB";
    return !out.synced_lines.empty() || !out.plain_text.empty();
}

inline void WriteDiskCache(const std::wstring& cache_dir, const std::string& key, const TrackLyrics& lyr) {
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    auto p = std::filesystem::path(cache_dir) / (theme::Utf8ToWide(key) + L".json");
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return;
    f << "{\"isSynced\":" << (lyr.is_synced ? "true" : "false")
      << ",\"sourceLabel\":\"" << EscapeJsonUtf8(theme::WideToUtf8(lyr.source_label)) << "\""
      << ",\"plainText\":\"" << EscapeJsonUtf8(theme::WideToUtf8(lyr.plain_text)) << "\""
      << ",\"syncedLines\":[";
    for (size_t i = 0; i < lyr.synced_lines.size(); ++i) {
        if (i > 0) f << ",";
        char tb[32];
        std::snprintf(tb, sizeof(tb), "%.3f", lyr.synced_lines[i].time_sec);
        f << "{\"t\":" << tb << ",\"s\":\"" << EscapeJsonUtf8(theme::WideToUtf8(lyr.synced_lines[i].text)) << "\"}";
    }
    f << "]}";
}

inline bool FetchTrackLyricsSync(const TrackInfo& tr, double dur_sec, const std::wstring& cache_dir,
                                 bool force_refresh, TrackLyrics& out) {
    // Priority 1: Local sibling .lrc file
    if (LoadLocalLrc(tr, out)) return true;

    // Priority 2: Embedded audio file lyrics
    if (LoadEmbedded(tr, out)) return true;

    std::string key = CacheKeyFor(tr, dur_sec);
    // Priority 3: Disk cache
    if (!force_refresh && ReadDiskCache(cache_dir, key, out)) return true;

    // Priority 4: LRCLIB 4-stage online search
    std::wstring clean_title = CleanQueryTitle(tr.title);
    std::wstring clean_artist = CleanQueryArtist(tr.artist);
    std::wstring clean_album = audio_tags::TrimWideStr(tr.album);
    double dur = (dur_sec > 1.0) ? dur_sec : tr.duration_sec;
    if (clean_title.empty()) return false;

    std::string u_title = UrlEncodeUtf8(theme::WideToUtf8(clean_title));
    std::string u_artist = UrlEncodeUtf8(theme::WideToUtf8(clean_artist));
    std::string u_album = UrlEncodeUtf8(theme::WideToUtf8(clean_album));

    bool has_found = false;
    TrackLyrics found;
    bool has_short = false;
    TrackLyrics fallback_short;

    // Stage 1: Exact lookup /api/get
    if (!clean_artist.empty()) {
        std::string q = "/api/get?track_name=" + u_title + "&artist_name=" + u_artist;
        if (!clean_album.empty()) q += "&album_name=" + u_album;
        if (dur > 5.0) q += "&duration=" + std::to_string(static_cast<int>(std::llround(dur)));
        std::string body;
        if (HttpGetLrclib(theme::Utf8ToWide(q), body)) {
            size_t p = 0;
            LrclibItem item;
            TrackLyrics cand;
            if (ParseLrclibObject(body, p, item) && ItemToTrackLyrics(item, cand)) {
                if (IsLikelyTruncated(cand, dur)) { fallback_short = std::move(cand); has_short = true; }
                else { found = std::move(cand); has_found = true; }
            }
        }
    }

    // Stage 2: Structured /api/search?track_name&artist_name
    if (!has_found) {
        std::string q = "/api/search?track_name=" + u_title;
        if (!clean_artist.empty()) q += "&artist_name=" + u_artist;
        std::string body;
        TrackLyrics cand;
        if (HttpGetLrclib(theme::Utf8ToWide(q), body) &&
            PickBestSearchMatch(body, clean_title, clean_artist, dur, false, cand)) {
            if (IsLikelyTruncated(cand, dur)) {
                if (!has_short) { fallback_short = std::move(cand); has_short = true; }
            } else { found = std::move(cand); has_found = true; }
        }
    }

    // Stage 3: Title-only /api/search?track_name (critical for Japanese/CJK tracks indexed in Romaji)
    if (!has_found) {
        std::string q = "/api/search?track_name=" + u_title;
        std::string body;
        TrackLyrics cand;
        if (HttpGetLrclib(theme::Utf8ToWide(q), body) &&
            PickBestSearchMatch(body, clean_title, clean_artist, dur, true, cand)) {
            if (IsLikelyTruncated(cand, dur)) {
                if (!has_short) { fallback_short = std::move(cand); has_short = true; }
            } else { found = std::move(cand); has_found = true; }
        }
    }

    // Stage 4: Broad query /api/search?q=
    if (!has_found) {
        std::string q = "/api/search?q=" + u_title;
        std::string body;
        TrackLyrics cand;
        if (HttpGetLrclib(theme::Utf8ToWide(q), body) &&
            PickBestSearchMatch(body, clean_title, clean_artist, dur, true, cand)) {
            found = std::move(cand);
            has_found = true;
        }
    }

    if (has_found) {
        out = std::move(found);
        WriteDiskCache(cache_dir, key, out);
        return true;
    }
    if (has_short) {
        out = std::move(fallback_short);
        WriteDiskCache(cache_dir, key, out);
        return true;
    }
    return false;
}

} // namespace lyrics

struct LyricsResult {
    uint64_t req_id = 0;
    std::wstring track_id;
    bool found = false;
    TrackLyrics lyrics;
};

class AsyncLyricsLoader {
public:
    void SetTarget(HWND hwnd, const std::wstring& cache_dir) {
        hwnd_ = hwnd;
        cache_dir_ = cache_dir;
    }

    uint64_t Request(const TrackInfo& tr, double dur_sec, bool force_refresh) {
        uint64_t id = ++seq_;
        HWND target = hwnd_;
        std::wstring cdir = cache_dir_;
        TrackInfo copy = tr;
        std::thread([this, id, copy, dur_sec, cdir, force_refresh, target]() {
            TrackLyrics lyr;
            bool ok = lyrics::FetchTrackLyricsSync(copy, dur_sec, cdir, force_refresh, lyr);
            if (seq_.load() != id) return; // Superseded by newer track
            {
                std::lock_guard<std::mutex> lk(mu_);
                latest_.req_id = id;
                latest_.track_id = copy.TrackId();
                latest_.found = ok;
                latest_.lyrics = std::move(lyr);
                has_ready_ = true;
            }
            if (target) PostMessageW(target, WM_LYRICS_READY, 0, 0);
        }).detach();
        return id;
    }

    bool PopResult(LyricsResult& out) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!has_ready_) return false;
        out = std::move(latest_);
        has_ready_ = false;
        return true;
    }

private:
    HWND hwnd_ = nullptr;
    std::wstring cache_dir_;
    std::atomic<uint64_t> seq_{ 0 };
    std::mutex mu_;
    bool has_ready_ = false;
    LyricsResult latest_;
};

} // namespace aurallis
