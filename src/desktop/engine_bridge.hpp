#pragma once

#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <deque>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "preferences.hpp"
#include "theme.hpp"

namespace aurallis {

constexpr UINT WM_ENGINE_EVENT = WM_APP + 10;

struct EngineEvent {
    enum class Kind { StdoutLine, StderrLine, Exited, ScanDone };
    Kind kind = Kind::StdoutLine;
    std::string text;
    int exit_code = 0;
    DeviceCatalog catalog;
};

class EngineBridge {
public:
    EngineBridge(const std::wstring& app_dir, HWND notify_hwnd)
        : app_dir_(app_dir), hwnd_(notify_hwnd) {
        engine_exe_ = (std::filesystem::path(app_dir) / L"bin" / L"AurallisCoreEngine.exe").wstring();
    }

    ~EngineBridge() {
        ForceStop();
        JoinThreads();
    }

    const std::wstring& EngineExe() const { return engine_exe_; }
    bool IsRunning() const { return running_.load(); }

    void PopEvents(std::vector<EngineEvent>& out) {
        std::lock_guard<std::mutex> lk(ev_mu_);
        while (!events_.empty()) {
            out.push_back(std::move(events_.front()));
            events_.pop_front();
        }
    }

    void ScanDevicesAsync() {
        if (scanning_.exchange(true)) return;
        std::thread([this]() {
            DeviceCatalog cat = ScanDevicesSync();
            EngineEvent ev;
            ev.kind = EngineEvent::Kind::ScanDone;
            ev.catalog = std::move(cat);
            PushEvent(std::move(ev));
            scanning_.store(false);
        }).detach();
    }

