#include "cuda_fir.hpp"
#include "opencl_kernels.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define DSD_GPU_CALL WINAPI
#else
#include <dlfcn.h>
#include <cstdlib>
#define DSD_GPU_CALL
#endif

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dsd {
static_assert(sizeof(Frame) == 2 * sizeof(double) && offsetof(Frame, l) == 0 && offsetof(Frame, r) == sizeof(double));
static_assert(sizeof(FirJob) == 2 * sizeof(uint32_t) && offsetof(FirJob, input) == 0 && offsetof(FirJob, phase) == sizeof(uint32_t));

std::string GpuDeviceInfo::label() const {
    std::string text = backend + ": " + name + (discrete ? " (dGPU" : " (iGPU");
    if (compute_units) text += ", " + std::to_string(compute_units) + " CU";
    if (memory_mb) text += ", " + std::to_string(memory_mb) + " MB";
    text += ")";
    return text;
}

namespace {
struct DynLib {
#ifdef _WIN32
    HMODULE handle = nullptr;
    explicit DynLib(const wchar_t* win_name, const char*) : handle(LoadLibraryW(win_name)) {}
    ~DynLib() { if (handle) FreeLibrary(handle); }
    template<class T> T sym_as(const char* name) const {
        return handle ? reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(handle, name))) : nullptr;
    }
#else
    void* handle = nullptr;
    explicit DynLib(const wchar_t*, const char* posix_name) {
        const char* override_lib = std::getenv("AURALLIS_OPENCL_LIB");
        if (override_lib && *override_lib && std::string_view(posix_name).find("OpenCL") != std::string_view::npos)
            handle = dlopen(override_lib, RTLD_LOCAL | RTLD_LAZY);
        else
            handle = dlopen(posix_name, RTLD_LOCAL | RTLD_LAZY);
    }
    ~DynLib() { if (handle) dlclose(handle); }
    template<class T> T sym_as(const char* name) const { return handle ? reinterpret_cast<T>(dlsym(handle, name)) : nullptr; }
#endif
    DynLib(const DynLib&) = delete;
    DynLib& operator=(const DynLib&) = delete;
    explicit operator bool() const { return handle != nullptr; }
};

std::string narrow_utf8(const wchar_t* wide) {
    if (!wide || !*wide) return {};
#ifdef _WIN32
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), n, nullptr, nullptr);
    return out;
#else
    std::string out;
    for (const wchar_t* p = wide; *p; ++p) out.push_back(static_cast<char>(*p));
    return out;
#endif
}

std::string lowercase_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

std::string trim_ascii(std::string s) {
    const auto is_space = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0'; };
    while (!s.empty() && is_space(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t first = 0;
    while (first < s.size() && is_space(static_cast<unsigned char>(s[first]))) ++first;
    if (first) s.erase(0, first);
    return s;
}

bool contains_icase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    return lowercase_ascii(haystack).find(lowercase_ascii(needle)) != std::string::npos;
}

enum class SelectorKind { Auto, CudaAny, CudaOrdinal, OpenClAny, OpenClOrdinal, Substring };

struct ParsedSelector {
    SelectorKind kind = SelectorKind::Auto;
    unsigned ordinal = 0;
    std::string raw;
};

bool parse_ordinal(std::string_view s, unsigned& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<unsigned>(c - '0');
        if (v > 1024) return false;
    }
    out = static_cast<unsigned>(v);
    return true;
}

ParsedSelector parse_selector(std::string_view raw) {
    const std::string trimmed = trim_ascii(std::string(raw));
    const std::string low = lowercase_ascii(trimmed);
    if (low.empty() || low == "auto") return {SelectorKind::Auto, 0, "auto"};
    if (low == "cuda") return {SelectorKind::CudaAny, 0, trimmed};
    if (low == "opencl" || low == "cl") return {SelectorKind::OpenClAny, 0, trimmed};
    unsigned ord = 0;
    if (low.starts_with("cuda:") && parse_ordinal(std::string_view(low).substr(5), ord))
        return {SelectorKind::CudaOrdinal, ord, trimmed};
    if (low.starts_with("opencl:") && parse_ordinal(std::string_view(low).substr(7), ord))
        return {SelectorKind::OpenClOrdinal, ord, trimmed};
    return {SelectorKind::Substring, 0, trimmed};
}

// ============================================================================
// 1. NVIDIA CUDA Driver API Backend (nvcuda.dll + PTX)
// ============================================================================
namespace cuda_backend {
using DevicePtr = unsigned long long;
using Handle = void*;
using Status = int;

struct Api {
    DynLib dll{L"nvcuda.dll", "libcuda.so.1"};
    template<class T> bool load(T& fn, const char* name) {
        fn = dll.sym_as<T>(name);
        return fn != nullptr;
    }

    Status (DSD_GPU_CALL *init)(unsigned) = nullptr;
    Status (DSD_GPU_CALL *device_count)(int*) = nullptr;
    Status (DSD_GPU_CALL *device)(int*, int) = nullptr;
    Status (DSD_GPU_CALL *device_name)(char*, int, int) = nullptr;
    Status (DSD_GPU_CALL *total_mem)(size_t*, int) = nullptr;
    Status (DSD_GPU_CALL *ctx_create)(Handle*, unsigned, int) = nullptr;
    Status (DSD_GPU_CALL *ctx_destroy)(Handle) = nullptr;
    Status (DSD_GPU_CALL *ctx_push)(Handle) = nullptr;
    Status (DSD_GPU_CALL *ctx_pop)(Handle*) = nullptr;
    Status (DSD_GPU_CALL *module_load)(Handle*, const void*) = nullptr;
    Status (DSD_GPU_CALL *module_unload)(Handle) = nullptr;
    Status (DSD_GPU_CALL *function)(Handle*, Handle, const char*) = nullptr;
    Status (DSD_GPU_CALL *alloc)(DevicePtr*, size_t) = nullptr;
    Status (DSD_GPU_CALL *free)(DevicePtr) = nullptr;
    Status (DSD_GPU_CALL *upload)(DevicePtr, const void*, size_t) = nullptr;
    Status (DSD_GPU_CALL *host_alloc)(void**, size_t, unsigned) = nullptr;
    Status (DSD_GPU_CALL *host_free)(void*) = nullptr;
    Status (DSD_GPU_CALL *stream_create)(Handle*, unsigned) = nullptr;
    Status (DSD_GPU_CALL *stream_sync)(Handle) = nullptr;
    Status (DSD_GPU_CALL *stream_destroy)(Handle) = nullptr;
    Status (DSD_GPU_CALL *upload_async)(DevicePtr, const void*, size_t, Handle) = nullptr;
    Status (DSD_GPU_CALL *download_async)(void*, DevicePtr, size_t, Handle) = nullptr;
    Status (DSD_GPU_CALL *launch)(Handle, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned,
                                  unsigned, Handle, void**, void**) = nullptr;

    bool load_enum() {
        return dll && load(init, "cuInit") && load(device_count, "cuDeviceGetCount")
            && load(device, "cuDeviceGet") && load(device_name, "cuDeviceGetName");
    }

