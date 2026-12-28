#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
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

#if defined(__ANDROID__) || defined(__linux__)
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#if defined(__ANDROID__)
#include <android/log.h>
#endif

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

inline std::string& qos_status_storage() {
    static std::string s;
    return s;
}

inline std::mutex& qos_status_mutex() {
    static std::mutex m;
    return m;
}

inline std::string last_qos_status() {
    std::lock_guard<std::mutex> g(qos_status_mutex());
    return qos_status_storage();
}

inline int32_t current_thread_tid() {
#ifdef _WIN32
    return static_cast<int32_t>(GetCurrentThreadId());
#elif defined(__ANDROID__) || defined(__linux__)
    return static_cast<int32_t>(::syscall(SYS_gettid));
#else
    return 0;
#endif
}

inline void set_current_thread_name(const char* name) {
#if defined(__ANDROID__) || defined(__linux__)
    if (name) {
        ::pthread_setname_np(::pthread_self(), name);
    }
#else
    (void)name;
#endif
}

inline void boost_realtime_thread(int nice_prio, bool try_fifo, const char* name = nullptr) {
#if defined(__ANDROID__) || defined(__linux__)
    if (name) set_current_thread_name(name);
    const char* tname = name ? name : "unnamed";
    int fifo_ret = -2;
    int fifo_err = 0;
    if (try_fifo) {
        sched_param sp{};
        sp.sched_priority = 1;
        errno = 0;
        fifo_ret = ::sched_setscheduler(0, SCHED_FIFO, &sp);
        fifo_err = (fifo_ret != 0) ? errno : 0;
    }
    errno = 0;
    int applied_nice = nice_prio;
    int nice_ret = ::setpriority(PRIO_PROCESS, 0, nice_prio);
    int nice_err = (nice_ret != 0) ? errno : 0;
    if (nice_ret != 0 && nice_prio < -16) {
        errno = 0;
        applied_nice = -16;
        nice_ret = ::setpriority(PRIO_PROCESS, 0, -16);
        nice_err = (nice_ret != 0) ? errno : 0;
    }
    char line[192];
    if (try_fifo) {
        std::snprintf(line, sizeof(line),
                      "thread=%s tid=%d SCHED_FIFO=%s(ret=%d,errno=%d) nice=%d(ret=%d,errno=%d)",
                      tname, current_thread_tid(),
                      fifo_ret == 0 ? "OK" : "DENIED", fifo_ret, fifo_err,
                      applied_nice, nice_ret, nice_err);
    } else {
        std::snprintf(line, sizeof(line),
                      "thread=%s tid=%d nice=%d(ret=%d,errno=%d)",
                      tname, current_thread_tid(), applied_nice, nice_ret, nice_err);
    }
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "AurallisQoS", "%s", line);
#endif
    if (try_fifo) {
        std::lock_guard<std::mutex> g(qos_status_mutex());
        qos_status_storage() = line;
    }
#else
    (void)nice_prio;
    (void)try_fifo;
    (void)name;
#endif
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
        init_win32(prefer_pcores, force_ecores);
    }
    explicit RealtimeDspThread(const char* /*name*/, bool /*urgent_io*/ = false) {
        init_win32(pcore_preference_enabled().load(std::memory_order_relaxed), false);
    }

    ~RealtimeDspThread() {
        if (mmcss_) AvRevertMmThreadCharacteristics(mmcss_);
    }

    RealtimeDspThread(const RealtimeDspThread&) = delete;
    RealtimeDspThread& operator=(const RealtimeDspThread&) = delete;
private:
    HANDLE mmcss_ = nullptr;

    void init_win32(bool prefer_pcores, bool force_ecores) {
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
            AvSetMmThreadPriority(mmcss_, AVRT_PRIORITY_NORMAL);
        } else {
            SetThreadPriority(self, THREAD_PRIORITY_HIGHEST);
        }
    }
};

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
            due.QuadPart = -units_100ns;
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
    RealtimeProcessScope(const RealtimeProcessScope&) = delete;
    RealtimeProcessScope& operator=(const RealtimeProcessScope&) = delete;
};

class RealtimeDspThread {
public:
    RealtimeDspThread() {
        boost_realtime_thread(-18, false, "AurallisDsp");
    }
    explicit RealtimeDspThread(const char* name, bool urgent_io = false) {
        boost_realtime_thread(urgent_io ? -19 : -18, urgent_io, name);
    }
    explicit RealtimeDspThread(bool /*prefer_pcores*/, bool /*force_ecores*/ = false) {
        boost_realtime_thread(-18, false, "AurallisDsp");
    }
    ~RealtimeDspThread() = default;
    RealtimeDspThread(const RealtimeDspThread&) = delete;
    RealtimeDspThread& operator=(const RealtimeDspThread&) = delete;
};

class RealtimeComputeWorker {
public:
    explicit RealtimeComputeWorker(bool = pcore_preference_enabled().load(std::memory_order_relaxed),
                                   bool = false) {
        boost_realtime_thread(-14, false, "AurallisWorker");
    }
    ~RealtimeComputeWorker() = default;
    RealtimeComputeWorker(const RealtimeComputeWorker&) = delete;
    RealtimeComputeWorker& operator=(const RealtimeComputeWorker&) = delete;
};

class HighResPoller {
public:
    void sleep_100ns(int64_t) const {}
};
#endif

} // namespace dsd
