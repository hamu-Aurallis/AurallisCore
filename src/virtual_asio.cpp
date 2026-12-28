#include "bridge.hpp"

#include <unknwn.h>
#include <avrt.h>
#include <mmsystem.h>
#include "asio_abi.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <thread>
#include <vector>

namespace {
std::atomic<long> objects=0;

template<class T> T sample_count(uint64_t n) {
    T value{};
    value.hi=static_cast<unsigned long>(n>>32);
    value.lo=static_cast<unsigned long>(n);
    return value;
}

class VirtualAsio final : public IASIO {
public:
    VirtualAsio() { ++objects; }
    ~VirtualAsio() {
        stop();
        --objects;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid!=IID_IUnknown && iid!=dsd::asio_guid) return E_NOINTERFACE;
        *out=static_cast<IASIO*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto count=--refs_;
        if (!count) delete this;
        return count;
    }
    ASIOBool init(void*) override { return ASIOTrue; }
    void getDriverName(char* name) override { std::strcpy(name,"Aurallis Core"); }
    long getDriverVersion() override { return 100; }
    void getErrorMessage(char* error) override {
        std::snprintf(error,124,"%s",error_);
    }
    ASIOError getChannels(long* input,long* output) override {
        *input=0; *output=2; return ASE_OK;
    }
    ASIOError getLatencies(long* input,long* output) override {
        *input=0; *output=buffer_size_*2; return ASE_OK;
    }
    ASIOError getBufferSize(long* min,long* max,long* preferred,long* granularity) override {
        *min=128; *max=dsd::packet_frames; *preferred=512; *granularity=-1;
        return ASE_OK;
    }
    ASIOError canSampleRate(ASIOSampleRate rate) override {
        for (const auto valid:dsd::rates) if (rate==valid) return ASE_OK;
        return ASE_NoClock;
    }
    ASIOError getSampleRate(ASIOSampleRate* rate) override { *rate=rate_; return ASE_OK; }
    ASIOError setSampleRate(ASIOSampleRate rate) override {
        if (canSampleRate(rate)!=ASE_OK) return ASE_NoClock;
        rate_=static_cast<unsigned>(rate);
        return ASE_OK;
    }
    ASIOError getClockSources(ASIOClockSource* sources,long* n) override {
        if (*n<1) return ASE_InvalidParameter;
        sources[0]={0,-1,-1,ASIOTrue,{}};
        std::strcpy(sources[0].name,"Aurallis Core");
        *n=1;
        return ASE_OK;
    }
    ASIOError setClockSource(long n) override { return n==0?ASE_OK:ASE_NotPresent; }
    ASIOError getSamplePosition(ASIOSamples* position,ASIOTimeStamp* timestamp) override {
        *position=sample_count<ASIOSamples>(position_.load());
        *timestamp=sample_count<ASIOTimeStamp>(stamp_.load());
        return running_?ASE_OK:ASE_SPNotAdvancing;
    }
    ASIOError getChannelInfo(ASIOChannelInfo* info) override {
        if (info->isInput || info->channel<0 || info->channel>1) return ASE_InvalidParameter;
        info->isActive=active_[info->channel]?ASIOTrue:ASIOFalse;
        info->channelGroup=0;
        info->type=ASIOSTInt32LSB;
        std::strcpy(info->name,info->channel?"Right":"Left");
        return ASE_OK;
    }
    ASIOError createBuffers(ASIOBufferInfo* infos,long channels,long size,ASIOCallbacks* host) override {
        if (!infos || !host || !host->bufferSwitch || channels<1 || channels>2
            || size<64 || size>static_cast<long>(dsd::packet_frames)) return ASE_InvalidParameter;
        if (running_ || configured_) return ASE_InvalidMode;
        bool seen[2]{};
        for(long i=0;i<channels;++i) {
            const auto ch=infos[i].channelNum;
            if (infos[i].isInput || ch<0 || ch>1 || seen[ch]) return ASE_InvalidParameter;
            seen[ch]=true;
        }
        try {
            for(long i=0;i<channels;++i) {
                const auto ch=infos[i].channelNum;
                for(unsigned b=0;b<2;++b) {
                    buffers_[ch][b].assign(size,0);
                    infos[i].buffers[b]=buffers_[ch][b].data();
                }
                active_[ch]=true;
            }
        } catch (const std::bad_alloc&) {
            disposeBuffers();
            return ASE_NoMemory;
        }
        buffer_size_=size;
        callbacks_=*host;
        timed_=callbacks_.bufferSwitchTimeInfo && callbacks_.asioMessage
            && callbacks_.asioMessage(kAsioSupportsTimeInfo,0,nullptr,nullptr)==1;
        configured_=true;
        return ASE_OK;
    }
    ASIOError disposeBuffers() override {
        stop();
        for(unsigned ch=0;ch<2;++ch) {
            active_[ch]=false;
            for(auto& b:buffers_[ch]) b.clear();
        }
        configured_=false;
        return ASE_OK;
    }
    ASIOError start() override {
        if (!configured_ || running_) return ASE_InvalidMode;
        for (unsigned ch=0;ch<2;++ch)
            for (unsigned b=0;b<2;++b)
                std::fill(buffers_[ch][b].begin(),buffers_[ch][b].end(),0);
        if (!mapping_.open()) {
            error_="Start AurallisCore.exe in virtual driver input mode first.";
            return ASE_NotPresent;
        }
        // Keep the named mutex locked on the audio thread for its lifetime.
        producer_=CreateMutexW(nullptr,FALSE,dsd::producer_name);
        if (!producer_) { mapping_.close(); return ASE_NotPresent; }
        ready_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!ready_) { stop(); return ASE_NoMemory; }
        try {
            running_=true;
            thread_=std::thread([this]{run();});
        } catch (...) {
            stop();
            return ASE_NoMemory;
        }
        WaitForSingleObject(ready_,INFINITE);
        if (!running_) {
            error_="Another application already owns the virtual ASIO output.";
            stop();
            return ASE_HWMalfunction;
        }
        error_="";
        return ASE_OK;
    }
    ASIOError stop() override {
        running_=false;
        if (thread_.joinable()) thread_.join();
        if (producer_) CloseHandle(producer_);
        if (ready_) CloseHandle(ready_);
        producer_=ready_=nullptr;
        mapping_.close();
        return ASE_OK;
    }
    ASIOError controlPanel() override { return ASE_NotPresent; }
    ASIOError future(long selector,void* parameter) override {
        if (selector==kAsioCanTimeInfo) return ASE_SUCCESS;
        if ((selector==kAsioCanDoIoFormat || selector==kAsioSetIoFormat) && parameter)
            return static_cast<ASIOIoFormat*>(parameter)->FormatType==kASIOPCMFormat?ASE_SUCCESS:ASE_NotPresent;
        if (selector==kAsioGetIoFormat && parameter) {
            static_cast<ASIOIoFormat*>(parameter)->FormatType=kASIOPCMFormat;
            return ASE_SUCCESS;
        }
        return ASE_NotPresent;
    }
    ASIOError outputReady() override { return ASE_OK; }