    bool load_all() {
        if (!load_enum()) return false;
        load(total_mem, "cuDeviceTotalMem_v2");
        return load(ctx_create, "cuCtxCreate_v2") && load(ctx_destroy, "cuCtxDestroy_v2")
            && load(ctx_push, "cuCtxPushCurrent_v2") && load(ctx_pop, "cuCtxPopCurrent_v2")
            && load(module_load, "cuModuleLoadData") && load(module_unload, "cuModuleUnload")
            && load(function, "cuModuleGetFunction") && load(alloc, "cuMemAlloc_v2")
            && load(free, "cuMemFree_v2") && load(upload, "cuMemcpyHtoD_v2")
            && load(host_alloc, "cuMemHostAlloc") && load(host_free, "cuMemFreeHost")
            && load(stream_create, "cuStreamCreate") && load(stream_sync, "cuStreamSynchronize")
            && load(stream_destroy, "cuStreamDestroy_v2") && load(upload_async, "cuMemcpyHtoDAsync_v2")
            && load(download_async, "cuMemcpyDtoHAsync_v2") && load(launch, "cuLaunchKernel");
    }
};

std::vector<GpuDeviceInfo> enumerate() {
    std::vector<GpuDeviceInfo> out;
    Api api;
    int count = 0;
    if (!api.load_enum() || api.init(0) != 0 || api.device_count(&count) != 0 || count <= 0)
        return out;
    api.load(api.total_mem, "cuDeviceTotalMem_v2");
    for (int i = 0; i < count; ++i) {
        int dev = 0;
        char buf[256]{};
        if (api.device(&dev, i) != 0 || api.device_name(buf, sizeof(buf) - 1, dev) != 0)
            continue;
        size_t bytes = 0;
        if (api.total_mem) api.total_mem(&bytes, dev);
        out.push_back({
            "cuda:" + std::to_string(i),
            "CUDA",
            trim_ascii(buf),
            "NVIDIA Corporation",
            true,
            0,
            static_cast<uint64_t>(bytes / (1024ull * 1024ull))
        });
    }
    return out;
}

struct HostBuffer {
    void* ptr = nullptr;
    size_t capacity = 0;
    bool ensure(Api& api, size_t n) {
        if (n <= capacity) return true;
        if (ptr) api.host_free(ptr);
        ptr = nullptr;
        capacity = 0;
        const size_t size = std::max(n, size_t(65536));
        if (api.host_alloc(&ptr, size, 0) != 0) return false;
        capacity = size;
        return true;
    }
};

struct DeviceBuffer {
    DevicePtr ptr = 0;
    size_t capacity = 0;
    bool ensure(Api& api, size_t n) {
        if (n <= capacity) return true;
        if (ptr) api.free(ptr);
        ptr = 0;
        capacity = 0;
        const size_t size = std::max(n, size_t(65536));
        if (api.alloc(&ptr, size) != 0) return false;
        capacity = size;
        return true;
    }
};

struct Context {
    Api api;
    Handle handle = nullptr;
    std::string device_label;

    explicit Context(int ordinal) {
        int count = 0, dev = 0;
        if (!api.load_all() || api.init(0) != 0 || api.device_count(&count) != 0 ||
            ordinal < 0 || ordinal >= count || api.device(&dev, ordinal) != 0 ||
            api.ctx_create(&handle, 0, dev) != 0)
            return;
        char buf[256]{};
        if (api.device_name(buf, sizeof(buf) - 1, dev) == 0)
            device_label = trim_ascii(buf);
        Handle popped = nullptr;
        if (api.ctx_pop(&popped) != 0 || popped != handle) {
            api.ctx_destroy(handle);
            handle = nullptr;
        }
    }
    ~Context() { if (handle) api.ctx_destroy(handle); }
};

class CurrentContext {
public:
    explicit CurrentContext(Context* context)
        : api_(context && context->handle && context->api.ctx_push(context->handle) == 0 ? &context->api : nullptr) {}
    CurrentContext(const CurrentContext&) = delete;
    ~CurrentContext() {
        if (api_) {
            Handle popped = nullptr;
            api_->ctx_pop(&popped);
        }
    }
    explicit operator bool() const { return api_ != nullptr; }
private:
    Api* api_;
};

std::shared_ptr<Context> get_context(int ordinal) {
    thread_local std::map<int, std::weak_ptr<Context>> cache;
    auto& slot = cache[ordinal];
    auto context = slot.lock();
    if (!context) {
        context = std::make_shared<Context>(ordinal);
        if (!context->handle) return {};
        slot = context;
    }
    return context;
}

std::vector<int> matching_ordinals(const ParsedSelector& sel) {
    const auto devs = enumerate();
    std::vector<int> out;
    if (sel.kind == SelectorKind::OpenClAny || sel.kind == SelectorKind::OpenClOrdinal)
        return out;
    for (size_t i = 0; i < devs.size(); ++i) {
        if (sel.kind == SelectorKind::CudaOrdinal && i != sel.ordinal) continue;
        if (sel.kind == SelectorKind::Substring &&
            !contains_icase(devs[i].id, sel.raw) &&
            !contains_icase(devs[i].backend, sel.raw) &&
            !contains_icase(devs[i].name, sel.raw) &&
            !contains_icase(devs[i].vendor, sel.raw))
            continue;
        out.push_back(static_cast<int>(i));
    }
    return out;
}

struct Kernel {
    std::shared_ptr<Context> context;
    Handle module = nullptr, kernel = nullptr, stream = nullptr;
    bool ready = false;

    Kernel(const std::filesystem::path& file, const char* name, int ordinal) {
        if (file.empty()) return;
        std::ifstream source(file, std::ios::binary);
        if (!source) return;
        std::string ptx((std::istreambuf_iterator<char>(source)), {});
        if (ptx.empty()) return;
        context = get_context(ordinal);
        const CurrentContext current(context.get());
        if (!current) return;
        auto& driver = context->api;
        ready = driver.module_load(&module, ptx.c_str()) == 0 &&
                driver.function(&kernel, module, name) == 0 &&
                driver.stream_create(&stream, 1) == 0;
    }
    ~Kernel() {
        const CurrentContext current(context.get());
        if (!current) return;
        auto& driver = context->api;
        if (stream) {
            driver.stream_sync(stream);
            driver.stream_destroy(stream);
        }
        if (module) driver.module_unload(module);
    }
    std::string backend_name() const {
        if (!ready || !context) return {};
        return context->device_label.empty() ? "CUDA" : ("CUDA [" + context->device_label + "]");
    }
};

struct FirRunner : Kernel {
    DeviceBuffer weights, input, jobs, output;
    HostBuffer pinned_input, pinned_jobs, pinned_output;
    unsigned taps;

    FirRunner(const std::filesystem::path& file, std::span<const double> coefficients, unsigned count, int ordinal)
        : Kernel(file, "polyphase", ordinal), taps(count) {
        if (!ready) return;
        const CurrentContext current(context.get());
        auto& api = context->api;
        ready = current && weights.ensure(api, coefficients.size_bytes()) &&
                api.upload(weights.ptr, coefficients.data(), coefficients.size_bytes()) == 0;
    }
    ~FirRunner() {
        const CurrentContext current(context.get());
        if (!current) return;
        auto& api = context->api;
        if (stream) api.stream_sync(stream);
        for (auto* b : {&pinned_input, &pinned_jobs, &pinned_output}) if (b->ptr) api.host_free(b->ptr);
        for (auto* b : {&weights, &input, &jobs, &output}) if (b->ptr) api.free(b->ptr);
    }

