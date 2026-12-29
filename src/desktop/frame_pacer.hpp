#pragma once

#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace aurallis {

constexpr UINT WM_FRAME_TICK = WM_APP + 25;

struct FramePacerStats {
    bool active = false;
    bool dwm_paced = false;
    int target_fps = 120;
    int dwm_divisor = 0;
    double monitor_hz = 0.0;
    uint64_t ticks_posted = 0;
    uint64_t ticks_acked = 0;
    uint64_t ticks_timeout = 0;
    uint64_t dwm_fast_returns = 0;
    uint64_t dwm_failures = 0;
    std::string fallback_reason;
};

// DWM-VSync-locked steady-cadence frame pacer (60..240 Hz) with strict input-safety guards:
// 1. Waits for UI thread AcknowledgeTick() AFTER OnAnimTick()+Present1() finishes.
// 2. Enforces a guaranteed kMinIdleGap (2 ms) empty-queue breathing gap after every frame
//    so Win32 mouse/keyboard input and WM_PAINT are NEVER starved on 60Hz or 120Hz monitors.
// 3. Detects fast-returning / broken DwmFlush() (common on multi-monitor, RDP, hybrid iGPU/dGPU)
//    and automatically falls back to high-resolution waitable timer pacing.
class FramePacer {
public:
    ~FramePacer() { StopThread(); }

    void StartThread(HWND hwnd) {
        hwnd_ = hwnd;
        if (thread_.joinable()) return;
        quit_.store(false);
        thread_ = std::thread([this]() { Run(); });
    }

    void StopThread() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            quit_.store(true);
            active_ = false;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    void Configure(bool active, int fps) {
        if (fps < 30) fps = 60;
        if (fps > 240) fps = 240;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (active_ == active && target_fps_ == fps) return;
            active_ = active;
            target_fps_ = fps;
        }
        cv_.notify_all();
    }

    void AcknowledgeTick() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (pending_.exchange(false, std::memory_order_acq_rel)) {
                ++ticks_acked_;
            }
        }
        cv_.notify_one();
    }

    // True when DwmFlush() is reliably pacing VSync in the background thread (UI can submit with syncInterval=0)
    bool IsDwmPaced() const { return dwm_paced_.load(std::memory_order_acquire); }

    FramePacerStats SnapshotStats() {
        std::lock_guard<std::mutex> lk(mu_);
        FramePacerStats st{};
        st.active = active_;
        st.dwm_paced = dwm_paced_.load(std::memory_order_acquire);
        st.target_fps = target_fps_;
        st.dwm_divisor = last_dwm_divisor_;
        st.monitor_hz = last_mon_hz_;
        st.ticks_posted = ticks_posted_;
        st.ticks_acked = ticks_acked_;
        st.ticks_timeout = ticks_timeout_;
        st.dwm_fast_returns = dwm_fast_returns_;
        st.dwm_failures = dwm_failures_;
        st.fallback_reason = fallback_reason_;
        return st;
    }

    static double QueryDwmRefreshHz() {
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof(ti);
        if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) &&
            ti.rateRefresh.uiNumerator > 0 && ti.rateRefresh.uiDenominator > 0) {
            double hz = static_cast<double>(ti.rateRefresh.uiNumerator) /
                        static_cast<double>(ti.rateRefresh.uiDenominator);
            if (hz >= 24.0 && hz <= 500.0) return hz;
        }
        return 0.0;
    }

