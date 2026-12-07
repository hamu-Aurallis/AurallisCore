#pragma once
#include "dsp.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <memory>
#include <stdexcept>

namespace dsd {
inline constexpr wchar_t mapping_name[]=L"Local\\AurallisCore.Pcm.v1";
inline constexpr wchar_t producer_name[]=L"Local\\AurallisCore.AsioProducer.v1";
inline constexpr wchar_t asio_name[]=L"Aurallis Core";
inline constexpr wchar_t asio_clsid[]=L"{E38DA906-2501-4060-936C-2FE87A706EC1}";
inline constexpr GUID asio_guid={0xe38da906,0x2501,0x4060,{0x93,0x6c,0x2f,0xe8,0x7a,0x70,0x6e,0xc1}};
inline constexpr unsigned packet_frames=1024, packet_count=1024;
inline constexpr uint32_t bridge_signature=0x41555231;
inline constexpr unsigned rates[]={32000,44100,48000,64000,88200,96000,128000,176400,192000};

inline bool supported_pcm(unsigned rate) {
    for (const auto r:rates) if (r==rate) return true;
    return false;
}

struct PcmPacket {
    uint32_t rate, length;
    Frame pcm[packet_frames];
};

struct SharedPcm {
    alignas(64) std::atomic<uint32_t> signature{0};
    std::atomic<int32_t> pace_ppm{0};
    alignas(64) std::atomic<uint64_t> written{0};
    std::atomic<uint64_t> written_frames{0};
    std::atomic<uint64_t> dropped{0};
    alignas(64) std::atomic<uint64_t> read{0};
    std::atomic<uint64_t> read_frames{0};
    PcmPacket packets[packet_count];

    PcmPacket* begin_write() {
        const auto w=written.load(std::memory_order_relaxed);
        if (w-read.load(std::memory_order_acquire)>=packet_count) {
            dropped.fetch_add(1,std::memory_order_relaxed);
            return nullptr;
        }
        return &packets[w%packet_count];
    }
    void finish_write(unsigned frames) {
        written_frames.fetch_add(frames,std::memory_order_relaxed);
        written.fetch_add(1,std::memory_order_release);
    }
    const PcmPacket* front() const {
        const auto r=read.load(std::memory_order_relaxed);
        if (r==written.load(std::memory_order_acquire)) return nullptr;
        return &packets[r%packet_count];
    }
    void pop() {
        const auto r=read.load(std::memory_order_relaxed);
        read_frames.fetch_add(packets[r%packet_count].length,std::memory_order_relaxed);
        read.store(r+1,std::memory_order_release);
    }
    uint64_t queued_frames() const {
        const auto r=read_frames.load(std::memory_order_acquire);
        return written_frames.load(std::memory_order_acquire)-r;
    }
};
static_assert(std::atomic<uint64_t>::is_always_lock_free);

class Mapping {
public:
    Mapping()=default;
    Mapping(const Mapping&)=delete;
    Mapping& operator=(const Mapping&)=delete;
    ~Mapping() { close(); }

    void create() {
        map_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,
            static_cast<DWORD>(sizeof(SharedPcm)),mapping_name);
        const auto error=GetLastError();
        if (!map_ || error==ERROR_ALREADY_EXISTS) {
            close();
            throw std::runtime_error("Cannot create ASIO shared memory. Is another bridge running?");
        }
        if (!view()) {
            close();
            throw std::runtime_error("Cannot map ASIO shared memory");
        }
        std::construct_at(pcm_);
        owner_=true;
        pcm_->signature.store(bridge_signature,std::memory_order_release);
    }
    bool open() {
        map_=OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,mapping_name);
        if (map_ && view() && pcm_->signature.load(std::memory_order_acquire)==bridge_signature)
            return true;
        close();
        return false;
    }
    void close() {
        if (pcm_) {
            if (owner_) pcm_->signature.store(0,std::memory_order_release);
            UnmapViewOfFile(pcm_);
        }
        if (map_) CloseHandle(map_);
        pcm_=nullptr;
        map_=nullptr;
        owner_=false;
    }
    SharedPcm* get() const { return pcm_; }
private:
    bool view() {
        pcm_=static_cast<SharedPcm*>(MapViewOfFile(map_,FILE_MAP_ALL_ACCESS,0,0,sizeof(SharedPcm)));
        return pcm_!=nullptr;
    }
    HANDLE map_=nullptr;
    SharedPcm* pcm_=nullptr;
    bool owner_=false;
};
}
