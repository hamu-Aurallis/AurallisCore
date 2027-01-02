#include "audio.hpp"
#include "asio_abi.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace dsd {
DsdQueue::DsdQueue(size_t capacity) : bytes_(std::bit_ceil(capacity)),mask_(bytes_.size()-1) {}
size_t DsdQueue::available() const {
    const auto r=read_.load(std::memory_order_acquire);
    return next_.load(std::memory_order_acquire)-r;
}
size_t DsdQueue::free() const { return bytes_.size()-available(); }
void DsdQueue::push(std::span<const BytePair> data) {
    const auto w=next_.load(std::memory_order_relaxed);
    if (data.size()>free()) throw std::runtime_error("Converted DSD queue overflow");
    const auto slot=w&mask_;
    const auto count=std::min(data.size(),bytes_.size()-slot);
    std::copy_n(data.begin(),count,bytes_.begin()+slot);
    std::copy(data.begin()+count,data.end(),bytes_.begin());
    next_.store(w+data.size(),std::memory_order_release);
}
uint64_t DsdQueue::consumed() const { return read_.load(std::memory_order_acquire); }
size_t DsdQueue::take(std::span<BytePair> dst,bool even) {
    const auto r=read_.load(std::memory_order_relaxed);
    auto count=std::min(dst.size(),next_.load(std::memory_order_acquire)-r);
    if (even) count-=count%2;
    const auto slot=r&mask_;
    const auto first=std::min(count,bytes_.size()-slot);
    std::copy_n(bytes_.begin()+slot,first,dst.begin());
    std::copy_n(bytes_.begin(),count-first,dst.begin()+first);
    read_.store(r+count,std::memory_order_release);
    return count;
}

PcmQueue::PcmQueue(size_t capacity) : frames_(std::bit_ceil(capacity)),mask_(frames_.size()-1) {}
size_t PcmQueue::available() const {
    const auto r=read_.load(std::memory_order_acquire);
    return next_.load(std::memory_order_acquire)-r;
}
size_t PcmQueue::free() const { return frames_.size()-available(); }
void PcmQueue::push(std::span<const PcmFrame32> data) {
    const auto w=next_.load(std::memory_order_relaxed);
    if (data.size()>free()) throw std::runtime_error("Converted PCM queue overflow");
    const auto slot=w&mask_;
    const auto count=std::min(data.size(),frames_.size()-slot);
    std::copy_n(data.begin(),count,frames_.begin()+slot);
    std::copy(data.begin()+count,data.end(),frames_.begin());
    next_.store(w+data.size(),std::memory_order_release);
}
uint64_t PcmQueue::consumed() const { return read_.load(std::memory_order_acquire); }
size_t PcmQueue::take(std::span<PcmFrame32> dst) {
    const auto r=read_.load(std::memory_order_relaxed);
    const auto count=std::min(dst.size(),next_.load(std::memory_order_acquire)-r);
    const auto slot=r&mask_;
    const auto first=std::min(count,frames_.size()-slot);
    std::copy_n(frames_.begin()+slot,first,dst.begin());
    std::copy_n(frames_.begin(),count-first,dst.begin()+first);
    read_.store(r+count,std::memory_order_release);
    return count;
}

