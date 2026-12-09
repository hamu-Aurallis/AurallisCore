#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <avrt.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

#include <atomic>

namespace dsd {
struct CpuTopologySummary {
    unsigned total_logical = 0;
    unsigned preferred_pcores = 0;
    bool hybrid_detected = false;
};

inline std::atomic<bool>& pcore_preference_enabled() {
    static std::atomic<bool> enabled{true};
    return enabled;
}

#ifdef _WIN32
namespace qos_detail {
struct PowerThrottlingState {
    ULONG version;
    ULONG control_mask;
    ULONG state_mask;
};

// Matches Windows SDK SYSTEM_CPU_SET_INFORMATION (winnt.h)
struct RawCpuSetInfo {
    DWORD size;
    int type;
    union {
        struct {
            DWORD id;
            WORD group;
            BYTE logical_index;
            BYTE core_index;
            BYTE llc_index;
            BYTE numa_index;
            BYTE efficiency_class;
            BYTE all_flags;
            DWORD reserved;
            DWORD64 allocation_tag;
        } cpu_set;
    };
};
static_assert(sizeof(RawCpuSetInfo) == 32);

struct KernelQoSApi {
    using SetProcInfoFn = BOOL (WINAPI*)(HANDLE, int, void*, DWORD);
    using SetThreadInfoFn = BOOL (WINAPI*)(HANDLE, int, void*, DWORD);
    using GetCpuSetsFn = BOOL (WINAPI*)(RawCpuSetInfo*, ULONG, PULONG, HANDLE, ULONG);
    using SetThreadCpuSetsFn = BOOL (WINAPI*)(HANDLE, const ULONG*, ULONG);

    SetProcInfoFn set_process_info = nullptr;
    SetThreadInfoFn set_thread_info = nullptr;
    GetCpuSetsFn get_cpu_sets = nullptr;
    SetThreadCpuSetsFn set_thread_cpu_sets = nullptr;