private:
    std::atomic<ULONG> refs_=1;
    std::atomic<bool> running_=false;
    bool configured_=false,timed_=false;
    bool active_[2]{};
    std::atomic<unsigned> rate_=44100;
    unsigned buffer_size_=512;
    const char* error_="";
    std::atomic<uint64_t> position_=0,stamp_=0;
    ASIOCallbacks callbacks_{};
    std::vector<int32_t> buffers_[2][2];
    dsd::Mapping mapping_;
    std::thread thread_;
    HANDLE producer_=nullptr,ready_=nullptr;

    void publish(dsd::SharedPcm& pcm,unsigned half,unsigned rate) {
        if (auto* packet=pcm.begin_write()) {
            packet->rate=rate;
            packet->length=buffer_size_;
            constexpr double scale=1./2147483648.;
            for (unsigned i=0;i<buffer_size_;++i)
                packet->pcm[i]={active_[0]?buffers_[0][half][i]*scale:0,
                                active_[1]?buffers_[1][half][i]*scale:0};
            pcm.finish_write(packet->length);
        }
    }

    void run() {
        const auto owned=WaitForSingleObject(producer_,0);
        if (owned!=WAIT_OBJECT_0 && owned!=WAIT_ABANDONED) {
            running_=false;
            SetEvent(ready_);
            return;
        }
        SetEvent(ready_);
        DWORD task=0;
        const auto mmcss=AvSetMmThreadCharacteristicsW(L"Pro Audio",&task);
        const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_MODIFY_STATE|SYNCHRONIZE);
        LARGE_INTEGER frequency{},now{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&now);
        double next=static_cast<double>(now.QuadPart);
        uint64_t count=0;
        unsigned half=0;
        uint32_t prev_ms=timeGetTime();
        uint64_t extended_ms=prev_ms;
        auto* pcm=mapping_.get();
        unsigned previous_rate=rate_.load();
        bool had_callback=false;
        publish(*pcm,1,previous_rate);
        while (running_ && pcm->signature.load(std::memory_order_acquire)==dsd::bridge_signature) {
            QueryPerformanceCounter(&now);
            const auto remaining=next-now.QuadPart;
            if (remaining>0) {
                const auto delay=std::max<LONGLONG>(1,static_cast<LONGLONG>(remaining*10000000/frequency.QuadPart));
                LARGE_INTEGER relative{};
                relative.QuadPart=-delay;
                if (timer && SetWaitableTimer(timer,&relative,0,nullptr,nullptr,FALSE))
                    WaitForSingleObject(timer,100);
                else Sleep(1);
                continue;
            }
            const auto ms=timeGetTime();
            extended_ms+=static_cast<uint32_t>(ms-prev_ms);
            prev_ms=ms;
            const auto nanos=extended_ms*1000000;
            position_.store(count);
            stamp_.store(nanos);
            const unsigned rate=rate_.load(std::memory_order_relaxed);
            if (had_callback) publish(*pcm,half^1,previous_rate);
            if (timed_) {
                ASIOTime time{};
                time.timeInfo.sampleRate=rate;
                time.timeInfo.speed=1;
                time.timeInfo.systemTime=sample_count<ASIOTimeStamp>(nanos);
                time.timeInfo.samplePosition=sample_count<ASIOSamples>(count);
                time.timeInfo.flags=kSystemTimeValid|kSamplePositionValid|kSampleRateValid|kSpeedValid;
                if (rate!=previous_rate) time.timeInfo.flags|=kSampleRateChanged;
                callbacks_.bufferSwitchTimeInfo(&time,half,ASIOTrue);
            } else {
                callbacks_.bufferSwitch(half,ASIOTrue);
            }
            had_callback=true;
            previous_rate=rate;
            half^=1;
            count+=buffer_size_;
            const double trim=1+pcm->pace_ppm.load(std::memory_order_relaxed)*1e-6;
            const double period=double(frequency.QuadPart)*buffer_size_/(rate*trim);
            next=std::max(next+period,now.QuadPart-period);
        }
        if (had_callback && pcm->signature.load(std::memory_order_acquire)==dsd::bridge_signature)
            publish(*pcm,half^1,previous_rate);
        if (timer) CloseHandle(timer);
        if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
        ReleaseMutex(producer_);
    }
};

class Factory final : public IClassFactory {
public:
    Factory() { ++objects; }
    ~Factory() { --objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid!=IID_IUnknown && iid!=IID_IClassFactory) return E_NOINTERFACE;
        *out=static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto n=--refs_;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer,REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* driver=new(std::nothrow) VirtualAsio;
        if (!driver) return E_OUTOFMEMORY;
        const auto hr=driver->QueryInterface(iid,out);
        driver->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) ++objects; else --objects;
        return S_OK;
    }
private:
    std::atomic<ULONG> refs_=1;
};
}

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID cls,REFIID iid,void** out) {
    if (!out) return E_POINTER;
    *out=nullptr;
    if (cls!=dsd::asio_guid) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory=new(std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    const auto hr=factory->QueryInterface(iid,out);
    factory->Release();
    return hr;
}

extern "C" HRESULT WINAPI DllCanUnloadNow() {
    return objects.load()==0?S_OK:S_FALSE;
}