namespace {
void asio_ok(ASIOError result,const char* operation,IASIO* driver=nullptr) {
    if (result==ASE_OK || result==ASE_SUCCESS) return;
    std::string msg=std::string(operation)+" (ASIO "+std::to_string(result)+")";
    if (driver) {
        char detail[128]{};
        driver->getErrorMessage(detail);
        if (detail[0]) msg+=std::string(": ")+detail;
    }
    throw std::runtime_error(msg);
}
struct ReleaseAsio { void operator()(IASIO* p) const { p->Release(); } };
using AsioPtr=std::unique_ptr<IASIO,ReleaseAsio>;

struct AsioWindow {
    HWND hwnd=nullptr;
    AsioWindow() {
        // Use a hidden top-level WS_POPUP tool window instead of HWND_MESSAGE:
        // some ASIO drivers (e.g. Realtek ASIO / DirectSound-backed drivers) call
        // SetCooperativeLevel or GetAncestor(GA_ROOT) and fail init() on message-only windows.
        hwnd=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"AurallisCoreAsioHost",WS_POPUP,
                             0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    }
    ~AsioWindow() { if (hwnd) DestroyWindow(hwnd); }
    AsioWindow(const AsioWindow&)=delete;
    AsioWindow& operator=(const AsioWindow&)=delete;
    AsioWindow(AsioWindow&& other) noexcept : hwnd(other.hwnd) { other.hwnd=nullptr; }
    AsioWindow& operator=(AsioWindow&& other) noexcept {
        if (this!=&other) {
            if (hwnd) DestroyWindow(hwnd);
            hwnd=other.hwnd;
            other.hwnd=nullptr;
        }
        return *this;
    }
};

struct AsioDriver {
    AsioWindow window;
    AsioPtr ptr;
    IASIO* operator->() const { return ptr.get(); }
    IASIO& operator*() const { return *ptr; }
    IASIO* get() const { return ptr.get(); }
};

AsioDriver driver_from_registry(const std::wstring& name) {
    if (name==asio_name || name.find(L'\\')!=std::wstring::npos)
        throw std::runtime_error("Select a hardware ASIO output");
    wchar_t clsid[64]{};
    DWORD length=sizeof(clsid);
    const auto key=L"SOFTWARE\\ASIO\\"+name;
    if (RegGetValueW(HKEY_LOCAL_MACHINE,key.c_str(),L"CLSID",RRF_RT_REG_SZ,
                     nullptr,clsid,&length)!=ERROR_SUCCESS)
        throw std::runtime_error("64-bit hardware ASIO driver not found");
    GUID guid{};
    check_hr(CLSIDFromString(clsid,&guid),"Parse ASIO CLSID");
    IASIO* raw=nullptr;
    check_hr(CoCreateInstance(guid,nullptr,CLSCTX_INPROC_SERVER,guid,reinterpret_cast<void**>(&raw)),
             "Load hardware ASIO");
    AsioDriver driver{AsioWindow{},AsioPtr(raw)};
    HWND window=driver.window.hwnd;
    if (!window) window=GetConsoleWindow();
    if (!window) window=GetDesktopWindow();
    if (!driver->init(window)) {
        char error[128]{};
        driver->getErrorMessage(error);
        if (error[0]) throw std::runtime_error(std::string("ASIO init failed: ")+error);
        throw std::runtime_error("ASIO init failed (driver rejected initialization; verify device is active or switch output in Settings)");
    }
    return driver;
}

const char* asio_dsd_order_name(AsioDsdOrder order) {
    switch (order) {
    case AsioDsdOrder::auto_detect: return "auto";
    case AsioDsdOrder::msb1: return "msb1";
    case AsioDsdOrder::lsb1: return "lsb1";
    case AsioDsdOrder::msb1_bswap32: return "msb1-bswap32";
    case AsioDsdOrder::lsb1_bswap32: return "lsb1-bswap32";
    }
    return "auto";
}

void resolve_dsd_packing(ASIOSampleType type,AsioDsdOrder order,bool& msb_out,bool& bswap32_out) {
    switch (order) {
    case AsioDsdOrder::auto_detect:
        msb_out=(type==ASIOSTDSDInt8MSB1);
        bswap32_out=false;
        break;
    case AsioDsdOrder::msb1:
        msb_out=true;
        bswap32_out=false;
        break;
    case AsioDsdOrder::lsb1:
        msb_out=false;
        bswap32_out=false;
        break;
    case AsioDsdOrder::msb1_bswap32:
        msb_out=true;
        bswap32_out=true;
        break;
    case AsioDsdOrder::lsb1_bswap32:
        msb_out=false;
        bswap32_out=true;
        break;
    }
}

void write_dsd_channel(uint8_t* dst,const BytePair* src,size_t n,size_t total,unsigned ch,bool msb,bool bswap32) {
    const uint8_t sil=msb?0x69u:0x96u;
    if (!bswap32) {
        for (size_t i=0;i<n;++i) {
            const uint8_t raw=ch==0?src[i].l:src[i].r;
            dst[i]=msb?reverse_bits(raw):raw;
        }
        if (n<total) std::memset(dst+n,sil,total-n);
        return;
    }
    const auto byte_at=[&](size_t idx) -> uint8_t {
        if (idx>=n) return sil;
        const uint8_t raw=ch==0?src[idx].l:src[idx].r;
        return msb?reverse_bits(raw):raw;
    };
    const size_t aligned=total&~size_t(3);
    for (size_t i=0;i<aligned;i+=4) {
        dst[i+0]=byte_at(i+3);
        dst[i+1]=byte_at(i+2);
        dst[i+2]=byte_at(i+1);
        dst[i+3]=byte_at(i+0);
    }
    for (size_t i=aligned;i<total;++i) dst[i]=byte_at(i);
}

void set_dsd(IASIO& driver,unsigned rate) {
    ASIOIoFormat format{};
    format.FormatType=kASIODSDFormat;
    asio_ok(driver.future(kAsioSetIoFormat,&format),"Set Native DSD mode",&driver);
    if (format.FormatType!=kASIODSDFormat)
        throw std::runtime_error("ASIO driver rejected Native DSD mode (FormatType="
                                 +std::to_string(format.FormatType)+")");
    ASIOIoFormat verify{};
    const auto verify_res=driver.future(kAsioGetIoFormat,&verify);
    if ((verify_res==ASE_OK || verify_res==ASE_SUCCESS) && verify.FormatType!=kASIODSDFormat)
        throw std::runtime_error("ASIO driver remained outside Native DSD mode after kAsioSetIoFormat (FormatType="
                                 +std::to_string(verify.FormatType)+")");
    const auto support=driver.canSampleRate(rate);
    if (support==ASE_NoClock)
        throw std::runtime_error("No ASIO clock at requested DSD rate "+std::to_string(rate)+
                                 " Hz. The DAC may not support this DSD rate/family.");
    asio_ok(support,("Check Native DSD rate "+std::to_string(rate)+" Hz").c_str(),&driver);
    asio_ok(driver.setSampleRate(rate),("Set Native DSD rate "+std::to_string(rate)+" Hz").c_str(),&driver);
    ASIOSampleRate actual=0;
    asio_ok(driver.getSampleRate(&actual),"Get Native DSD rate",&driver);
    if (actual!=rate)
        throw std::runtime_error("ASIO returned a different DSD rate ("+std::to_string(static_cast<uint64_t>(actual))+
                                 " vs requested "+std::to_string(rate)+" Hz)");
}

void set_pcm(IASIO& driver,unsigned rate) {
    ASIOIoFormat format{};
    format.FormatType=kASIOPCMFormat;
    const auto mode=driver.future(kAsioSetIoFormat,&format);
    if (mode!=ASE_OK && mode!=ASE_SUCCESS && mode!=ASE_NotPresent && mode!=ASE_InvalidMode)
        asio_ok(mode,"Set ASIO PCM mode",&driver);
    const auto support=driver.canSampleRate(rate);
    if (support==ASE_NoClock)
        throw std::runtime_error("No ASIO clock at requested PCM rate "+std::to_string(rate)+
                                 " Hz. Check the USB DAC connection and rate support.");
    asio_ok(support,("Check ASIO PCM rate "+std::to_string(rate)+" Hz").c_str(),&driver);
    asio_ok(driver.setSampleRate(rate),("Set ASIO PCM rate "+std::to_string(rate)+" Hz").c_str(),&driver);
    ASIOSampleRate actual=0;
    asio_ok(driver.getSampleRate(&actual),"Get ASIO PCM rate",&driver);
    if (actual!=rate)
        throw std::runtime_error("ASIO returned a different PCM rate ("+std::to_string(static_cast<uint64_t>(actual))+
                                 " vs requested "+std::to_string(rate)+" Hz)");
}

void write_asio_pcm(void* dst,ASIOSampleType type,const PcmFrame32* src,size_t n,size_t total,unsigned ch) {
    const auto sample_at=[ch](const PcmFrame32& f){ return ch==0?f.l:f.r; };
    switch (type) {
    case ASIOSTInt32LSB: {
        auto* out=static_cast<int32_t*>(dst);
        for (size_t i=0;i<n;++i) out[i]=sample_at(src[i]);
        std::memset(out+n,0,(total-n)*sizeof(int32_t));
        break;
    }
    case ASIOSTInt32LSB24: {
        auto* out=static_cast<int32_t*>(dst);
        for (size_t i=0;i<n;++i) out[i]=sample_at(src[i])>>8;
        std::memset(out+n,0,(total-n)*sizeof(int32_t));
        break;
    }
    case ASIOSTInt24LSB: {
        auto* out=static_cast<uint8_t*>(dst);
        for (size_t i=0;i<n;++i) {
            const uint32_t v=static_cast<uint32_t>(sample_at(src[i]))>>8;
            out[3*i+0]=static_cast<uint8_t>(v&0xffu);
            out[3*i+1]=static_cast<uint8_t>((v>>8)&0xffu);
            out[3*i+2]=static_cast<uint8_t>((v>>16)&0xffu);
        }
        std::memset(out+3*n,0,(total-n)*3);
        break;
    }
    case ASIOSTFloat32LSB: {
        auto* out=static_cast<float*>(dst);
        for (size_t i=0;i<n;++i) out[i]=static_cast<float>(sample_at(src[i])/2147483648.0);
        std::memset(out+n,0,(total-n)*sizeof(float));
        break;
    }
    case ASIOSTInt16LSB: {
        auto* out=static_cast<int16_t*>(dst);
        for (size_t i=0;i<n;++i) out[i]=static_cast<int16_t>(sample_at(src[i])>>16);
        std::memset(out+n,0,(total-n)*sizeof(int16_t));
        break;
    }
    default:
        break;
    }
}

bool supported_asio_pcm_type(ASIOSampleType type) {
    return type==ASIOSTInt32LSB || type==ASIOSTInt32LSB24 || type==ASIOSTInt24LSB
        || type==ASIOSTFloat32LSB || type==ASIOSTInt16LSB;
}

class NativeOutput final : public AudioOut {
public:
    NativeOutput(const std::wstring& name,unsigned rate,DsdQueue& queue,bool packed_byte_units,AsioDsdOrder dsd_order)
        : driver_(driver_from_registry(name)), queue_(queue), rate_(rate), dsd_order_(dsd_order) {
        long input=0,output=0,min=0,max=0,preferred=0,step=0;
        asio_ok(driver_->getChannels(&input,&output),"Get ASIO channels",driver_.get());
        if (output<2) throw std::runtime_error("ASIO driver has no stereo output. Check that the DAC is connected.");
        set_dsd(*driver_,rate);
        dsd_mode_set_=true;
        asio_ok(driver_->getBufferSize(&min,&max,&preferred,&step),"Get ASIO buffer size",driver_.get());
        if (preferred<=0 || preferred<min || preferred>max || preferred>4194304)
            throw std::runtime_error("Invalid ASIO buffer size");
        for (long c=0;c<2;++c) {
            info_[c].channelNum=c;
            ASIOChannelInfo ci{};
            ci.channel=c;
            asio_ok(driver_->getChannelInfo(&ci),"Get ASIO sample type",driver_.get());
            if (ci.type!=ASIOSTDSDInt8LSB1 && ci.type!=ASIOSTDSDInt8MSB1)
                throw std::runtime_error("Unsupported ASIO Native DSD packing (type "+std::to_string(ci.type)+")");
            reported_type_[c]=ci.type;
            resolve_dsd_packing(ci.type,dsd_order_,msb_[c],bswap32_);
        }
        const unsigned divisor=packed_byte_units?1:8;
        if (preferred%divisor) throw std::runtime_error("ASIO packed DSD buffer size is not byte aligned");
        scratch_.resize(preferred/divisor);
        const double buf_ms=1000.0*double(scratch_.size()*8)/double(rate_);
        preroll_callbacks_=std::clamp<unsigned>(
            static_cast<unsigned>(std::ceil(0.070*double(rate_)/double(scratch_.size()*8))),1u,32u);
        preroll_remaining_.store(preroll_callbacks_,std::memory_order_relaxed);
        NativeOutput* empty=nullptr;
        if (!current_.compare_exchange_strong(empty,this))
            throw std::runtime_error("An ASIO output is already open");
        try {
            asio_ok(driver_->createBuffers(info_,2,preferred,&callbacks_),"Create ASIO DSD buffers",driver_.get());
            created_=true;
            for (long i=0;i<2;++i)
                if (!info_[0].buffers[i] || !info_[1].buffers[i])
                    throw std::runtime_error("ASIO provided a null audio buffer");
            for (long c=0;c<2;++c) {
                ASIOChannelInfo ci{};
                ci.channel=c;
                asio_ok(driver_->getChannelInfo(&ci),"Re-check ASIO sample type after createBuffers",driver_.get());
                if (ci.type!=ASIOSTDSDInt8LSB1 && ci.type!=ASIOSTDSDInt8MSB1)
                    throw std::runtime_error("ASIO sample type changed to non-DSD after createBuffers (type "
                                             +std::to_string(ci.type)+")");
                if (ci.type!=reported_type_[c]) {
                    std::cout<<"Native ASIO note: ch"<<c<<" sample type changed after createBuffers ("
                             <<reported_type_[c]<<" -> "<<ci.type<<")\n";
                    reported_type_[c]=ci.type;
                    resolve_dsd_packing(ci.type,dsd_order_,msb_[c],bswap32_);
                }
            }
            post_output_=driver_->outputReady()==ASE_OK;
            for (long h=0;h<2;++h) fill(h,false);
            char ms_buf[32]{};
            std::snprintf(ms_buf,sizeof(ms_buf),"%.2f",buf_ms);
            std::cout<<"Native ASIO: "<<rate<<" bit/s/ch, reported buffer "<<preferred
                     <<" (min="<<min<<", max="<<max<<", gran="<<step<<", units="
                     <<(packed_byte_units?"bytes":"bits")<<"), "<<scratch_.size()
                     <<" packed bytes/ch ("<<ms_buf<<" ms/buf), ch0/1 type="
                     <<reported_type_[0]<<"/"<<reported_type_[1]
                     <<", packing "<<(msb_[0]?"MSB1":"LSB1")<<(bswap32_?"+bswap32":"")
                     <<" (override="<<asio_dsd_order_name(dsd_order_)<<"), preroll="
                     <<preroll_callbacks_<<" bufs, outputReady="<<(post_output_?"yes":"no")<<"\n";
            if (!packed_byte_units && buf_ms<0.35) {
                std::cout<<"Native ASIO warning: buffer duration ("<<ms_buf
                         <<" ms) is unusually short for bit-unit reporting; if audio sounds noisy or distorted, "
                         <<"try ASIO DSD Buffer Units = bytes (--asio-units bytes).\n";
            }
        } catch (...) {
            close();
            throw;
        }
    }
    ~NativeOutput() override { close(); }
    void start() override {
        preroll_remaining_.store(preroll_callbacks_,std::memory_order_relaxed);
        started_=true;
        asio_ok(driver_->start(),"Start Native DSD",driver_.get());
    }
    bool failed() const override { return failure_.load(); }
    uint64_t underruns() const override { return gaps_.load(); }
    size_t chunk() const override { return scratch_.size(); }

private:
    AsioDriver driver_;
    DsdQueue& queue_;
    unsigned rate_;
    AsioDsdOrder dsd_order_=AsioDsdOrder::auto_detect;
    ASIOSampleType reported_type_[2]{};
    bool msb_[2]{},bswap32_=false,dsd_mode_set_=false,created_=false,started_=false,post_output_=false,closed_=false;
    unsigned preroll_callbacks_=1;
    std::atomic<unsigned> preroll_remaining_=0;
    std::atomic<bool> failure_=false;
    std::atomic<uint64_t> gaps_=0;
    ASIOBufferInfo info_[2]{};
    std::vector<BytePair> scratch_;
    static inline std::atomic<NativeOutput*> current_=nullptr;