    KernelQoSApi() {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        if (!k32) return;
        set_process_info = reinterpret_cast<SetProcInfoFn>(reinterpret_cast<void*>(GetProcAddress(k32, "SetProcessInformation")));
        set_thread_info = reinterpret_cast<SetThreadInfoFn>(reinterpret_cast<void*>(GetProcAddress(k32, "SetThreadInformation")));
        get_cpu_sets = reinterpret_cast<GetCpuSetsFn>(reinterpret_cast<void*>(GetProcAddress(k32, "GetSystemCpuSetInformation")));
        set_thread_cpu_sets = reinterpret_cast<SetThreadCpuSetsFn>(reinterpret_cast<void*>(GetProcAddress(k32, "SetThreadSelectedCpuSets")));
    }
};

inline const KernelQoSApi& api() {
    static const KernelQoSApi instance;
    return instance;
}

inline const std::pair<std::vector<ULONG>, std::vector<ULONG>>& cpu_set_id_groups(CpuTopologySummary* summary = nullptr) {
    static const auto cached = []() -> std::pair<std::pair<std::vector<ULONG>, std::vector<ULONG>>, CpuTopologySummary> {
        std::vector<ULONG> pcores;
        std::vector<ULONG> ecores;
        CpuTopologySummary info{};
        const auto& k = api();
        if (!k.get_cpu_sets) return {{pcores, ecores}, info};

        ULONG required = 0;
        k.get_cpu_sets(nullptr, 0, &required, GetCurrentProcess(), 0);
        if (!required || required > (1u << 20)) return {{pcores, ecores}, info};

        std::vector<uint8_t> buffer(required);
        if (!k.get_cpu_sets(reinterpret_cast<RawCpuSetInfo*>(buffer.data()), required,
                            &required, GetCurrentProcess(), 0))
            return {{pcores, ecores}, info};

        BYTE min_eff = 0xff, max_eff = 0;
        struct Entry { ULONG id; BYTE eff; };
        std::vector<Entry> entries;

        size_t offset = 0;
        while (offset + sizeof(DWORD) * 2 <= required) {
            const auto* item = reinterpret_cast<const RawCpuSetInfo*>(buffer.data() + offset);
            if (!item->size || offset + item->size > required) break;
            if (item->type == 0 && item->size >= sizeof(RawCpuSetInfo)) {
                min_eff = item->cpu_set.efficiency_class < min_eff ? item->cpu_set.efficiency_class : min_eff;
                max_eff = item->cpu_set.efficiency_class > max_eff ? item->cpu_set.efficiency_class : max_eff;
                entries.push_back({item->cpu_set.id, item->cpu_set.efficiency_class});
            }
            offset += item->size;
        }

        info.total_logical = static_cast<unsigned>(entries.size());
        if (entries.size() > 1 && max_eff > min_eff) {
            for (const auto& e : entries) {
                if (e.eff == max_eff) pcores.push_back(e.id);
                else if (e.eff == min_eff) ecores.push_back(e.id);
            }
            // Only restrict to P-cores when at least 2 P-core logical processors exist.
            if (pcores.size() >= 2) {
                info.hybrid_detected = true;
                info.preferred_pcores = static_cast<unsigned>(pcores.size());
            } else {
                pcores.clear();
            }
        }
        return {{pcores, ecores}, info};
    }();
    if (summary) *summary = cached.second;
    return cached.first;
}

inline const std::vector<ULONG>& pcore_cpu_set_ids(CpuTopologySummary* summary = nullptr) {
    return cpu_set_id_groups(summary).first;
}

inline const std::vector<ULONG>& ecore_cpu_set_ids(CpuTopologySummary* summary = nullptr) {
    return cpu_set_id_groups(summary).second;
}

inline void disable_thread_throttling(HANDLE thread) {
    const auto& k = api();
    if (!k.set_thread_info) return;
    // ThreadPowerThrottling = 3, THREAD_POWER_THROTTLING_EXECUTION_SPEED = 0x1 -> StateMask = 0 (HighQoS)
    PowerThrottlingState state{1u, 0x1u, 0u};
    k.set_thread_info(thread, 3, &state, sizeof(state));
}
} // namespace qos_detail

inline CpuTopologySummary query_cpu_topology() {
    CpuTopologySummary s{};
    qos_detail::pcore_cpu_set_ids(&s);
    return s;
}

class RealtimeProcessScope {
public:
    explicit RealtimeProcessScope(bool prefer_pcores = true) {
        pcore_preference_enabled().store(prefer_pcores, std::memory_order_relaxed);
        HANDLE proc = GetCurrentProcess();
        SetPriorityClass(proc, HIGH_PRIORITY_CLASS);
        SetProcessPriorityBoost(proc, FALSE);
        const auto& k = qos_detail::api();
        if (k.set_process_info) {
            // ProcessPowerThrottling = 4:
            // Disable EXECUTION_SPEED throttling (0x1 -> HighQoS) and IGNORE_TIMER_RESOLUTION (0x4).
            qos_detail::PowerThrottlingState exec_high{1u, 0x1u, 0u};
            k.set_process_info(proc, 4, &exec_high, sizeof(exec_high));
            qos_detail::PowerThrottlingState timer_high{1u, 0x4u, 0u};
            k.set_process_info(proc, 4, &timer_high, sizeof(timer_high));
        }
        if (prefer_pcores) qos_detail::pcore_cpu_set_ids();
    }
    RealtimeProcessScope(const RealtimeProcessScope&) = delete;
    RealtimeProcessScope& operator=(const RealtimeProcessScope&) = delete;
};

class RealtimeDspThread {
public:
    explicit RealtimeDspThread(bool prefer_pcores = pcore_preference_enabled().load(std::memory_order_relaxed),
                               bool force_ecores = false) {
        HANDLE self = GetCurrentThread();
        SetThreadPriorityBoost(self, FALSE);
        qos_detail::disable_thread_throttling(self);

        if (force_ecores) {
            const auto& k = qos_detail::api();
            const auto& ecores = qos_detail::ecore_cpu_set_ids();
            if (k.set_thread_cpu_sets && !ecores.empty()) {
                k.set_thread_cpu_sets(self, ecores.data(), static_cast<ULONG>(ecores.size()));
            }
        } else if (prefer_pcores) {
            const auto& k = qos_detail::api();
            const auto& pcores = qos_detail::pcore_cpu_set_ids();
            if (k.set_thread_cpu_sets && !pcores.empty()) {
                k.set_thread_cpu_sets(self, pcores.data(), static_cast<ULONG>(pcores.size()));
            }
        }

        DWORD task_index = 0;
        mmcss_ = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
        if (mmcss_) {
            // Keep DSP workers just below hardware DMA callback threads (AVRT_PRIORITY_HIGH),
            // while remaining in real-time MMCSS class above all normal/background desktop processes.
            AvSetMmThreadPriority(mmcss_, AVRT_PRIORITY_NORMAL);
        } else {
            SetThreadPriority(self, THREAD_PRIORITY_HIGHEST);
        }
    }

