#pragma once

#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <thread>
#include <vector>
#include "theme.hpp"

namespace aurallis {

struct UpdateInfo {
    bool ok = false;
    std::wstring error;
    std::string current_version;
    std::string latest_version;
    std::string tag_name;
    std::string release_url;
    std::string release_notes;
    std::string asset_name;
    std::string asset_url;
    int64_t asset_size = 0;
    std::string expected_sha256;
    bool update_available = false;
};

struct UpdateDownloadResult {
    bool ok = false;
    std::wstring zip_path;
    std::wstring error;
};

namespace updater {

constexpr const wchar_t* kCurrentVersionW = L"2.1.0";
constexpr const char* kCurrentVersion = "2.1.0";
constexpr const char* kRepoReleasesUrl = "https://github.com/hamu-Aurallis/AurallisCore/releases";

inline std::array<int, 4> ParseVersion(const std::string& text) {
    std::array<int, 4> v{ 0, 0, 0, 0 };
    std::regex re(R"((\d+)\.(\d+)(?:\.(\d+))?(?:\.(\d+))?)");
    std::smatch m;
    if (std::regex_search(text, m, re)) {
        for (int i = 0; i < 4; ++i) {
            if (m[static_cast<size_t>(i + 1)].matched) {
                try { v[static_cast<size_t>(i)] = std::stoi(m[static_cast<size_t>(i + 1)].str()); } catch (...) {}
            }
        }
    }
    return v;
}

inline std::string UnescapeJson(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c != '\\' || i + 1 >= raw.size()) { out.push_back(c); continue; }
        char n = raw[++i];
        if (n == '"') out.push_back('"');
        else if (n == '\\') out.push_back('\\');
        else if (n == '/') out.push_back('/');
        else if (n == 'n') out.push_back('\n');
        else if (n == 'r') out.push_back('\r');
        else if (n == 't') out.push_back('\t');
        else if (n == 'u' && i + 4 < raw.size()) {
            unsigned code = 0;
            if (std::sscanf(raw.substr(i + 1, 4).c_str(), "%4x", &code) == 1) {
                if (code < 0x80) out.push_back(static_cast<char>(code));
                else {
                    wchar_t wc = static_cast<wchar_t>(code);
                    out += theme::WideToUtf8(std::wstring(1, wc));
                }
                i += 4;
            }
        } else {
            out.push_back(n);
        }
    }
    return out;
}

inline std::string ExtractJsonString(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"";
    try {
        std::regex re(pat);
        std::smatch m;
        if (std::regex_search(json, m, re)) return UnescapeJson(m[1].str());
    } catch (...) {}
    return "";
}

inline bool IsAllowedDownloadUrl(const std::string& url) {
    auto starts_ci = [&](const char* prefix) {
        size_t n = std::strlen(prefix);
        if (url.size() < n) return false;
        return _strnicmp(url.c_str(), prefix, n) == 0;
    };
    return starts_ci("https://github.com/hamu-Aurallis/AurallisCore/") ||
           starts_ci("https://objects.githubusercontent.com/") ||
           starts_ci("https://release-assets.githubusercontent.com/");
}

inline bool WinHttpGetString(const std::wstring& url, const std::wstring& user_agent,
                             const std::wstring& accept, std::string& out_body, std::wstring& out_err) {
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) { out_err = L"Invalid URL"; return false; }

    HINTERNET hSession = WinHttpOpen(user_agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { out_err = L"WinHttpOpen failed"; return false; }
    WinHttpSetTimeouts(hSession, 10000, 10000, 10000, 10000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); out_err = L"Connection failed"; return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); out_err = L"OpenRequest failed"; return false; }

    std::wstring hdrs = L"Accept: " + accept + L"\r\n";
    BOOL ok = WinHttpSendRequest(hReq, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(hReq, nullptr);
    DWORD status = 0, sz = sizeof(status);
    if (ok) WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    if (!ok || status < 200 || status >= 300) {
        out_err = ok ? (L"HTTP " + std::to_wstring(status)) : L"Network request failed";
        WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return false;
    }

    out_body.clear();
    char buf[16384];
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        DWORD to_read = std::min<DWORD>(avail, sizeof(buf));
        DWORD read = 0;
        if (!WinHttpReadData(hReq, buf, to_read, &read) || read == 0) break;
        out_body.append(buf, read);
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return true;
}