    static void buffer(long i,ASIOBool) {
        if (auto* out=current_.load(); out && out->created_ && i>=0 && i<2)
            out->fill(i,true);
    }
    static ASIOTime* timed(ASIOTime* time,long i,ASIOBool direct) {
        buffer(i,direct);
        return time;
    }
    static void changed(ASIOSampleRate rate) {
        if (auto* out=current_.load(); out && rate!=out->rate_) out->failure_=true;
    }
    static long message(long selector,long value,void*,double*) {
        switch (selector) {
        case kAsioEngineVersion: return 2;
        case kAsioSupportsTimeInfo: return 1;
        case kAsioSelectorSupported:
            return value==kAsioEngineVersion || value==kAsioResetRequest
                || value==kAsioResyncRequest || value==kAsioSupportsTimeInfo
                || value==kAsioLatenciesChanged;
        case kAsioResetRequest:
        case kAsioResyncRequest:
            if (auto* out=current_.load()) out->failure_=true;
            return 1;
        case kAsioLatenciesChanged: return 1;
        default: return 0;
        }
    }
    ASIOCallbacks callbacks_{buffer,changed,message,timed};

    void fill(long half,bool running) {
        size_t n=0;
        if (running && !failed()) {
            const unsigned rem=preroll_remaining_.load(std::memory_order_relaxed);
            if (rem>0) {
                preroll_remaining_.store(rem-1,std::memory_order_relaxed);
            } else {
                n=queue_.take(scratch_);
                if (n<scratch_.size()) ++gaps_;
            }
        }
        const auto l=static_cast<uint8_t*>(info_[0].buffers[half]);
        const auto r=static_cast<uint8_t*>(info_[1].buffers[half]);
        write_dsd_channel(l,scratch_.data(),n,scratch_.size(),0,msb_[0],bswap32_);
        write_dsd_channel(r,scratch_.data(),n,scratch_.size(),1,msb_[1],bswap32_);
        if (running && post_output_) driver_->outputReady();
    }
    void close() {
        if (closed_) return;
        closed_=true;
        if (started_) {
            started_=false;
            driver_->stop();
        }
        if (current_.load()==this) current_.store(nullptr);
        if (created_) {
            created_=false;
            driver_->disposeBuffers();
        }
        if (dsd_mode_set_ && driver_.get()) {
            dsd_mode_set_=false;
            try {
                ASIOIoFormat pcm_fmt{};
                pcm_fmt.FormatType=kASIOPCMFormat;
                driver_->future(kAsioSetIoFormat,&pcm_fmt);
            } catch (...) {}
        }
    }
};

class NativePcmOutput final : public AudioOut {
public:
    NativePcmOutput(const std::wstring& name,unsigned rate,PcmQueue& queue)
        : driver_(driver_from_registry(name)), queue_(queue), rate_(rate) {
        long input=0,output=0,min=0,max=0,preferred=0,step=0;
        asio_ok(driver_->getChannels(&input,&output),"Get ASIO channels");
        if (output<2) throw std::runtime_error("ASIO driver has no stereo output. Check that the DAC is connected.");
        set_pcm(*driver_,rate);
        asio_ok(driver_->getBufferSize(&min,&max,&preferred,&step),"Get ASIO buffer size");
        if (preferred<=0 || preferred<min || preferred>max || preferred>4194304)
            throw std::runtime_error("Invalid ASIO buffer size");
        for (long c=0;c<2;++c) {
            info_[c].channelNum=c;
            ASIOChannelInfo ci{};
            ci.channel=c;
            asio_ok(driver_->getChannelInfo(&ci),"Get ASIO PCM sample type");
            if (!supported_asio_pcm_type(ci.type))
                throw std::runtime_error("Unsupported ASIO PCM sample type (type "+std::to_string(ci.type)+")");
            types_[c]=ci.type;
        }
        scratch_.resize(static_cast<size_t>(preferred));
        NativePcmOutput* empty=nullptr;
        if (!current_.compare_exchange_strong(empty,this))
            throw std::runtime_error("An ASIO PCM output is already open");
        try {
            asio_ok(driver_->createBuffers(info_,2,preferred,&callbacks_),"Create ASIO PCM buffers");
            created_=true;
            for (long i=0;i<2;++i)
                if (!info_[0].buffers[i] || !info_[1].buffers[i])
                    throw std::runtime_error("ASIO provided a null audio buffer");
            post_output_=driver_->outputReady()==ASE_OK;
            for (long h=0;h<2;++h) fill(h,false);
            std::cout<<"Native ASIO PCM: "<<rate<<" Hz, buffer "<<preferred
                     <<" frames, sample type "<<types_[0]<<"\n";
        } catch (...) {
            close();
            throw;
        }
    }
    ~NativePcmOutput() override { close(); }
    void start() override {
        started_=true;
        asio_ok(driver_->start(),"Start Native ASIO PCM");
    }
    bool failed() const override { return failure_.load(); }
    uint64_t underruns() const override { return gaps_.load(); }
    size_t chunk() const override { return scratch_.size(); }

private:
    AsioDriver driver_;
    PcmQueue& queue_;
    unsigned rate_;
    ASIOSampleType types_[2]{};
    bool created_=false,started_=false,post_output_=false;
    std::atomic<bool> failure_=false;
    std::atomic<uint64_t> gaps_=0;
    ASIOBufferInfo info_[2]{};
    std::vector<PcmFrame32> scratch_;
    static inline std::atomic<NativePcmOutput*> current_=nullptr;