    bool Start(const Preferences& prefs, bool muted, const std::wstring& predsp_path, bool player_mode, std::string& err_out) {
        if (running_.load()) return false;
        JoinThreads();

        if (!std::filesystem::exists(engine_exe_)) {
            err_out = "AurallisCoreEngine.exe not found in isolated bin folder.";
            return false;
        }

        // Unique named stop event
        static std::atomic<uint64_t> seq{ 1 };
        std::wstring stop_name = L"Local\\AurallisCore.Stop." +
            std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(seq.fetch_add(1));
        stop_event_ = CreateEventW(nullptr, TRUE, FALSE, stop_name.c_str());
        if (!stop_event_) {
            err_out = "Failed to create stop event.";
            return false;
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE stdin_r = nullptr, stdin_w = nullptr;
        HANDLE stdout_r = nullptr, stdout_w = nullptr;
        HANDLE stderr_r = nullptr, stderr_w = nullptr;

        if (!CreatePipe(&stdin_r, &stdin_w, &sa, 0) ||
            !CreatePipe(&stdout_r, &stdout_w, &sa, 0) ||
            !CreatePipe(&stderr_r, &stderr_w, &sa, 0)) {
            CloseHandleSafe(stdin_r); CloseHandleSafe(stdin_w);
            CloseHandleSafe(stdout_r); CloseHandleSafe(stdout_w);
            CloseHandleSafe(stderr_r); CloseHandleSafe(stderr_w);
            CloseHandleSafe(stop_event_);
            err_out = "Failed to create IPC pipes.";
            return false;
        }
        SetHandleInformation(stdin_w, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(stdout_r, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(stderr_r, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = stdin_r;
        si.hStdOutput = stdout_w;
        si.hStdError = stderr_w;

        std::wstring args = prefs.BuildEngineArguments(stop_name, muted, predsp_path, player_mode);
        std::wstring cmd = Preferences::QuoteArg(engine_exe_) + L" " + args;
        std::wstring work_dir = std::filesystem::path(engine_exe_).parent_path().wstring();

        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
        cmd_mut.push_back(L'\0');

        BOOL ok = CreateProcessW(
            engine_exe_.c_str(), cmd_mut.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | HIGH_PRIORITY_CLASS,
            nullptr, work_dir.c_str(), &si, &pi);

        CloseHandleSafe(stdin_r);
        CloseHandleSafe(stdout_w);
        CloseHandleSafe(stderr_w);

        if (!ok) {
            CloseHandleSafe(stdin_w);
            CloseHandleSafe(stdout_r);
            CloseHandleSafe(stderr_r);
            CloseHandleSafe(stop_event_);
            err_out = "CreateProcessW failed for AurallisCoreEngine.exe (err=" + std::to_string(GetLastError()) + ")";
            return false;
        }

        CloseHandle(pi.hThread);
        proc_handle_ = pi.hProcess;
        {
            std::lock_guard<std::mutex> lk(stdin_mu_);
            stdin_write_ = stdin_w;
        }
        running_.store(true);

        stdout_thread_ = std::thread([this, stdout_r]() {
            ReadPipeLines(stdout_r, false);
            CloseHandle(stdout_r);
        });
        stderr_thread_ = std::thread([this, stderr_r]() {
            ReadPipeLines(stderr_r, true);
            CloseHandle(stderr_r);
        });
        wait_thread_ = std::thread([this]() {
            WaitForSingleObject(proc_handle_, INFINITE);
            DWORD code = 0;
            GetExitCodeProcess(proc_handle_, &code);
            running_.store(false);
            CloseStdin();
            CloseHandleSafe(stop_event_);
            EngineEvent ev;
            ev.kind = EngineEvent::Kind::Exited;
            ev.exit_code = static_cast<int>(code);
            PushEvent(std::move(ev));
        });

        return true;
    }

    void SendCommand(const std::string& cmd) {
        if (cmd.empty()) return;
        std::lock_guard<std::mutex> lk(stdin_mu_);
        if (!stdin_write_) return;
        std::string payload = cmd + "\n";
        DWORD written = 0;
        WriteFile(stdin_write_, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr);
    }

    void RequestStop() {
        CloseStdin();
        if (stop_event_) SetEvent(stop_event_);
    }

    void ForceStop() {
        CloseStdin();
        if (stop_event_) SetEvent(stop_event_);
        if (proc_handle_ && running_.load()) {
            TerminateProcess(proc_handle_, 1);
        }
    }

    std::string RunDiagnoseSync(const std::string& asio_driver) {
        if (!std::filesystem::exists(engine_exe_)) return "AurallisCoreEngine.exe not found.";
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE out_r = nullptr, out_w = nullptr;
        if (!CreatePipe(&out_r, &out_w, &sa, 0)) return "Pipe failed.";
        SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = out_w;
        si.hStdError = out_w;

        std::wstring cmd = Preferences::QuoteArg(engine_exe_) + L" --diagnose";
        if (!asio_driver.empty()) cmd += L" --asio-driver " + Preferences::QuoteArg(theme::Utf8ToWide(asio_driver));
        std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
        cmd_mut.push_back(L'\0');
        std::wstring work_dir = std::filesystem::path(engine_exe_).parent_path().wstring();

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(engine_exe_.c_str(), cmd_mut.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW, nullptr, work_dir.c_str(), &si, &pi);
        CloseHandle(out_w);
        if (!ok) { CloseHandle(out_r); return "CreateProcess failed."; }
        std::string all;
        char buf[4096];
        DWORD nread = 0;
        while (ReadFile(out_r, buf, sizeof(buf), &nread, nullptr) && nread > 0) all.append(buf, nread);
        CloseHandle(out_r);
        WaitForSingleObject(pi.hProcess, 10000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return all;
    }

    static bool IsAsioDriverRegistered() {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\Aurallis Core", 0, KEY_READ | KEY_WOW64_64KEY, &hk) == ERROR_SUCCESS) {
            RegCloseKey(hk);
            return true;
        }
        return false;
    }

    static bool IsAsioInUse() {
        HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\AurallisCore.Pcm.v1");
        if (h) { CloseHandle(h); return true; }
        return GetLastError() == ERROR_ACCESS_DENIED;
    }

private:
    static void CloseHandleSafe(HANDLE& h) {
        if (h) { CloseHandle(h); h = nullptr; }
    }

    void CloseStdin() {
        std::lock_guard<std::mutex> lk(stdin_mu_);
        CloseHandleSafe(stdin_write_);
    }

    void JoinThreads() {
        if (wait_thread_.joinable()) wait_thread_.join();
        if (stdout_thread_.joinable()) stdout_thread_.join();
        if (stderr_thread_.joinable()) stderr_thread_.join();
        CloseHandleSafe(proc_handle_);
        CloseHandleSafe(stop_event_);
    }

    void PushEvent(EngineEvent&& ev) {
        bool should_notify = false;
        {
            std::lock_guard<std::mutex> lk(ev_mu_);
            should_notify = events_.empty();
            events_.push_back(std::move(ev));
        }
        if (should_notify && hwnd_) {
            PostMessageW(hwnd_, WM_ENGINE_EVENT, 0, 0);
        }
    }

    void ReadPipeLines(HANDLE pipe, bool is_err) {
        char buf[4096];
        std::string accum;
        DWORD nread = 0;
        while (ReadFile(pipe, buf, sizeof(buf), &nread, nullptr) && nread > 0) {
            accum.append(buf, nread);
            size_t pos = 0;
            while (true) {
                size_t nl = accum.find('\n', pos);
                if (nl == std::string::npos) break;
                std::string line = accum.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                EngineEvent ev;
                ev.kind = is_err ? EngineEvent::Kind::StderrLine : EngineEvent::Kind::StdoutLine;
                ev.text = std::move(line);
                PushEvent(std::move(ev));
                pos = nl + 1;
            }
            if (pos > 0) accum.erase(0, pos);
        }
        if (!accum.empty()) {
            if (accum.back() == '\r') accum.pop_back();
            EngineEvent ev;
            ev.kind = is_err ? EngineEvent::Kind::StderrLine : EngineEvent::Kind::StdoutLine;
            ev.text = std::move(accum);
            PushEvent(std::move(ev));
        }
    }

    DeviceCatalog ScanDevicesSync() {
        DeviceCatalog cat;
        if (!std::filesystem::exists(engine_exe_)) return cat;

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE out_r = nullptr, out_w = nullptr;
        if (!CreatePipe(&out_r, &out_w, &sa, 0)) return cat;
        SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = out_w;
        si.hStdError = out_w;

        std::wstring cmd = Preferences::QuoteArg(engine_exe_) + L" --list-tsv";
        std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
        cmd_mut.push_back(L'\0');
        std::wstring work_dir = std::filesystem::path(engine_exe_).parent_path().wstring();

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(engine_exe_.c_str(), cmd_mut.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW, nullptr, work_dir.c_str(), &si, &pi);
        CloseHandle(out_w);
        if (!ok) {
            CloseHandle(out_r);
            return cat;
        }

        std::string all;
        char buf[4096];
        DWORD nread = 0;
        while (ReadFile(out_r, buf, sizeof(buf), &nread, nullptr) && nread > 0) {
            all.append(buf, nread);
        }
        CloseHandle(out_r);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        std::istringstream iss(all);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> f;
            size_t s = 0;
            while (true) {
                size_t t = line.find('\t', s);
                if (t == std::string::npos) { f.push_back(line.substr(s)); break; }
                f.push_back(line.substr(s, t - s));
                s = t + 1;
            }
            if (f.size() == 3 && f[0] == "WASAPI") {
                cat.endpoints.push_back({ f[1], theme::Utf8ToWide(f[2]), 0, 512 });
            } else if (f.size() == 3 && f[0] == "WASAPI_IN") {
                cat.capture_endpoints.push_back({ f[1], theme::Utf8ToWide(f[2]), 0, 512 });
            } else if (f.size() == 2 && f[0] == "ASIO" && f[1] != "Aurallis Core" && f[1] != "DSD Bridge") {
                cat.drivers.push_back({ f[1], theme::Utf8ToWide(f[1]), 0, 512 });
            } else if (f.size() == 3 && f[0] == "FILTER") {
                cat.filters.push_back({ f[1], theme::Utf8ToWide(f[1]), 0, 512 });
            } else if ((f.size() == 4 || f.size() == 5) && f[0] == "MOD") {
                int mn = 64, mx = 512;
                try {
                    mn = std::stoi(f[3]);
                    if (f.size() == 5) mx = std::stoi(f[4]);
                } catch (...) {}
                cat.modulators.push_back({ f[1], theme::Utf8ToWide(f[2]), mn, mx });
            } else if (f.size() == 4 && f[0] == "PCMSHAPER") {
                int mn = 44100;
                try { mn = std::stoi(f[3]); } catch (...) {}
                cat.pcm_shapers.push_back({ f[1], theme::Utf8ToWide(f[2]), mn, 768000 });
            } else if (f.size() == 3 && f[0] == "GPU") {
                cat.gpus.push_back({ f[1], theme::Utf8ToWide(f[2]), 0, 512 });
            }
        }
        return cat;
    }

    std::wstring app_dir_;
    std::wstring engine_exe_;
    HWND hwnd_ = nullptr;
    HANDLE proc_handle_ = nullptr;
    HANDLE stop_event_ = nullptr;
    HANDLE stdin_write_ = nullptr;
    std::mutex stdin_mu_;
    std::mutex ev_mu_;
    std::deque<EngineEvent> events_;
    std::atomic<bool> running_{ false };
    std::atomic<bool> scanning_{ false };
    std::thread stdout_thread_;
    std::thread stderr_thread_;
    std::thread wait_thread_;
};

} // namespace aurallis