    bool run(std::span<const Frame> in, std::span<const FirJob> table, std::span<Frame> out) {
        if (!ready || table.size() > std::numeric_limits<unsigned>::max()) return false;
        if (table.empty()) return true;
        const CurrentContext current(context.get());
        if (!current) { ready = false; return false; }
        auto& api = context->api;
        unsigned count = static_cast<unsigned>(table.size());
        void* args[] = {&input.ptr, &weights.ptr, &jobs.ptr, &output.ptr, &taps, &count};
        ready = input.ensure(api, in.size_bytes()) && jobs.ensure(api, table.size_bytes())
             && output.ensure(api, out.size_bytes()) && pinned_input.ensure(api, in.size_bytes())
             && pinned_jobs.ensure(api, table.size_bytes()) && pinned_output.ensure(api, out.size_bytes());
        if (!ready) return false;
        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());
        std::memcpy(pinned_jobs.ptr, table.data(), table.size_bytes());
        const bool submitted = api.upload_async(input.ptr, pinned_input.ptr, in.size_bytes(), stream) == 0
            && api.upload_async(jobs.ptr, pinned_jobs.ptr, table.size_bytes(), stream) == 0
            && api.launch(kernel, (count + 7) / 8, 1, 1, 256, 1, 1, 0, stream, args, nullptr) == 0
            && api.download_async(pinned_output.ptr, output.ptr, out.size_bytes(), stream) == 0;
        ready = api.stream_sync(stream) == 0 && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};

struct FdlRunner : Kernel {
    DeviceBuffer weights, history, output;
    HostBuffer pinned_input, pinned_output;
    unsigned bins, period, partitions = 0;

    FdlRunner(const std::filesystem::path& file, std::span<const CudaFdl::Complex> coefficients,
              unsigned size, unsigned length, int ordinal)
        : Kernel(file, "nupols_fdl", ordinal), bins(size), period(length) {
        if (!ready) return;
        const CurrentContext current(context.get());
        auto& api = context->api;
        if (!current || !std::has_single_bit(period) || period > bins || !bins ||
            coefficients.empty() || coefficients.size() % bins ||
            coefficients.size() > std::numeric_limits<unsigned>::max()) {
            ready = false;
            return;
        }
        partitions = static_cast<unsigned>(coefficients.size() / bins);
        ready = weights.ensure(api, coefficients.size_bytes()) &&
                history.ensure(api, size_t(period) * partitions * sizeof(CudaFdl::Complex)) &&
                output.ensure(api, size_t(bins) * sizeof(CudaFdl::Complex)) &&
                pinned_input.ensure(api, size_t(period) * sizeof(CudaFdl::Complex)) &&
                pinned_output.ensure(api, size_t(bins) * sizeof(CudaFdl::Complex)) &&
                api.upload(weights.ptr, coefficients.data(), coefficients.size_bytes()) == 0;
    }
    ~FdlRunner() {
        const CurrentContext current(context.get());
        if (!current) return;
        auto& api = context->api;
        if (stream) api.stream_sync(stream);
        for (auto* b : {&pinned_input, &pinned_output}) if (b->ptr) api.host_free(b->ptr);
        for (auto* b : {&weights, &history, &output}) if (b->ptr) api.free(b->ptr);
    }

    bool run(std::span<const CudaFdl::Complex> in, unsigned slot, unsigned count,
             std::span<CudaFdl::Complex> out) {
        if (!ready || in.size() != period || out.size() != bins || slot >= partitions ||
            !count || count > partitions) return false;
        const CurrentContext current(context.get());
        if (!current) { ready = false; return false; }
        auto& api = context->api;
        const auto destination = history.ptr + size_t(slot) * in.size_bytes();
        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());
        void* args[] = {&weights.ptr, &history.ptr, &output.ptr, &bins, &period, &slot, &partitions, &count};
        constexpr unsigned threads = 128;
        const bool submitted = api.upload_async(destination, pinned_input.ptr, in.size_bytes(), stream) == 0 &&
            api.launch(kernel, (bins + threads - 1) / threads, 1, 1, threads, 1, 1, 0, stream, args, nullptr) == 0 &&
            api.download_async(pinned_output.ptr, output.ptr, out.size_bytes(), stream) == 0;
        ready = api.stream_sync(stream) == 0 && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};

struct FdlDdRunner : Kernel {
    DeviceBuffer weights, history, output;
    HostBuffer pinned_input, pinned_output;
    unsigned bins, period, partitions = 0;

    FdlDdRunner(const std::filesystem::path& file, std::span<const DdComplex> coefficients,
                unsigned size, unsigned length, int ordinal)
        : Kernel(file, "nupols_fdl_dd", ordinal), bins(size), period(length) {
        if (!ready) return;
        const CurrentContext current(context.get());
        auto& api = context->api;
        if (!current || !std::has_single_bit(period) || period > bins || !bins ||
            coefficients.empty() || coefficients.size() % bins ||
            coefficients.size() > std::numeric_limits<unsigned>::max()) {
            ready = false;
            return;
        }
        partitions = static_cast<unsigned>(coefficients.size() / bins);
        ready = weights.ensure(api, coefficients.size_bytes()) &&
                history.ensure(api, size_t(period) * partitions * sizeof(DdComplex)) &&
                output.ensure(api, size_t(bins) * sizeof(DdComplex)) &&
                pinned_input.ensure(api, size_t(period) * sizeof(DdComplex)) &&
                pinned_output.ensure(api, size_t(bins) * sizeof(DdComplex)) &&
                api.upload(weights.ptr, coefficients.data(), coefficients.size_bytes()) == 0;
    }
    ~FdlDdRunner() {
        const CurrentContext current(context.get());
        if (!current) return;
        auto& api = context->api;
        if (stream) api.stream_sync(stream);
        for (auto* b : {&pinned_input, &pinned_output}) if (b->ptr) api.host_free(b->ptr);
        for (auto* b : {&weights, &history, &output}) if (b->ptr) api.free(b->ptr);
    }

    bool run(std::span<const DdComplex> in, unsigned slot, unsigned count,
             std::span<DdComplex> out) {
        if (!ready || in.size() != period || out.size() != bins || slot >= partitions ||
            !count || count > partitions) return false;
        const CurrentContext current(context.get());
        if (!current) { ready = false; return false; }
        auto& api = context->api;
        const auto destination = history.ptr + size_t(slot) * in.size_bytes();
        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());
        void* args[] = {&weights.ptr, &history.ptr, &output.ptr, &bins, &period, &slot, &partitions, &count};
        constexpr unsigned threads = 128;
        const bool submitted = api.upload_async(destination, pinned_input.ptr, in.size_bytes(), stream) == 0 &&
            api.launch(kernel, (bins + threads - 1) / threads, 1, 1, threads, 1, 1, 0, stream, args, nullptr) == 0 &&
            api.download_async(pinned_output.ptr, output.ptr, out.size_bytes(), stream) == 0;
        ready = api.stream_sync(stream) == 0 && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};
} // namespace cuda_backend