private:
    void Run() {
        constexpr DWORD kHighResFlag = 0x00000002;
        HANDLE hTimer = CreateWaitableTimerExW(nullptr, nullptr, kHighResFlag, TIMER_ALL_ACCESS);
        bool mm_period_on = false;
        constexpr auto kMinIdleGap = std::chrono::milliseconds(2);

        while (true) {
            int fps = 120;
            {
                std::unique_lock<std::mutex> lk(mu_);
                if (!active_ && !quit_.load()) {
                    dwm_paced_.store(false, std::memory_order_release);
                    if (mm_period_on) { timeEndPeriod(1); mm_period_on = false; }
                    cv_.wait(lk, [this]() { return active_ || quit_.load(); });
                }
                if (quit_.load()) break;
                fps = target_fps_;
            }

            if (!mm_period_on) {
                timeBeginPeriod(1);
                mm_period_on = true;
            }

            double mon_hz = QueryDwmRefreshHz();
            int dwm_divisor = 0;
            std::string reason = "none";
            if (mon_hz >= 24.0) {
                if (fps >= static_cast<int>(std::round(mon_hz)) - 2) {
                    dwm_divisor = 1; // 1:1 native VSync lock (e.g. 60fps @ 60Hz or 120fps @ 60Hz/120Hz)
                } else {
                    double ratio = mon_hz / static_cast<double>(fps);
                    int nearest = static_cast<int>(std::round(ratio));
                    if (nearest >= 1 && nearest <= 4 && std::fabs(ratio - nearest) < 0.08) {
                        dwm_divisor = nearest;
                    } else {
                        reason = "non_integer_divisor";
                    }
                }
            } else {
                reason = "dwm_timing_unavailable";
            }

            // Cap timer fallback rate to monitor refresh rate when known so 120fps on 60Hz never overshoots VSync
            int eff_timer_fps = fps;
            if (mon_hz >= 24.0) {
                int mon_ceil = static_cast<int>(std::ceil(mon_hz));
                if (eff_timer_fps > mon_ceil) eff_timer_fps = mon_ceil;
            }
            auto period_ns = std::chrono::nanoseconds(1000000000LL / std::max(30, eff_timer_fps));
            double expected_dwm_ms = (mon_hz >= 24.0 && dwm_divisor > 0) ? (1000.0 * dwm_divisor / mon_hz) : 16.6;

            {
                std::lock_guard<std::mutex> lk(mu_);
                last_mon_hz_ = mon_hz;
                last_dwm_divisor_ = dwm_divisor;
                if (dwm_divisor == 0) fallback_reason_ = reason;
                else fallback_reason_ = "dwm_active";
            }

            auto next_tp = std::chrono::steady_clock::now();
            int dwm_fail_count = 0;
            int dwm_fast_streak = 0;

            while (true) {
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    if (quit_.load() || !active_ || target_fps_ != fps) break;
                }

                bool used_dwm = false;
                if (dwm_divisor > 0 && dwm_fail_count < 3 && dwm_fast_streak < 4) {
                    auto t_dwm0 = std::chrono::steady_clock::now();
                    bool ok = true;
                    for (int k = 0; k < dwm_divisor; ++k) {
                        if (FAILED(DwmFlush())) { ok = false; break; }
                        if (quit_.load()) { ok = false; break; }
                    }
                    double dwm_ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t_dwm0).count();

                    if (!ok) {
                        ++dwm_fail_count;
                        std::lock_guard<std::mutex> lk(mu_);
                        ++dwm_failures_;
                        if (dwm_fail_count >= 3) fallback_reason_ = "dwm_flush_failed";
                    } else if (dwm_ms < std::min(2.5, expected_dwm_ms * 0.20)) {
                        // Guard against broken DwmFlush() returning S_OK immediately (spin-loop hazard!)
                        ++dwm_fast_streak;
                        std::lock_guard<std::mutex> lk(mu_);
                        ++dwm_fast_returns_;
                        if (dwm_fast_streak >= 4) fallback_reason_ = "dwm_flush_fast_return";
                    } else {
                        used_dwm = true;
                        dwm_fail_count = 0;
                        dwm_fast_streak = 0;
                    }
                }

                dwm_paced_.store(used_dwm, std::memory_order_release);

                if (!used_dwm) {
                    auto now = std::chrono::steady_clock::now();
                    if (next_tp < now) next_tp = now;
                    next_tp += period_ns;
                    auto rem_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(next_tp - now).count();
                    if (rem_ns > 50000) {
                        if (hTimer) {
                            LARGE_INTEGER due{};
                            due.QuadPart = -(rem_ns / 100);
                            if (due.QuadPart < 0) {
                                SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE);
                                WaitForSingleObject(hTimer, 50);
                            }
                        } else {
                            std::this_thread::sleep_for(std::chrono::nanoseconds(rem_ns));
                        }
                    }
                }

                // Coalesced post: only post when previous tick was fully completed & acknowledged
                bool expected = false;
                bool posted = false;
                if (hwnd_ && pending_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    if (PostMessageW(hwnd_, WM_FRAME_TICK, 0, 0)) {
                        posted = true;
                        std::lock_guard<std::mutex> lk(mu_);
                        ++ticks_posted_;
                    } else {
                        pending_.store(false, std::memory_order_release);
                    }
                }

                if (posted) {
                    std::unique_lock<std::mutex> lk(mu_);
                    bool acked = cv_.wait_for(lk, std::chrono::milliseconds(250), [this, fps]() {
                        return !pending_.load(std::memory_order_acquire) ||
                               quit_.load() || !active_ || target_fps_ != fps;
                    });
                    if (!acked && pending_.load(std::memory_order_acquire)) {
                        ++ticks_timeout_;
                    }
                    if (quit_.load() || !active_ || target_fps_ != fps) break;
                } else {
                    std::unique_lock<std::mutex> lk(mu_);
                    cv_.wait_for(lk, std::chrono::milliseconds(16), [this, fps]() {
                        return !pending_.load(std::memory_order_acquire) ||
                               quit_.load() || !active_ || target_fps_ != fps;
                    });
                    if (quit_.load() || !active_ || target_fps_ != fps) break;
                }

                // Guaranteed empty-queue breathing gap after every frame so mouse clicks & WM_PAINT never starve
                auto after = std::chrono::steady_clock::now();
                auto min_next = after + kMinIdleGap;
                if (!used_dwm && next_tp < min_next) {
                    next_tp = min_next;
                } else if (used_dwm) {
                    std::this_thread::sleep_for(kMinIdleGap);
                }
            }
        }

        dwm_paced_.store(false, std::memory_order_release);
        if (mm_period_on) timeEndPeriod(1);
        if (hTimer) CloseHandle(hTimer);
    }

    HWND hwnd_ = nullptr;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::atomic<bool> quit_{ false };
    std::atomic<bool> pending_{ false };
    std::atomic<bool> dwm_paced_{ false };
    bool active_ = false;
    int target_fps_ = 120;
    int last_dwm_divisor_ = 0;
    double last_mon_hz_ = 0.0;
    uint64_t ticks_posted_ = 0;
    uint64_t ticks_acked_ = 0;
    uint64_t ticks_timeout_ = 0;
    uint64_t dwm_fast_returns_ = 0;
    uint64_t dwm_failures_ = 0;
    std::string fallback_reason_ = "idle";
};

} // namespace aurallis
