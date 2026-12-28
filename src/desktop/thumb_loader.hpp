#pragma once

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>
#include "audio_tags.hpp"
#include "gpu_context.hpp"

namespace aurallis {

constexpr UINT WM_THUMB_READY = WM_APP + 13;

struct DecodedThumb {
    std::wstring key;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels; // Empty if no artwork exists for this album
};

struct ThumbJob {
    std::wstring key;
    std::vector<std::wstring> candidate_tracks; // Up to 3 tracks in album for embedded art fallback
};

// Persistent background thread that decodes embedded + folder cover art off the UI thread.
// Uses visible-first LIFO scheduling so newly scrolled-in albums appear instantly while
// keeping UI-thread scroll rendering at 0 ms disk I/O (120+ fps!).
class AsyncThumbLoader {
public:
    AsyncThumbLoader() = default;
    ~AsyncThumbLoader() { Stop(); }

    void Start(HWND notify_hwnd) {
        Stop();
        hwnd_ = notify_hwnd;
        stop_flag_.store(false);
        worker_ = std::thread([this]() { WorkerLoop(); });
    }

    void Stop() {
        stop_flag_.store(true);
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> lk(mu_);
        pending_.clear();
        in_flight_.clear();
        ready_.clear();
    }

    void ClearQueue() {
        std::lock_guard<std::mutex> lk(mu_);
        pending_.clear();
        in_flight_.clear();
        ready_.clear();
    }

    void Request(const std::wstring& key, std::vector<std::wstring> candidates) {
        if (key.empty()) return;
        std::lock_guard<std::mutex> lk(mu_);
        if (in_flight_.count(key)) return;
        in_flight_.insert(key);
        // Push to front so most recently visible tiles decode first during fast scrolling
        pending_.push_front(ThumbJob{ key, std::move(candidates) });
        while (pending_.size() > 256) {
            in_flight_.erase(pending_.back().key);
            pending_.pop_back();
        }
        cv_.notify_one();
    }

    void PopReady(std::vector<DecodedThumb>& out) {
        std::lock_guard<std::mutex> lk(mu_);
        while (!ready_.empty()) {
            out.push_back(std::move(ready_.front()));
            ready_.pop_front();
        }
    }

private:
    void WorkerLoop() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ComPtr<IWICImagingFactory> wic;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         __uuidof(IWICImagingFactory), reinterpret_cast<void**>(wic.GetAddressOf()));

        int batch_since_notify = 0;
        while (!stop_flag_.load()) {
            ThumbJob job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&]() { return stop_flag_.load() || !pending_.empty(); });
                if (stop_flag_.load()) break;
                job = std::move(pending_.front());
                pending_.pop_front();
            }

            DecodedThumb res;
            res.key = job.key;
            bool ok = false;

            if (wic) {
                // 1) Try embedded artwork from up to 3 tracks in the album
                for (const auto& tp : job.candidate_tracks) {
                    if (stop_flag_.load()) break;
                    std::vector<uint8_t> emb;
                    audio_tags::ReadTrack(tp, &emb);
                    if (!emb.empty()) {
                        ok = GpuContext::DecodeImageBytesToPbgra(wic.Get(), emb.data(), emb.size(), 180,
                                                                 res.pixels, res.width, res.height);
                        if (ok) break;
                    }
                }
                // 2) Fallback: any image file inside the album folder (cover/folder/front/jacket OR any .jpg/.png/.webp/.bmp)
                if (!ok && !job.candidate_tracks.empty() && !stop_flag_.load()) {
                    std::wstring cover = audio_tags::FindFolderCover(job.candidate_tracks[0]);
                    if (!cover.empty()) {
                        ok = GpuContext::DecodeImageFileToPbgra(wic.Get(), cover, 180,
                                                                res.pixels, res.width, res.height);
                    }
                }
            }
            if (!ok) {
                res.pixels.clear();
                res.width = res.height = 0;
            }

            bool notify = false;
            {
                std::lock_guard<std::mutex> lk(mu_);
                in_flight_.erase(job.key);
                ready_.push_back(std::move(res));
                ++batch_since_notify;
                if (batch_since_notify >= 4 || pending_.empty()) {
                    batch_since_notify = 0;
                    notify = true;
                }
            }
            if (notify && hwnd_) {
                PostMessageW(hwnd_, WM_THUMB_READY, 0, 0);
            }
        }
        wic.Reset();
        CoUninitialize();
    }

    HWND hwnd_ = nullptr;
    std::atomic<bool> stop_flag_{ false };
    std::thread worker_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<ThumbJob> pending_;
    std::unordered_set<std::wstring> in_flight_;
    std::deque<DecodedThumb> ready_;
};

} // namespace aurallis