// ============================================================================
// 2. Portable OpenCL FP64 Backend (OpenCL.dll: AMD RDNA2+, Intel Arc B, NVIDIA)
// ============================================================================
namespace opencl_backend {
using PlatformId = void*;
using DeviceId = void*;
using ContextHandle = void*;
using QueueHandle = void*;
using ProgramHandle = void*;
using KernelHandle = void*;
using MemHandle = void*;
using EventHandle = void*;
using ClInt = int32_t;
using ClUint = uint32_t;
using ClUlong = uint64_t;
using ClBool = uint32_t;
using ClBitfield = uint64_t;

constexpr ClInt kSuccess = 0;
constexpr ClBool kFalse = 0u;
constexpr ClBool kTrue = 1u;

constexpr ClUint kPlatformName = 0x0902u;
constexpr ClUint kPlatformVendor = 0x0903u;

constexpr ClBitfield kDeviceTypeGpu = 1ull << 2;
constexpr ClUint kDeviceVendorId = 0x1001u;
constexpr ClUint kDeviceMaxComputeUnits = 0x1002u;
constexpr ClUint kDeviceMaxWorkGroupSize = 0x1004u;
constexpr ClUint kDeviceMaxMemAllocSize = 0x1010u;
constexpr ClUint kDeviceGlobalMemSize = 0x101Fu;
constexpr ClUint kDeviceEndianLittle = 0x1026u;
constexpr ClUint kDeviceAvailable = 0x1027u;
constexpr ClUint kDeviceCompilerAvailable = 0x1028u;
constexpr ClUint kDeviceName = 0x102Bu;
constexpr ClUint kDeviceVendor = 0x102Cu;
constexpr ClUint kDeviceDoubleFpConfig = 0x1032u;
constexpr ClUint kDeviceHostUnifiedMemory = 0x1035u;

constexpr ClBitfield kFpRoundToNearest = 1ull << 2;
constexpr ClBitfield kFpFma = 1ull << 5;
constexpr ClBitfield kFpSoftFloat = 1ull << 6;

constexpr ClBitfield kMemReadWrite = 1ull << 0;
constexpr ClBitfield kMemWriteOnly = 1ull << 1;
constexpr ClBitfield kMemReadOnly = 1ull << 2;
constexpr ClBitfield kMemAllocHostPtr = 1ull << 4;
constexpr ClBitfield kMemCopyHostPtr = 1ull << 5;
constexpr ClBitfield kMapRead = 1ull << 0;
constexpr ClBitfield kMapWrite = 1ull << 1;

struct Api {
    DynLib dll{L"OpenCL.dll", "libOpenCL.so.1"};
    template<class T> bool load(T& fn, const char* name) {
        fn = dll.sym_as<T>(name);
        return fn != nullptr;
    }

    ClInt (DSD_GPU_CALL *get_platforms)(ClUint, PlatformId*, ClUint*) = nullptr;
    ClInt (DSD_GPU_CALL *get_platform_info)(PlatformId, ClUint, size_t, void*, size_t*) = nullptr;
    ClInt (DSD_GPU_CALL *get_devices)(PlatformId, ClBitfield, ClUint, DeviceId*, ClUint*) = nullptr;
    ClInt (DSD_GPU_CALL *get_device_info)(DeviceId, ClUint, size_t, void*, size_t*) = nullptr;
    ContextHandle (DSD_GPU_CALL *create_context)(const intptr_t*, ClUint, const DeviceId*,
        void (DSD_GPU_CALL *)(const char*, const void*, size_t, void*), void*, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *release_context)(ContextHandle) = nullptr;
    QueueHandle (DSD_GPU_CALL *create_queue_props)(ContextHandle, DeviceId, const uint64_t*, ClInt*) = nullptr;
    QueueHandle (DSD_GPU_CALL *create_queue_legacy)(ContextHandle, DeviceId, ClBitfield, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *release_queue)(QueueHandle) = nullptr;
    MemHandle (DSD_GPU_CALL *create_buffer)(ContextHandle, ClBitfield, size_t, void*, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *release_mem)(MemHandle) = nullptr;
    ProgramHandle (DSD_GPU_CALL *create_program)(ContextHandle, ClUint, const char**, const size_t*, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *build_program)(ProgramHandle, ClUint, const DeviceId*, const char*,
        void (DSD_GPU_CALL *)(ProgramHandle, void*), void*) = nullptr;
    ClInt (DSD_GPU_CALL *release_program)(ProgramHandle) = nullptr;
    KernelHandle (DSD_GPU_CALL *create_kernel)(ProgramHandle, const char*, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *release_kernel)(KernelHandle) = nullptr;
    ClInt (DSD_GPU_CALL *set_arg)(KernelHandle, ClUint, size_t, const void*) = nullptr;
    ClInt (DSD_GPU_CALL *enqueue_nd)(QueueHandle, KernelHandle, ClUint, const size_t*, const size_t*,
        const size_t*, ClUint, const EventHandle*, EventHandle*) = nullptr;
    ClInt (DSD_GPU_CALL *enqueue_write)(QueueHandle, MemHandle, ClBool, size_t, size_t, const void*,
        ClUint, const EventHandle*, EventHandle*) = nullptr;
    ClInt (DSD_GPU_CALL *enqueue_read)(QueueHandle, MemHandle, ClBool, size_t, size_t, void*,
        ClUint, const EventHandle*, EventHandle*) = nullptr;
    void* (DSD_GPU_CALL *enqueue_map)(QueueHandle, MemHandle, ClBool, ClBitfield, size_t, size_t,
        ClUint, const EventHandle*, EventHandle*, ClInt*) = nullptr;
    ClInt (DSD_GPU_CALL *enqueue_unmap)(QueueHandle, MemHandle, void*, ClUint, const EventHandle*, EventHandle*) = nullptr;
    ClInt (DSD_GPU_CALL *finish)(QueueHandle) = nullptr;

    bool load_enum() {
        return dll && load(get_platforms, "clGetPlatformIDs")
            && load(get_platform_info, "clGetPlatformInfo")
            && load(get_devices, "clGetDeviceIDs")
            && load(get_device_info, "clGetDeviceInfo");
    }

    bool load_all() {
        if (!load_enum()) return false;
        load(create_queue_props, "clCreateCommandQueueWithProperties");
        load(create_queue_legacy, "clCreateCommandQueue");
        return (create_queue_props || create_queue_legacy)
            && load(create_context, "clCreateContext")
            && load(release_context, "clReleaseContext")
            && load(release_queue, "clReleaseCommandQueue")
            && load(create_buffer, "clCreateBuffer")
            && load(release_mem, "clReleaseMemObject")
            && load(create_program, "clCreateProgramWithSource")
            && load(build_program, "clBuildProgram")
            && load(release_program, "clReleaseProgram")
            && load(create_kernel, "clCreateKernel")
            && load(release_kernel, "clReleaseKernel")
            && load(set_arg, "clSetKernelArg")
            && load(enqueue_nd, "clEnqueueNDRangeKernel")
            && load(enqueue_write, "clEnqueueWriteBuffer")
            && load(enqueue_read, "clEnqueueReadBuffer")
            && load(enqueue_map, "clEnqueueMapBuffer")
            && load(enqueue_unmap, "clEnqueueUnmapMemObject")
            && load(finish, "clFinish");
    }

