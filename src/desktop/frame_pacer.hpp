#pragma once

#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace aurallis {

constexpr UINT WM_FRAME_TICK = WM_APP + 25;

// High-resolution steady-cadence frame pacer (60..240 fps) using Windows high-res waitable timer.
// Prevents OLED VRR / G-Sync low-refresh flicker caused by coarse 15.6 ms WM_TIMER jitter.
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
        if (fps > 144) fps = 144;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (active_ == active && target_fps_ == fps) return;
            active_ = active;
            target_fps_ = fps;
        }
        cv_.notify_all();
    }

    void AcknowledgeTick() {
        pending_.store(false, std::memory_order_release);
    }

private:
    void Run() {
        // High-resolution timer flag (Windows 10 1803+ = 0x00000002)
        constexpr DWORD kHighResFlag = 0x00000002;
        HANDLE hTimer = CreateWaitableTimerExW(nullptr, nullptr, kHighResFlag, TIMER_ALL_ACCESS);
        bool mm_period_on = false;

        while (true) {
            int fps = 120;
            {
                std::unique_lock<std::mutex> lk(mu_);
                if (!active_ && !quit_.load()) {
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

            auto period_ns = std::chrono::nanoseconds(1000000000LL / fps);
            auto next_tp = std::chrono::steady_clock::now() + period_ns;

            while (true) {
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    if (quit_.load() || !active_ || target_fps_ != fps) break;
                }

                auto now = std::chrono::steady_clock::now();
                auto rem_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(next_tp - now).count();
                if (rem_ns > 50000) {
                    if (hTimer) {
                        LARGE_INTEGER due{};
                        due.QuadPart = -(rem_ns / 100); // 100-ns relative intervals
                        if (due.QuadPart < 0) {
                            SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE);
                            WaitForSingleObject(hTimer, 50);
                        }
                    } else {
                        std::this_thread::sleep_for(std::chrono::nanoseconds(rem_ns));
                    }
                }

                // Coalesced post so UI message queue never builds a backlog
                bool expected = false;
                if (hwnd_ && pending_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    PostMessageW(hwnd_, WM_FRAME_TICK, 0, 0);
                }

                next_tp += period_ns;
                auto after = std::chrono::steady_clock::now();
                if (next_tp < after - period_ns) {
                    next_tp = after + period_ns;
                }
            }
        }

        if (mm_period_on) timeEndPeriod(1);
        if (hTimer) CloseHandle(hTimer);
    }

    HWND hwnd_ = nullptr;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::atomic<bool> quit_{ false };
    std::atomic<bool> pending_{ false };
    bool active_ = false;
    int target_fps_ = 120;
};

} // namespace aurallis
