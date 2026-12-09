#pragma once
#include "bridge.hpp"

#include <cstdio>
#include <string>
#include <string_view>

namespace dsd {
class DsdQueue {
public:
    explicit DsdQueue(size_t capacity);
    size_t available() const;
    size_t free() const;
    void push(std::span<const BytePair> data);
    size_t take(std::span<BytePair> dst,bool even=false);
    uint64_t consumed() const;
private:
    std::vector<BytePair> bytes_;
    size_t mask_;
    alignas(64) std::atomic<uint64_t> read_=0;
    alignas(64) std::atomic<uint64_t> next_=0;
};

class PcmQueue {
public:
    explicit PcmQueue(size_t capacity);
    size_t available() const;
    size_t free() const;
    void push(std::span<const PcmFrame32> data);
    size_t take(std::span<PcmFrame32> dst);
    uint64_t consumed() const;
private:
    std::vector<PcmFrame32> frames_;
    size_t mask_;
    alignas(64) std::atomic<uint64_t> read_=0;
    alignas(64) std::atomic<uint64_t> next_=0;
};

class AudioOut {
public:
    virtual ~AudioOut()=default;
    virtual void start()=0;
    virtual bool failed() const=0;
    virtual uint64_t underruns() const=0;
    virtual size_t chunk() const=0;
};

class Capture {
public:
    Capture(const std::wstring& endpoint, unsigned pid);
    ~Capture();
    Capture(const Capture&)=delete;
    Capture& operator=(const Capture&)=delete;
    unsigned rate() const;
    void poll(std::vector<Frame>& pending);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class AsioDsdOrder {
    auto_detect,
    msb1,
    lsb1,
    msb1_bswap32,
    lsb1_bswap32
};

std::unique_ptr<AudioOut> open_native(const std::wstring& driver, unsigned dsd_rate, DsdQueue&,
                                     bool packed_byte_units, AsioDsdOrder dsd_order=AsioDsdOrder::auto_detect);
std::unique_ptr<AudioOut> open_dop(const std::wstring& endpoint, unsigned dsd_rate, DsdQueue&);
std::unique_ptr<AudioOut> open_native_pcm(const std::wstring& driver, unsigned pcm_rate, PcmQueue&);
std::unique_ptr<AudioOut> open_wasapi_pcm(const std::wstring& endpoint, unsigned pcm_rate, unsigned bits, PcmQueue&);
void list_devices(bool machine_readable=false);
bool same_endpoint(const std::wstring& first,const std::wstring& second);
void probe_native(const std::wstring& driver, unsigned dsd_rate);
void probe_native_pcm(const std::wstring& driver, unsigned pcm_rate);
bool native_available(const std::wstring& driver);
bool wasapi_available(const std::wstring& endpoint);
void diagnose_native(const std::wstring& driver);
void check_hr(HRESULT hr, const char* operation);
}