    QueueHandle make_queue(ContextHandle ctx, DeviceId dev) const {
        ClInt err = -1;
        if (create_queue_props) {
            if (auto q = create_queue_props(ctx, dev, nullptr, &err); q && err == kSuccess)
                return q;
        }
        if (create_queue_legacy) {
            err = -1;
            if (auto q = create_queue_legacy(ctx, dev, 0, &err); q && err == kSuccess)
                return q;
        }
        return nullptr;
    }
};

struct Candidate {
    PlatformId platform = nullptr;
    DeviceId device = nullptr;
    GpuDeviceInfo info;
    uint64_t max_alloc_bytes = 0;
    uint64_t global_mem_bytes = 0;
    bool translation_layer = false;
};

std::string query_string(Api& api, DeviceId dev, ClUint param) {
    size_t sz = 0;
    if (api.get_device_info(dev, param, 0, nullptr, &sz) != kSuccess || !sz || sz > 4096)
        return {};
    std::string s(sz, '\0');
    if (api.get_device_info(dev, param, sz, s.data(), nullptr) != kSuccess)
        return {};
    return trim_ascii(std::move(s));
}

std::string query_platform_string(Api& api, PlatformId plat, ClUint param) {
    size_t sz = 0;
    if (api.get_platform_info(plat, param, 0, nullptr, &sz) != kSuccess || !sz || sz > 4096)
        return {};
    std::string s(sz, '\0');
    if (api.get_platform_info(plat, param, sz, s.data(), nullptr) != kSuccess)
        return {};
    return trim_ascii(std::move(s));
}

template<class T>
bool query_scalar(Api& api, DeviceId dev, ClUint param, T& out) {
    return api.get_device_info(dev, param, sizeof(T), &out, nullptr) == kSuccess;
}

std::vector<Candidate> enumerate_candidates(Api& api) {
    std::vector<Candidate> list;
    ClUint num_platforms = 0;
    if (api.get_platforms(0, nullptr, &num_platforms) != kSuccess || !num_platforms || num_platforms > 64)
        return list;
    std::vector<PlatformId> platforms(num_platforms);
    if (api.get_platforms(num_platforms, platforms.data(), &num_platforms) != kSuccess)
        return list;

    for (PlatformId plat : platforms) {
        const std::string plat_name = query_platform_string(api, plat, kPlatformName);
        const std::string plat_vendor = query_platform_string(api, plat, kPlatformVendor);
        const bool is_clon12 = contains_icase(plat_name, "OpenCLOn12") ||
                               contains_icase(plat_vendor, "Microsoft");

        ClUint num_devs = 0;
        if (api.get_devices(plat, kDeviceTypeGpu, 0, nullptr, &num_devs) != kSuccess || !num_devs || num_devs > 64)
            continue;
        std::vector<DeviceId> devs(num_devs);
        if (api.get_devices(plat, kDeviceTypeGpu, num_devs, devs.data(), &num_devs) != kSuccess)
            continue;

        for (DeviceId dev : devs) {
            ClUint vendor_id = 0, compute_units = 0;
            ClBool available = 0, compiler = 0, little_endian = 0, unified_mem = 0;
            size_t max_wg = 0;
            ClBitfield fp64 = 0;
            ClUlong global_mem = 0, max_alloc = 0;

            if (!query_scalar(api, dev, kDeviceAvailable, available) || !available) continue;
            if (!query_scalar(api, dev, kDeviceCompilerAvailable, compiler) || !compiler) continue;
            if (!query_scalar(api, dev, kDeviceEndianLittle, little_endian) || !little_endian) continue;
            if (!query_scalar(api, dev, kDeviceMaxWorkGroupSize, max_wg) || max_wg < 256) continue;
            query_scalar(api, dev, kDeviceVendorId, vendor_id);
            if (vendor_id == 0x1414u) continue; // Skip Microsoft WARP software rasterizer.

            if (!query_scalar(api, dev, kDeviceDoubleFpConfig, fp64)) continue;
            constexpr ClBitfield required_fp64 = kFpFma | kFpRoundToNearest;
            if ((fp64 & required_fp64) != required_fp64 || (fp64 & kFpSoftFloat) != 0) continue;

            query_scalar(api, dev, kDeviceHostUnifiedMemory, unified_mem);
            query_scalar(api, dev, kDeviceMaxComputeUnits, compute_units);
            query_scalar(api, dev, kDeviceGlobalMemSize, global_mem);
            query_scalar(api, dev, kDeviceMaxMemAllocSize, max_alloc);

            std::string name = query_string(api, dev, kDeviceName);
            std::string vendor = query_string(api, dev, kDeviceVendor);
            if (name.empty()) name = "OpenCL FP64 GPU";

            Candidate c;
            c.platform = plat;
            c.device = dev;
            c.translation_layer = is_clon12;
            c.max_alloc_bytes = max_alloc;
            c.global_mem_bytes = global_mem;
            c.info.backend = "OpenCL";
            c.info.name = std::move(name);
            c.info.vendor = std::move(vendor);
            c.info.discrete = (unified_mem == kFalse);
            c.info.compute_units = compute_units;
            c.info.memory_mb = global_mem / (1024ull * 1024ull);
            list.push_back(std::move(c));
        }
    }

    // Deterministic priority:
    // 1) Native vendor ICD (AMD Adrenalin, Intel Arc, NVIDIA) before D3D12 translation layers
    // 2) Discrete GPUs (dedicated VRAM) before integrated GPUs (e.g. CPU iGPU)
    // 3) Larger dedicated memory, then more compute units
    std::stable_sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) {
        if (a.translation_layer != b.translation_layer) return !a.translation_layer;
        if (a.info.discrete != b.info.discrete) return a.info.discrete;
        if (a.global_mem_bytes != b.global_mem_bytes) return a.global_mem_bytes > b.global_mem_bytes;
        return a.info.compute_units > b.info.compute_units;
    });

    // Deduplicate if OpenCLOn12 mirrors an already-listed native GPU with the same name.
    std::vector<Candidate> unique;
    unique.reserve(list.size());
    for (auto& c : list) {
        if (c.translation_layer && std::any_of(unique.begin(), unique.end(),
            [&](const Candidate& u) { return !u.translation_layer && u.info.name == c.info.name; })) {
            continue;
        }
        c.info.id = "opencl:" + std::to_string(unique.size());
        unique.push_back(std::move(c));
    }
    return unique;
}

std::vector<GpuDeviceInfo> enumerate() {
    Api api;
    std::vector<GpuDeviceInfo> out;
    if (!api.load_enum()) return out;
    for (auto& c : enumerate_candidates(api))
        out.push_back(std::move(c.info));
    return out;
}

struct SharedContext {
    Api api;
    DeviceId device = nullptr;
    ContextHandle context = nullptr;
    ProgramHandle program = nullptr;
    uint64_t max_alloc_bytes = 0;
    std::string device_label;

    explicit SharedContext(unsigned ordinal) {
        if (!api.load_all()) return;
        const auto candidates = enumerate_candidates(api);
        if (ordinal >= candidates.size()) return;
        const auto& chosen = candidates[ordinal];
        device = chosen.device;
        max_alloc_bytes = chosen.max_alloc_bytes;
        device_label = chosen.info.name;

        ClInt err = -1;
        context = api.create_context(nullptr, 1, &device, nullptr, nullptr, &err);
        if (!context || err != kSuccess) {
            context = nullptr;
            return;
        }
        const char* src = opencl_fir_source;
        const size_t len = std::strlen(opencl_fir_source);
        program = api.create_program(context, 1, &src, &len, &err);
        if (!program || err != kSuccess ||
            api.build_program(program, 1, &device, nullptr, nullptr, nullptr) != kSuccess) {
            if (program) api.release_program(program);
            program = nullptr;
            api.release_context(context);
            context = nullptr;
        }
    }

    ~SharedContext() {
        if (program) api.release_program(program);
        if (context) api.release_context(context);
    }
};

std::shared_ptr<SharedContext> get_context(unsigned ordinal) {
    thread_local std::map<unsigned, std::weak_ptr<SharedContext>> cache;
    auto& slot = cache[ordinal];
    auto ctx = slot.lock();
    if (!ctx) {
        ctx = std::make_shared<SharedContext>(ordinal);
        if (!ctx->context || !ctx->program) return {};
        slot = ctx;
    }
    return ctx;
}