    static void buffer(long i,ASIOBool) {
        if (auto* out=current_.load(); out && out->created_ && i>=0 && i<2)
            out->fill(i,true);
    }
    static ASIOTime* timed(ASIOTime* time,long i,ASIOBool direct) {
        buffer(i,direct);
        return time;
    }
    static void changed(ASIOSampleRate rate) {
        if (auto* out=current_.load(); out && rate!=out->rate_) out->failure_=true;
    }
    static long message(long selector,long value,void*,double*) {
        switch (selector) {
        case kAsioEngineVersion: return 2;
        case kAsioSupportsTimeInfo: return 1;
        case kAsioSelectorSupported:
            return value==kAsioEngineVersion || value==kAsioResetRequest
                || value==kAsioResyncRequest || value==kAsioSupportsTimeInfo
                || value==kAsioLatenciesChanged;
        case kAsioResetRequest:
        case kAsioResyncRequest:
            if (auto* out=current_.load()) out->failure_=true;
            return 1;
        case kAsioLatenciesChanged: return 1;
        default: return 0;
        }
    }
    ASIOCallbacks callbacks_{buffer,changed,message,timed};

    void fill(long half,bool running) {
        size_t n=0;
        if (running && !failed()) {
            n=queue_.take(scratch_);
            if (n<scratch_.size()) ++gaps_;
        }
        write_asio_pcm(info_[0].buffers[half],types_[0],scratch_.data(),n,scratch_.size(),0);
        write_asio_pcm(info_[1].buffers[half],types_[1],scratch_.data(),n,scratch_.size(),1);
        if (running && post_output_) driver_->outputReady();
    }
    void close() {
        if (started_) driver_->stop();
        current_.store(nullptr);
        if (created_) driver_->disposeBuffers();
    }
};
}