inline std::string ComputeFileSha256(const std::wstring& path) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return "";
    DWORD obj_len = 0, cb = 0;
    BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb, 0);
    std::vector<UCHAR> obj(obj_len);
    if (!BCRYPT_SUCCESS(BCryptCreateHash(hAlg, &hHash, obj.data(), obj_len, nullptr, 0, 0))) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }

    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    char buf[65536];
    while (f) {
        f.read(buf, sizeof(buf));
        auto n = f.gcount();
        if (n > 0) BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf), static_cast<ULONG>(n), 0);
    }
    UCHAR digest[32]{};
    BCryptFinishHash(hHash, digest, 32, 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    static const char* kHex = "0123456789ABCDEF";
    std::string hex;
    hex.reserve(64);
    for (int i = 0; i < 32; ++i) {
        hex.push_back(kHex[(digest[i] >> 4) & 0xF]);
        hex.push_back(kHex[digest[i] & 0xF]);
    }
    return hex;
}

inline UpdateInfo CheckLatestSync(const std::string& current_ver = kCurrentVersion) {
    UpdateInfo info;
    info.current_version = current_ver;
    info.release_url = kRepoReleasesUrl;

    std::string json;
    std::wstring err;
    std::wstring ua = L"AurallisCore/" + theme::Utf8ToWide(current_ver);
    if (!WinHttpGetString(L"https://api.github.com/repos/hamu-Aurallis/AurallisCore/releases/latest",
                          ua, L"application/vnd.github+json", json, err)) {
        info.ok = false;
        info.error = err;
        return info;
    }

    info.tag_name = ExtractJsonString(json, "tag_name");
    std::string html = ExtractJsonString(json, "html_url");
    if (!html.empty()) info.release_url = html;
    info.release_notes = ExtractJsonString(json, "body");

    auto cur_v = ParseVersion(current_ver);
    auto lat_v = ParseVersion(info.tag_name);
    info.latest_version = std::to_string(lat_v[0]) + "." + std::to_string(lat_v[1]) + "." + std::to_string(lat_v[2]);
    info.update_available = (lat_v > cur_v);

    // Find win-x64 .zip asset
    try {
        std::regex url_re(R"(\"browser_download_url\"\s*:\s*\"([^\"]+\.zip)\")", std::regex::icase);
        for (std::sregex_iterator it(json.begin(), json.end(), url_re), end; it != end; ++it) {
            std::string url = UnescapeJson((*it)[1].str());
            auto slash = url.find_last_of('/');
            std::string name = (slash != std::string::npos) ? url.substr(slash + 1) : url;
            bool is_win64 = (name.find("win-x64") != std::string::npos || name.find("win64") != std::string::npos);
            if (is_win64 || info.asset_url.empty()) {
                info.asset_name = name;
                info.asset_url = url;
                size_t pos = static_cast<size_t>(it->position());
                size_t ctx_start = (pos > 600) ? (pos - 600) : 0;
                std::string ctx = json.substr(ctx_start, std::min<size_t>(json.size() - ctx_start, 800));
                std::smatch sm;
                if (std::regex_search(ctx, sm, std::regex(R"(\"size\"\s*:\s*(\d+))"))) {
                    try { info.asset_size = std::stoll(sm[1].str()); } catch (...) {}
                }
                if (std::regex_search(ctx, sm, std::regex(R"(\"digest\"\s*:\s*\"sha256:([0-9A-Fa-f]{64})\")", std::regex::icase))) {
                    info.expected_sha256 = sm[1].str();
                    for (auto& c : info.expected_sha256) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                }
            }
        }
        if (info.expected_sha256.empty() && !info.release_notes.empty()) {
            std::smatch sm;
            if (std::regex_search(info.release_notes, sm, std::regex(R"(SHA-?256[^\r\n0-9A-Fa-f]{0,24}([0-9A-Fa-f]{64}))", std::regex::icase))) {
                info.expected_sha256 = sm[1].str();
                for (auto& c : info.expected_sha256) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
    } catch (...) {}

    info.ok = true;
    return info;
}

inline UpdateDownloadResult DownloadAndVerifySync(const UpdateInfo& info, HWND notify_hwnd, UINT progress_msg) {
    UpdateDownloadResult res;
    if (!IsAllowedDownloadUrl(info.asset_url)) {
        res.error = L"Unsupported download URL";
        return res;
    }

    wchar_t tmp_base[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp_base);
    std::filesystem::path temp_dir = std::filesystem::path(tmp_base) / L"AurallisCore-Update";
    std::error_code ec;
    std::filesystem::create_directories(temp_dir, ec);
    std::wstring fname = info.asset_name.empty() ? L"AurallisCore-update.zip" : theme::Utf8ToWide(info.asset_name);
    std::filesystem::path zip_path = temp_dir / std::filesystem::path(fname).filename();
    std::filesystem::remove(zip_path, ec);

    std::wstring url = theme::Utf8ToWide(info.asset_url);
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) { res.error = L"Invalid asset URL"; return res; }

    HINTERNET hSession = WinHttpOpen((L"AurallisCore/" + theme::Utf8ToWide(info.current_version)).c_str(),
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { res.error = L"WinHttpOpen failed"; return res; }
    WinHttpSetTimeouts(hSession, 30000, 30000, 30000, 30000);
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); res.error = L"Connection failed"; return res; }

    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); res.error = L"OpenRequest failed"; return res; }

    BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(hReq, nullptr);
    DWORD status = 0, sz = sizeof(status);
    if (ok) WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    if (!ok || status < 200 || status >= 300) {
        res.error = ok ? (L"HTTP " + std::to_wstring(status)) : L"Download failed";
        WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return res;
    }

    int64_t total = info.asset_size;
    wchar_t cl_buf[64]{}; DWORD cl_sz = sizeof(cl_buf);
    if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, cl_buf, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
        try { int64_t parsed = std::stoll(cl_buf); if (parsed > 0) total = parsed; } catch (...) {}
    }

    std::ofstream out(zip_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        res.error = L"Cannot write temporary zip file";
        WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return res;
    }

    char buf[65536];
    int64_t copied = 0;
    int last_pct = -1;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        DWORD to_read = std::min<DWORD>(avail, sizeof(buf));
        DWORD read = 0;
        if (!WinHttpReadData(hReq, buf, to_read, &read) || read == 0) break;
        out.write(buf, read);
        copied += read;
        if (total > 0 && notify_hwnd) {
            int pct = static_cast<int>(std::min<int64_t>(100, (copied * 100) / total));
            if (pct != last_pct) { last_pct = pct; PostMessageW(notify_hwnd, progress_msg, static_cast<WPARAM>(pct), 0); }
        }
    }
    out.close();
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (notify_hwnd) PostMessageW(notify_hwnd, progress_msg, 100, 0);

    if (!info.expected_sha256.empty()) {
        std::string actual = ComputeFileSha256(zip_path.wstring());
        if (_stricmp(actual.c_str(), info.expected_sha256.c_str()) != 0) {
            std::filesystem::remove(zip_path, ec);
            res.error = L"SHA-256 verification failed";
            return res;
        }
    }

    res.ok = true;
    res.zip_path = zip_path.wstring();
    return res;
}