std::vector<unsigned> matching_ordinals(const ParsedSelector& sel) {
    Api api;
    std::vector<unsigned> out;
    if (sel.kind == SelectorKind::CudaAny || sel.kind == SelectorKind::CudaOrdinal)
        return out;
    if (!api.load_enum()) return out;
    const auto devs = enumerate_candidates(api);
    for (unsigned i = 0; i < devs.size(); ++i) {
        if (sel.kind == SelectorKind::OpenClOrdinal && i != sel.ordinal) continue;
        if (sel.kind == SelectorKind::Substring &&
            !contains_icase(devs[i].info.id, sel.raw) &&
            !contains_icase(devs[i].info.backend, sel.raw) &&
            !contains_icase(devs[i].info.name, sel.raw) &&
            !contains_icase(devs[i].info.vendor, sel.raw))
            continue;
        out.push_back(i);
    }
    return out;
}

struct DeviceBuffer {
    MemHandle mem = nullptr;
    size_t capacity = 0;

    bool ensure(SharedContext& ctx, ClBitfield flags, size_t n) {
        if (n <= capacity && mem) return true;
        release(ctx);
        const size_t size = std::max(n, size_t(65536));
        if (ctx.max_alloc_bytes && size > ctx.max_alloc_bytes) return false;
        ClInt err = -1;
        mem = ctx.api.create_buffer(ctx.context, flags, size, nullptr, &err);
        if (!mem || err != kSuccess) {
            mem = nullptr;
            return false;
        }
        capacity = size;
        return true;
    }

    void release(SharedContext& ctx) {
        if (mem) ctx.api.release_mem(mem);
        mem = nullptr;
        capacity = 0;
    }
};

struct PinnedBuffer {
    MemHandle mem = nullptr;
    void* ptr = nullptr;
    size_t capacity = 0;
    std::vector<uint8_t> fallback;

    bool ensure(SharedContext& ctx, QueueHandle queue, ClBitfield map_flags, size_t n) {
        if (n <= capacity && ptr) return true;
        release(ctx, queue);
        const size_t size = std::max(n, size_t(65536));
        ClInt err = -1;
        mem = ctx.api.create_buffer(ctx.context, kMemAllocHostPtr, size, nullptr, &err);
        if (mem && err == kSuccess) {
            ptr = ctx.api.enqueue_map(queue, mem, kTrue, map_flags, 0, size, 0, nullptr, nullptr, &err);
            if (ptr && err == kSuccess) {
                capacity = size;
                return true;
            }
            ctx.api.release_mem(mem);
            mem = nullptr;
            ptr = nullptr;
        }
        fallback.resize(size);
        ptr = fallback.data();
        capacity = size;
        return true;
    }

    void release(SharedContext& ctx, QueueHandle queue) {
        if (mem) {
            if (ptr && queue) {
                ctx.api.enqueue_unmap(queue, mem, ptr, 0, nullptr, nullptr);
                ctx.api.finish(queue);
            }
            ctx.api.release_mem(mem);
        }
        mem = nullptr;
        ptr = nullptr;
        capacity = 0;
        fallback.clear();
    }
};

struct FirRunner {
    std::shared_ptr<SharedContext> context;
    QueueHandle queue = nullptr;
    KernelHandle kernel = nullptr;
    MemHandle weights = nullptr;
    DeviceBuffer input, jobs, output;
    PinnedBuffer pinned_input, pinned_jobs, pinned_output;
    unsigned taps = 0;
    bool ready = false;

    FirRunner(std::span<const double> coefficients, unsigned count, unsigned ordinal)
        : context(get_context(ordinal)), taps(count) {
        if (!context || coefficients.empty()) return;
        if (context->max_alloc_bytes && coefficients.size_bytes() > context->max_alloc_bytes) return;
        auto& api = context->api;
        queue = api.make_queue(context->context, context->device);
        if (!queue) return;
        ClInt err = -1;
        kernel = api.create_kernel(context->program, "polyphase", &err);
        if (!kernel || err != kSuccess) return;
        weights = api.create_buffer(context->context, kMemReadOnly | kMemCopyHostPtr,
                                    coefficients.size_bytes(), const_cast<double*>(coefficients.data()), &err);
        ready = (weights != nullptr && err == kSuccess);
    }

    ~FirRunner() {
        if (!context) return;
        auto& api = context->api;
        if (queue) api.finish(queue);
        for (auto* p : {&pinned_input, &pinned_jobs, &pinned_output}) p->release(*context, queue);
        for (auto* d : {&input, &jobs, &output}) d->release(*context);
        if (weights) api.release_mem(weights);
        if (kernel) api.release_kernel(kernel);
        if (queue) api.release_queue(queue);
    }

    std::string backend_name() const {
        if (!ready || !context) return {};
        return "OpenCL [" + context->device_label + "]";
    }

    bool run(std::span<const Frame> in, std::span<const FirJob> table, std::span<Frame> out) {
        if (!ready || table.size() > std::numeric_limits<unsigned>::max()) return false;
        if (table.empty()) return true;
        auto& api = context->api;
        ready = input.ensure(*context, kMemReadOnly, in.size_bytes()) &&
                jobs.ensure(*context, kMemReadOnly, table.size_bytes()) &&
                output.ensure(*context, kMemWriteOnly, out.size_bytes()) &&
                pinned_input.ensure(*context, queue, kMapWrite, in.size_bytes()) &&
                pinned_jobs.ensure(*context, queue, kMapWrite, table.size_bytes()) &&
                pinned_output.ensure(*context, queue, kMapRead, out.size_bytes());
        if (!ready) return false;

        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());
        std::memcpy(pinned_jobs.ptr, table.data(), table.size_bytes());

        const ClUint count = static_cast<ClUint>(table.size());
        const ClUint taps_arg = static_cast<ClUint>(taps);
        constexpr size_t local = 256;
        const size_t global = ((table.size() + 7) / 8) * local;

        const bool args_ok =
            api.set_arg(kernel, 0, sizeof(MemHandle), &input.mem) == kSuccess &&
            api.set_arg(kernel, 1, sizeof(MemHandle), &weights) == kSuccess &&
            api.set_arg(kernel, 2, sizeof(MemHandle), &jobs.mem) == kSuccess &&
            api.set_arg(kernel, 3, sizeof(MemHandle), &output.mem) == kSuccess &&
            api.set_arg(kernel, 4, sizeof(ClUint), &taps_arg) == kSuccess &&
            api.set_arg(kernel, 5, sizeof(ClUint), &count) == kSuccess;