std::unique_ptr<AudioOut> open_native(const std::wstring& driver,unsigned rate,DsdQueue& queue,bool bytes,AsioDsdOrder dsd_order) {
    return std::make_unique<NativeOutput>(driver,rate,queue,bytes,dsd_order);
}

std::unique_ptr<AudioOut> open_native_pcm(const std::wstring& driver,unsigned rate,PcmQueue& queue) {
    return std::make_unique<NativePcmOutput>(driver,rate,queue);
}

void probe_native(const std::wstring& name,unsigned rate) {
    auto driver=driver_from_registry(name);
    long input=0,output=0;
    asio_ok(driver->getChannels(&input,&output),"Get ASIO channels");
    if (output<2) throw std::runtime_error("ASIO driver has no stereo output. Check that the DAC is connected.");
    set_dsd(*driver,rate);
    long min=0,max=0,size=0,step=0;
    asio_ok(driver->getBufferSize(&min,&max,&size,&step),"Get ASIO buffer size");
    ASIOChannelInfo ci{};
    asio_ok(driver->getChannelInfo(&ci),"Get ASIO DSD packing");
    std::cout<<"Native DSD supported at "<<rate<<" bit/s/ch. ASIO type "<<ci.type
             <<", buffer min/max/preferred "<<min<<"/"<<max<<"/"<<size<<"\n";
}

