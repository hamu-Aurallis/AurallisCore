#include "audio.hpp"
#include "asio_abi.hpp"

#include <algorithm>
#include <bit>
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
        hwnd=CreateWindowExW(0,L"STATIC",L"AurallisCoreAsioHost",0,0,0,0,0,
                             HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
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
        throw std::runtime_error(std::string("ASIO init failed: ")+error);
    }
    return driver;
}

void set_dsd(IASIO& driver,unsigned rate) {
    ASIOIoFormat format{};
    format.FormatType=kASIODSDFormat;
    asio_ok(driver.future(kAsioSetIoFormat,&format),"Set Native DSD mode",&driver);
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
    NativeOutput(const std::wstring& name,unsigned rate,DsdQueue& queue,bool packed_byte_units)
        : driver_(driver_from_registry(name)), queue_(queue), rate_(rate) {
        long input=0,output=0,min=0,max=0,preferred=0,step=0;
        asio_ok(driver_->getChannels(&input,&output),"Get ASIO channels");
        if (output<2) throw std::runtime_error("ASIO driver has no stereo output. Check that the DAC is connected.");
        set_dsd(*driver_,rate);
        asio_ok(driver_->getBufferSize(&min,&max,&preferred,&step),"Get ASIO buffer size");
        if (preferred<=0 || preferred<min || preferred>max || preferred>4194304)
            throw std::runtime_error("Invalid ASIO buffer size");
        for (long c=0;c<2;++c) {
            info_[c].channelNum=c;
            ASIOChannelInfo ci{};
            ci.channel=c;
            asio_ok(driver_->getChannelInfo(&ci),"Get ASIO sample type");
            if (ci.type!=ASIOSTDSDInt8LSB1 && ci.type!=ASIOSTDSDInt8MSB1)
                throw std::runtime_error("Unsupported ASIO Native DSD packing (type "+std::to_string(ci.type)+")");
            msb_[c]=ci.type==ASIOSTDSDInt8MSB1;
        }
        const unsigned divisor=packed_byte_units?1:8;
        if (preferred%divisor) throw std::runtime_error("ASIO packed DSD buffer size is not byte aligned");
        scratch_.resize(preferred/divisor);
        NativeOutput* empty=nullptr;
        if (!current_.compare_exchange_strong(empty,this))
            throw std::runtime_error("An ASIO output is already open");
        try {
            asio_ok(driver_->createBuffers(info_,2,preferred,&callbacks_),"Create ASIO DSD buffers");
            created_=true;
            for (long i=0;i<2;++i)
                if (!info_[0].buffers[i] || !info_[1].buffers[i])
                    throw std::runtime_error("ASIO provided a null audio buffer");
            post_output_=driver_->outputReady()==ASE_OK;
            for (long h=0;h<2;++h) fill(h,false);
            std::cout<<"Native ASIO: "<<rate<<" bit/s/ch, reported buffer "<<preferred
                     <<", "<<scratch_.size()<<" packed bytes/channel, packing "
                     <<(msb_[0]?"MSB1":"LSB1")<<", outputReady="<<(post_output_?"yes":"no")<<"\n";
        } catch (...) {
            close();
            throw;
        }
    }
    ~NativeOutput() override { close(); }
    void start() override {
        started_=true;
        asio_ok(driver_->start(),"Start Native DSD");
    }
    bool failed() const override { return failure_.load(); }
    uint64_t underruns() const override { return gaps_.load(); }
    size_t chunk() const override { return scratch_.size(); }

private:
    AsioDriver driver_;
    DsdQueue& queue_;
    unsigned rate_;
    bool msb_[2]{},created_=false,started_=false,post_output_=false;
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
            n=queue_.take(scratch_);
            if (n<scratch_.size()) ++gaps_;
        }
        const auto l=static_cast<uint8_t*>(info_[0].buffers[half]);
        const auto r=static_cast<uint8_t*>(info_[1].buffers[half]);
        for (size_t i=0;i<n;++i) {
            l[i]=msb_[0]?reverse_bits(scratch_[i].l):scratch_[i].l;
            r[i]=msb_[1]?reverse_bits(scratch_[i].r):scratch_[i].r;
        }
        std::memset(l+n,msb_[0]?0x69:0x96,scratch_.size()-n);
        std::memset(r+n,msb_[1]?0x69:0x96,scratch_.size()-n);
        if (running && post_output_) driver_->outputReady();
    }
    void close() {
        if (started_) driver_->stop();
        current_.store(nullptr);
        if (created_) driver_->disposeBuffers();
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

std::unique_ptr<AudioOut> open_native(const std::wstring& driver,unsigned rate,DsdQueue& queue,bool bytes) {
    return std::make_unique<NativeOutput>(driver,rate,queue,bytes);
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
    ASIOChannelInfo dci{};
    const auto dci_res=driver->getChannelInfo(&dci);
    long dmin=0,dmax=0,dpref=0,dgran=0;
    const auto dbuf_res=driver->getBufferSize(&dmin,&dmax,&dpref,&dgran);
    std::cout<<"DSD Mode       : can="<<err_str(can_dsd)<<", set="<<err_str(set_dsd_res)
             <<", ch0 type="<<dci.type<<" ("<<err_str(dci_res)<<")"
             <<", buf="<<dmin<<"/"<<dmax<<"/"<<dpref<<" ("<<err_str(dbuf_res)<<")\n";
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