        const bool submitted = args_ok &&
            api.enqueue_write(queue, input.mem, kFalse, 0, in.size_bytes(), pinned_input.ptr, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_write(queue, jobs.mem, kFalse, 0, table.size_bytes(), pinned_jobs.ptr, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_nd(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_read(queue, output.mem, kFalse, 0, out.size_bytes(), pinned_output.ptr, 0, nullptr, nullptr) == kSuccess;

        ready = api.finish(queue) == kSuccess && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};

struct FdlRunner {
    std::shared_ptr<SharedContext> context;
    QueueHandle queue = nullptr;
    KernelHandle kernel = nullptr;
    MemHandle weights = nullptr;
    DeviceBuffer history, output;
    PinnedBuffer pinned_input, pinned_output;
    unsigned bins = 0, period = 0, partitions = 0;
    bool ready = false;

    FdlRunner(std::span<const CudaFdl::Complex> coefficients, unsigned size, unsigned length, unsigned ordinal)
        : context(get_context(ordinal)), bins(size), period(length) {
        if (!context || !std::has_single_bit(period) || period > bins || !bins ||
            coefficients.empty() || coefficients.size() % bins ||
            coefficients.size() > std::numeric_limits<unsigned>::max())
            return;
        partitions = static_cast<unsigned>(coefficients.size() / bins);
        const size_t history_bytes = size_t(period) * partitions * sizeof(CudaFdl::Complex);
        const size_t out_bytes = size_t(bins) * sizeof(CudaFdl::Complex);
        const size_t in_bytes = size_t(period) * sizeof(CudaFdl::Complex);
        if (context->max_alloc_bytes &&
            (coefficients.size_bytes() > context->max_alloc_bytes || history_bytes > context->max_alloc_bytes))
            return;

        auto& api = context->api;
        queue = api.make_queue(context->context, context->device);
        if (!queue) return;
        ClInt err = -1;
        kernel = api.create_kernel(context->program, "nupols_fdl", &err);
        if (!kernel || err != kSuccess) return;
        weights = api.create_buffer(context->context, kMemReadOnly | kMemCopyHostPtr,
                                    coefficients.size_bytes(),
                                    const_cast<CudaFdl::Complex*>(coefficients.data()), &err);
        if (!weights || err != kSuccess) return;

        ready = history.ensure(*context, kMemReadWrite, history_bytes) &&
                output.ensure(*context, kMemWriteOnly, out_bytes) &&
                pinned_input.ensure(*context, queue, kMapWrite, in_bytes) &&
                pinned_output.ensure(*context, queue, kMapRead, out_bytes);
    }

    ~FdlRunner() {
        if (!context) return;
        auto& api = context->api;
        if (queue) api.finish(queue);
        for (auto* p : {&pinned_input, &pinned_output}) p->release(*context, queue);
        for (auto* d : {&history, &output}) d->release(*context);
        if (weights) api.release_mem(weights);
        if (kernel) api.release_kernel(kernel);
        if (queue) api.release_queue(queue);
    }

    std::string backend_name() const {
        if (!ready || !context) return {};
        return "OpenCL [" + context->device_label + "]";
    }

    bool run(std::span<const CudaFdl::Complex> in, unsigned slot, unsigned count,
             std::span<CudaFdl::Complex> out) {
        if (!ready || in.size() != period || out.size() != bins || slot >= partitions ||
            !count || count > partitions)
            return false;
        auto& api = context->api;
        const size_t offset = size_t(slot) * in.size_bytes();
        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());

        const ClUint bins_arg = bins, period_arg = period, slot_arg = slot;
        const ClUint part_arg = partitions, count_arg = count;
        constexpr size_t local = 128;
        const size_t global = ((size_t(bins) + local - 1) / local) * local;

        const bool args_ok =
            api.set_arg(kernel, 0, sizeof(MemHandle), &weights) == kSuccess &&
            api.set_arg(kernel, 1, sizeof(MemHandle), &history.mem) == kSuccess &&
            api.set_arg(kernel, 2, sizeof(MemHandle), &output.mem) == kSuccess &&
            api.set_arg(kernel, 3, sizeof(ClUint), &bins_arg) == kSuccess &&
            api.set_arg(kernel, 4, sizeof(ClUint), &period_arg) == kSuccess &&
            api.set_arg(kernel, 5, sizeof(ClUint), &slot_arg) == kSuccess &&
            api.set_arg(kernel, 6, sizeof(ClUint), &part_arg) == kSuccess &&
            api.set_arg(kernel, 7, sizeof(ClUint), &count_arg) == kSuccess;

        const bool submitted = args_ok &&
            api.enqueue_write(queue, history.mem, kFalse, offset, in.size_bytes(), pinned_input.ptr, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_nd(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_read(queue, output.mem, kFalse, 0, out.size_bytes(), pinned_output.ptr, 0, nullptr, nullptr) == kSuccess;

        ready = api.finish(queue) == kSuccess && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};

struct FdlDdRunner {
    std::shared_ptr<SharedContext> context;
    QueueHandle queue = nullptr;
    KernelHandle kernel = nullptr;
    MemHandle weights = nullptr;
    DeviceBuffer history, output;
    PinnedBuffer pinned_input, pinned_output;
    unsigned bins = 0, period = 0, partitions = 0;
    bool ready = false;

    FdlDdRunner(std::span<const DdComplex> coefficients, unsigned size, unsigned length, unsigned ordinal)
        : context(get_context(ordinal)), bins(size), period(length) {
        if (!context || !std::has_single_bit(period) || period > bins || !bins ||
            coefficients.empty() || coefficients.size() % bins ||
            coefficients.size() > std::numeric_limits<unsigned>::max())
            return;
        partitions = static_cast<unsigned>(coefficients.size() / bins);
        const size_t history_bytes = size_t(period) * partitions * sizeof(DdComplex);
        const size_t out_bytes = size_t(bins) * sizeof(DdComplex);
        const size_t in_bytes = size_t(period) * sizeof(DdComplex);
        if (context->max_alloc_bytes &&
            (coefficients.size_bytes() > context->max_alloc_bytes || history_bytes > context->max_alloc_bytes))
            return;

        auto& api = context->api;
        queue = api.make_queue(context->context, context->device);
        if (!queue) return;
        ClInt err = -1;
        kernel = api.create_kernel(context->program, "nupols_fdl_dd", &err);
        if (!kernel || err != kSuccess) return;
        weights = api.create_buffer(context->context, kMemReadOnly | kMemCopyHostPtr,
                                    coefficients.size_bytes(),
                                    const_cast<DdComplex*>(coefficients.data()), &err);
        if (!weights || err != kSuccess) return;

        ready = history.ensure(*context, kMemReadWrite, history_bytes) &&
                output.ensure(*context, kMemWriteOnly, out_bytes) &&
                pinned_input.ensure(*context, queue, kMapWrite, in_bytes) &&
                pinned_output.ensure(*context, queue, kMapRead, out_bytes);
    }

    ~FdlDdRunner() {
        if (!context) return;
        auto& api = context->api;
        if (queue) api.finish(queue);
        for (auto* p : {&pinned_input, &pinned_output}) p->release(*context, queue);
        for (auto* d : {&history, &output}) d->release(*context);
        if (weights) api.release_mem(weights);
        if (kernel) api.release_kernel(kernel);
        if (queue) api.release_queue(queue);
    }

    std::string backend_name() const {
        if (!ready || !context) return {};
        return "OpenCL [" + context->device_label + "]";
    }

    bool run(std::span<const DdComplex> in, unsigned slot, unsigned count,
             std::span<DdComplex> out) {
        if (!ready || in.size() != period || out.size() != bins || slot >= partitions ||
            !count || count > partitions)
            return false;
        auto& api = context->api;
        const size_t offset = size_t(slot) * in.size_bytes();
        std::memcpy(pinned_input.ptr, in.data(), in.size_bytes());

        const ClUint bins_arg = bins, period_arg = period, slot_arg = slot;
        const ClUint part_arg = partitions, count_arg = count;
        constexpr size_t local = 128;
        const size_t global = ((size_t(bins) + local - 1) / local) * local;

        const bool args_ok =
            api.set_arg(kernel, 0, sizeof(MemHandle), &weights) == kSuccess &&
            api.set_arg(kernel, 1, sizeof(MemHandle), &history.mem) == kSuccess &&
            api.set_arg(kernel, 2, sizeof(MemHandle), &output.mem) == kSuccess &&
            api.set_arg(kernel, 3, sizeof(ClUint), &bins_arg) == kSuccess &&
            api.set_arg(kernel, 4, sizeof(ClUint), &period_arg) == kSuccess &&
            api.set_arg(kernel, 5, sizeof(ClUint), &slot_arg) == kSuccess &&
            api.set_arg(kernel, 6, sizeof(ClUint), &part_arg) == kSuccess &&
            api.set_arg(kernel, 7, sizeof(ClUint), &count_arg) == kSuccess;

        const bool submitted = args_ok &&
            api.enqueue_write(queue, history.mem, kFalse, offset, in.size_bytes(), pinned_input.ptr, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_nd(queue, kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr) == kSuccess &&
            api.enqueue_read(queue, output.mem, kFalse, 0, out.size_bytes(), pinned_output.ptr, 0, nullptr, nullptr) == kSuccess;

        ready = api.finish(queue) == kSuccess && submitted;
        if (ready) std::memcpy(out.data(), pinned_output.ptr, out.size_bytes());
        return ready;
    }
};
} // namespace opencl_backend
} // namespace

std::vector<GpuDeviceInfo> list_gpu_devices() {
    auto all = cuda_backend::enumerate();
    auto cl = opencl_backend::enumerate();
    all.insert(all.end(), std::make_move_iterator(cl.begin()), std::make_move_iterator(cl.end()));
    return all;
}

struct CudaFir::Impl {
    std::unique_ptr<cuda_backend::FirRunner> cuda;
    std::unique_ptr<opencl_backend::FirRunner> opencl;

    Impl(const wchar_t* file, std::span<const double> coefficients, unsigned taps, const wchar_t* selector) {
        const auto sel = parse_selector(narrow_utf8(selector));
        const std::filesystem::path ptx = file ? std::filesystem::path(file) : std::filesystem::path{};

        for (const int ord : cuda_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<cuda_backend::FirRunner>(ptx, coefficients, taps, ord);
            if (candidate->ready) {
                cuda = std::move(candidate);
                return;
            }
        }
        for (const unsigned ord : opencl_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<opencl_backend::FirRunner>(coefficients, taps, ord);
            if (candidate->ready) {
                opencl = std::move(candidate);
                return;
            }
        }
    }

    bool active() const {
        return (cuda && cuda->ready) || (opencl && opencl->ready);
    }

    std::string backend_name() const {
        if (cuda && cuda->ready) return cuda->backend_name();
        if (opencl && opencl->ready) return opencl->backend_name();
        return {};
    }

    bool run(std::span<const Frame> in, std::span<const FirJob> jobs, std::span<Frame> out) {
        if (cuda && cuda->ready) return cuda->run(in, jobs, out);
        if (opencl && opencl->ready) return opencl->run(in, jobs, out);
        return false;
    }
};

struct CudaFdl::Impl {
    static_assert(sizeof(Complex) == 2 * sizeof(double));
    std::unique_ptr<cuda_backend::FdlRunner> cuda;
    std::unique_ptr<opencl_backend::FdlRunner> opencl;

    Impl(const std::filesystem::path& file, std::span<const Complex> weights,
         unsigned bins, unsigned period, const wchar_t* selector) {
        const auto sel = parse_selector(narrow_utf8(selector));

        for (const int ord : cuda_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<cuda_backend::FdlRunner>(file, weights, bins, period, ord);
            if (candidate->ready) {
                cuda = std::move(candidate);
                return;
            }
        }
        for (const unsigned ord : opencl_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<opencl_backend::FdlRunner>(weights, bins, period, ord);
            if (candidate->ready) {
                opencl = std::move(candidate);
                return;
            }
        }
    }

    bool active() const {
        return (cuda && cuda->ready) || (opencl && opencl->ready);
    }

    std::string backend_name() const {
        if (cuda && cuda->ready) return cuda->backend_name();
        if (opencl && opencl->ready) return opencl->backend_name();
        return {};
    }

    bool run(std::span<const Complex> in, unsigned slot, unsigned active_count, std::span<Complex> out) {
        if (cuda && cuda->ready) return cuda->run(in, slot, active_count, out);
        if (opencl && opencl->ready) return opencl->run(in, slot, active_count, out);
        return false;
    }
};

CudaFir::CudaFir(const wchar_t* module, std::span<const double> coefficients, unsigned taps,
                 const wchar_t* selector)
    : p_(std::make_unique<Impl>(module, coefficients, taps, selector)) {}
CudaFir::~CudaFir() = default;
bool CudaFir::active() const { return p_->active(); }
std::string CudaFir::backend_name() const { return p_->backend_name(); }
bool CudaFir::run(std::span<const Frame> input, std::span<const FirJob> jobs, std::span<Frame> output) {
    return p_->run(input, jobs, output);
}

CudaFdl::CudaFdl(const std::filesystem::path& file, std::span<const Complex> weights,
                 unsigned bins, unsigned period, const wchar_t* selector)
    : p_(std::make_unique<Impl>(file, weights, bins, period, selector)) {}
CudaFdl::~CudaFdl() = default;
bool CudaFdl::active() const { return p_->active(); }
std::string CudaFdl::backend_name() const { return p_->backend_name(); }
bool CudaFdl::run(std::span<const Complex> input, unsigned slot, unsigned active, std::span<Complex> output) {
    return p_->run(input, slot, active, output);
}

struct CudaFdlDd::Impl {
    std::unique_ptr<cuda_backend::FdlDdRunner> cuda;
    std::unique_ptr<opencl_backend::FdlDdRunner> opencl;

    Impl(const std::filesystem::path& file, std::span<const DdComplex> weights,
         unsigned bins, unsigned period, const wchar_t* selector) {
        const auto sel = parse_selector(narrow_utf8(selector));

        for (const int ord : cuda_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<cuda_backend::FdlDdRunner>(file, weights, bins, period, ord);
            if (candidate->ready) {
                cuda = std::move(candidate);
                return;
            }
        }
        for (const unsigned ord : opencl_backend::matching_ordinals(sel)) {
            auto candidate = std::make_unique<opencl_backend::FdlDdRunner>(weights, bins, period, ord);
            if (candidate->ready) {
                opencl = std::move(candidate);
                return;
            }
        }
    }

    bool active() const {
        return (cuda && cuda->ready) || (opencl && opencl->ready);
    }

    std::string backend_name() const {
        if (cuda && cuda->ready) return cuda->backend_name();
        if (opencl && opencl->ready) return opencl->backend_name();
        return {};
    }

    bool run(std::span<const DdComplex> in, unsigned slot, unsigned active_count, std::span<DdComplex> out) {
        if (cuda && cuda->ready) return cuda->run(in, slot, active_count, out);
        if (opencl && opencl->ready) return opencl->run(in, slot, active_count, out);
        return false;
    }
};

CudaFdlDd::CudaFdlDd(const std::filesystem::path& file, std::span<const DdComplex> weights,
                     unsigned bins, unsigned period, const wchar_t* selector)
    : p_(std::make_unique<Impl>(file, weights, bins, period, selector)) {}
CudaFdlDd::~CudaFdlDd() = default;
bool CudaFdlDd::active() const { return p_->active(); }
std::string CudaFdlDd::backend_name() const { return p_->backend_name(); }
bool CudaFdlDd::run(std::span<const DdComplex> input, unsigned slot, unsigned active, std::span<DdComplex> output) {
    return p_->run(input, slot, active, output);
}
}