    ~RealtimeDspThread() {
        if (mmcss_) AvRevertMmThreadCharacteristics(mmcss_);
    }

    RealtimeDspThread(const RealtimeDspThread&) = delete;
    RealtimeDspThread& operator=(const RealtimeDspThread&) = delete;
private:
    HANDLE mmcss_ = nullptr;
};

// High-throughput compute worker for multi-core batch DSP (e.g., segment-parallel trellis).
// Keeps full HighQoS clock boost and optional P/E-core affinity without claiming MMCSS "Pro Audio"
// real-time priority, so 4-8 heavy compute workers never starve DWM or the desktop UI thread
// while still outranking normal background desktop processes (priority 11 vs normal 8).
class RealtimeComputeWorker {
public:
    explicit RealtimeComputeWorker(bool prefer_pcores = pcore_preference_enabled().load(std::memory_order_relaxed),
                                   bool force_ecores = false) {
        HANDLE self = GetCurrentThread();
        SetThreadPriorityBoost(self, FALSE);
        qos_detail::disable_thread_throttling(self);

        if (force_ecores) {
            const auto& k = qos_detail::api();
            const auto& ecores = qos_detail::ecore_cpu_set_ids();
            if (k.set_thread_cpu_sets && !ecores.empty()) {
                k.set_thread_cpu_sets(self, ecores.data(), static_cast<ULONG>(ecores.size()));
            }
        } else if (prefer_pcores) {
            const auto& k = qos_detail::api();
            const auto& pcores = qos_detail::pcore_cpu_set_ids();
            if (k.set_thread_cpu_sets && !pcores.empty()) {
                k.set_thread_cpu_sets(self, pcores.data(), static_cast<ULONG>(pcores.size()));
            }
        }

        // Inside HIGH_PRIORITY_CLASS (base 13), THREAD_PRIORITY_LOWEST yields priority 11:
        // above normal background apps (8), below UI thread (12), DWM (15), and audio threads (~25-26).
        SetThreadPriority(self, THREAD_PRIORITY_LOWEST);
    }

    RealtimeComputeWorker(const RealtimeComputeWorker&) = delete;
    RealtimeComputeWorker& operator=(const RealtimeComputeWorker&) = delete;
};

class HighResPoller {
public:
    HighResPoller()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE)) {}
    ~HighResPoller() { if (timer_) CloseHandle(timer_); }
    HighResPoller(const HighResPoller&) = delete;
    HighResPoller& operator=(const HighResPoller&) = delete;

    void sleep_100ns(LONGLONG units_100ns) const {
        if (timer_) {
            LARGE_INTEGER due{};
            due.QuadPart = -units_100ns; // negative = relative 100ns intervals
            if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer_, 20);
                return;
            }
        }
        Sleep(1);
    }
private:
    HANDLE timer_ = nullptr;
};

#else
inline CpuTopologySummary query_cpu_topology() { return {}; }
class RealtimeProcessScope {
public:
    explicit RealtimeProcessScope(bool prefer_pcores = true) {
        pcore_preference_enabled().store(prefer_pcores, std::memory_order_relaxed);
    }
};
class RealtimeDspThread {
public:
    explicit RealtimeDspThread(bool = pcore_preference_enabled().load(std::memory_order_relaxed), bool = false) {}
};
class RealtimeComputeWorker {
public:
    explicit RealtimeComputeWorker(bool = pcore_preference_enabled().load(std::memory_order_relaxed), bool = false) {}
};
class HighResPoller {
public:
    void sleep_100ns(int64_t) const {}
};
#endif
}