// Launch isolated self-update script strictly targeting `app_dir` (never modifies external folders)
inline bool LaunchSelfUpdateScript(const std::wstring& zip_path, const std::wstring& app_dir, DWORD current_pid) {
    wchar_t tmp_base[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp_base);
    std::filesystem::path temp_dir = std::filesystem::path(tmp_base) / L"AurallisCore-Update";
    std::error_code ec;
    std::filesystem::create_directories(temp_dir, ec);
    std::filesystem::path script_path = temp_dir / L"apply-update.ps1";

    std::ofstream f(script_path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    f.write(reinterpret_cast<const char*>(bom), 3);
    f << "param([string]$ZipPath, [string]$AppDir, [int]$WaitPid)\n"
      << "$ErrorActionPreference = 'Stop'\n"
      << "for ($i = 0; $i -lt 80; $i++) {\n"
      << "    if (-not (Get-Process -Id $WaitPid -ErrorAction SilentlyContinue)) { break }\n"
      << "    Start-Sleep -Milliseconds 250\n"
      << "}\n"
      << "Start-Sleep -Milliseconds 350\n"
      << "$stage = Join-Path (Split-Path $ZipPath -Parent) ('stage-' + [Guid]::NewGuid().ToString('N'))\n"
      << "New-Item -ItemType Directory -Force -Path $stage | Out-Null\n"
      << "Add-Type -AssemblyName System.IO.Compression.FileSystem\n"
      << "[System.IO.Compression.ZipFile]::ExtractToDirectory($ZipPath, $stage)\n"
      << "$srcRoot = $stage\n"
      << "if (-not (Test-Path -LiteralPath (Join-Path $srcRoot 'AurallisCore.exe')) -and -not (Test-Path -LiteralPath (Join-Path $srcRoot 'AurallisCoreNext.exe'))) {\n"
      << "    $sub = Get-ChildItem -LiteralPath $stage -Directory | Select-Object -First 1\n"
      << "    if ($sub) { $srcRoot = $sub.FullName }\n"
      << "}\n"
      << "$srcPrefix = $srcRoot.TrimEnd('\\') + '\\'\n"
      << "$files = Get-ChildItem -LiteralPath $srcRoot -Recurse -File\n"
      << "foreach ($f in $files) {\n"
      << "    $rel = $f.FullName.Substring($srcPrefix.Length)\n"
      << "    $dst = Join-Path $AppDir $rel\n"
      << "    $dstDir = Split-Path $dst -Parent\n"
      << "    if (-not (Test-Path -LiteralPath $dstDir)) { New-Item -ItemType Directory -Force -Path $dstDir | Out-Null }\n"
      << "    for ($try = 0; $try -lt 12; $try++) {\n"
      << "        try {\n"
      << "            Copy-Item -LiteralPath $f.FullName -Destination $dst -Force\n"
      << "            Unblock-File -LiteralPath $dst -ErrorAction SilentlyContinue\n"
      << "            break\n"
      << "        } catch {\n"
      << "            if ($try -eq 11) { throw }\n"
      << "            Start-Sleep -Milliseconds 300\n"
      << "        }\n"
      << "    }\n"
      << "}\n"
      << "$exe = Join-Path $AppDir 'AurallisCore.exe'\n"
      << "if (Test-Path -LiteralPath $exe) { Start-Process -FilePath $exe -WorkingDirectory $AppDir }\n"
      << "Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue\n"
      << "Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue\n";
    f.close();

    std::wstring clean_dir = app_dir;
    while (!clean_dir.empty() && (clean_dir.back() == L'\\' || clean_dir.back() == L'/')) clean_dir.pop_back();
    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
                       script_path.wstring() + L"\" -ZipPath \"" + zip_path + L"\" -AppDir \"" +
                       clean_dir + L"\" -WaitPid " + std::to_wstring(current_pid);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, temp_dir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    return false;
}

} // namespace updater
} // namespace aurallis