void probe_native_pcm(const std::wstring& name,unsigned rate) {
    auto driver=driver_from_registry(name);
    long input=0,output=0;
    asio_ok(driver->getChannels(&input,&output),"Get ASIO channels",driver.get());
    if (output<2) throw std::runtime_error("ASIO driver has no stereo output. Check that the DAC is connected.");
    set_pcm(*driver,rate);
    long min=0,max=0,size=0,step=0;
    asio_ok(driver->getBufferSize(&min,&max,&size,&step),"Get ASIO buffer size",driver.get());
    ASIOChannelInfo ci{};
    asio_ok(driver->getChannelInfo(&ci),"Get ASIO PCM sample type",driver.get());
    std::cout<<"Native PCM supported at "<<rate<<" Hz. ASIO type "<<ci.type
             <<", buffer min/max/preferred "<<min<<"/"<<max<<"/"<<size<<"\n";
}

bool native_available(const std::wstring& name) {
    try {
        auto driver=driver_from_registry(name);
        long input=0,output=0;
        if (driver->getChannels(&input,&output)!=ASE_OK) return false;
        return output>=2;
    } catch (...) {
        return false;
    }
}

void diagnose_native(const std::wstring& name) {
    const auto err_str=[](ASIOError r) -> std::string {
        if (r==ASE_OK || r==ASE_SUCCESS) return "OK";
        if (r==ASE_NotPresent) return "NotPresent";
        if (r==ASE_NoClock) return "NoClock";
        if (r==ASE_InvalidMode) return "InvalidMode";
        return "ASIO("+std::to_string(r)+")";
    };
    std::cout<<"=== ASIO Driver Diagnostic ===\n";
    auto driver=driver_from_registry(name);
    char dname[64]{};
    driver->getDriverName(dname);
    std::cout<<"Driver Name    : "<<dname<<" (version "<<driver->getDriverVersion()<<")\n";
    long in_ch=0,out_ch=0;
    const auto ch_res=driver->getChannels(&in_ch,&out_ch);
    std::cout<<"Channels       : "<<err_str(ch_res)<<" (in="<<in_ch<<", out="<<out_ch<<")\n";
    long bmin=0,bmax=0,bpref=0,bgran=0;
    const auto buf_res=driver->getBufferSize(&bmin,&bmax,&bpref,&bgran);
    std::cout<<"Buffer (init)  : "<<err_str(buf_res)<<" (min="<<bmin<<", max="<<bmax
             <<", preferred="<<bpref<<", gran="<<bgran<<")\n";
    ASIOIoFormat fmt{};
    const auto get_fmt=driver->future(kAsioGetIoFormat,&fmt);
    std::cout<<"Current Format : "<<err_str(get_fmt)<<" (type="<<fmt.FormatType<<")\n";

    // PCM probe
    fmt.FormatType=kASIOPCMFormat;
    const auto set_pcm_res=driver->future(kAsioSetIoFormat,&fmt);
    ASIOChannelInfo pci{};
    const auto pci_res=driver->getChannelInfo(&pci);
    std::cout<<"PCM Mode       : set="<<err_str(set_pcm_res)<<", ch0 type="<<pci.type
             <<" ("<<err_str(pci_res)<<")\n";
    std::cout<<"PCM Rates      :";
    for (unsigned r : {44100u,48000u,88200u,96000u,176400u,192000u,352800u,384000u,705600u,768000u}) {
        const auto cr=driver->canSampleRate(r);
        std::cout<<" "<<r<<"="<<err_str(cr);
    }
    std::cout<<"\n";

    // DSD probe
    fmt.FormatType=kASIODSDFormat;
    const auto can_dsd=driver->future(kAsioCanDoIoFormat,&fmt);
    const auto set_dsd_res=driver->future(kAsioSetIoFormat,&fmt);
    ASIOIoFormat verify_fmt{};
    const auto get_dsd_fmt=driver->future(kAsioGetIoFormat,&verify_fmt);
    ASIOChannelInfo dci{};
    const auto dci_res=driver->getChannelInfo(&dci);
    long dmin=0,dmax=0,dpref=0,dgran=0;
    const auto dbuf_res=driver->getBufferSize(&dmin,&dmax,&dpref,&dgran);
    std::cout<<"DSD Mode       : can="<<err_str(can_dsd)<<", set="<<err_str(set_dsd_res)
             <<" (outFmt="<<fmt.FormatType<<", getFmt="<<err_str(get_dsd_fmt)<<":"<<verify_fmt.FormatType<<")"
             <<", ch0 type="<<dci.type<<" ("<<err_str(dci_res)<<")"
             <<", buf="<<dmin<<"/"<<dmax<<"/"<<dpref<<" gran="<<dgran<<" ("<<err_str(dbuf_res)<<")\n";
    if (set_dsd_res==ASE_OK || set_dsd_res==ASE_SUCCESS) {
        std::cout<<"DSD 44.1k fam  :";
        for (unsigned m : {64u,128u,256u,512u}) {
            const auto cr=driver->canSampleRate(44100u*m);
            std::cout<<" DSD"<<m<<"="<<err_str(cr);
        }
        std::cout<<"\nDSD 48k fam    :";
        for (unsigned m : {64u,128u,256u,512u}) {
            const auto cr=driver->canSampleRate(48000u*m);
            std::cout<<" DSD"<<m<<"="<<err_str(cr);
        }
        std::cout<<"\n";
        // Restore PCM mode cleanly
        fmt.FormatType=kASIOPCMFormat;
        driver->future(kAsioSetIoFormat,&fmt);
    }
}
}
