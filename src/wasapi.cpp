#include "audio.hpp"

#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propidl.h>
#include <propvarutil.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace dsd {
void check_hr(HRESULT hr,const char* operation) {
    if (SUCCEEDED(hr)) return;
    char code[20]{};
    std::snprintf(code,sizeof(code),"0x%08lX",static_cast<unsigned long>(hr));
    throw std::runtime_error(std::string(operation)+" ("+code+")");
}

namespace {
template<class T> struct Release { void operator()(T* p) const { p->Release(); } };
template<class T> using Com=std::unique_ptr<T,Release<T>>;
template<class T> struct CoFree { void operator()(T* p) const { CoTaskMemFree(p); } };

struct Handle {
    HANDLE value=nullptr;
    ~Handle() { if (value) CloseHandle(value); }
    operator HANDLE() const { return value; }
};

Com<IMMDeviceEnumerator> enumerator() {
    IMMDeviceEnumerator* p=nullptr;
    check_hr(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
        __uuidof(IMMDeviceEnumerator),reinterpret_cast<void**>(&p)),"Enumerate WASAPI devices");
    return Com<IMMDeviceEnumerator>(p);
}

std::wstring lowercase(std::wstring s) {
    for (auto& ch:s) ch=static_cast<wchar_t>(std::towlower(ch));
    return s;
}
std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const auto length=static_cast<int>(text.size());
    const int size=WideCharToMultiByte(CP_UTF8,0,text.data(),length,nullptr,0,nullptr,nullptr);
    if (size<=0) throw std::runtime_error("Convert endpoint name to UTF-8");
    std::string result(size,'\0');
    WideCharToMultiByte(CP_UTF8,0,text.data(),length,result.data(),size,nullptr,nullptr);
    return result;
}
std::wstring device_name(IMMDevice& device) {
    IPropertyStore* raw=nullptr;
    check_hr(device.OpenPropertyStore(STGM_READ,&raw),"Open device properties");
    Com<IPropertyStore> props(raw);
    PROPVARIANT var{};
    check_hr(props->GetValue(PKEY_Device_FriendlyName,&var),"Read device name");
    const std::wstring name=(var.vt==VT_LPWSTR && var.pwszVal)?var.pwszVal:L"";
    PropVariantClear(&var);
    return name;
}
std::wstring device_id(IMMDevice& device) {
    wchar_t* raw=nullptr;
    check_hr(device.GetId(&raw),"Read endpoint ID");
    return std::unique_ptr<wchar_t,CoFree<wchar_t>>(raw).get();
}
Com<IMMDeviceCollection> render_devices(IMMDeviceEnumerator& e) {
    IMMDeviceCollection* raw=nullptr;
    check_hr(e.EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&raw),"List active WASAPI render devices");
    return Com<IMMDeviceCollection>(raw);
}
Com<IMMDeviceCollection> capture_devices(IMMDeviceEnumerator& e) {
    IMMDeviceCollection* raw=nullptr;
    check_hr(e.EnumAudioEndpoints(eCapture,DEVICE_STATE_ACTIVE,&raw),"List active WASAPI capture devices");
    return Com<IMMDeviceCollection>(raw);
}
Com<IMMDevice> device_at(IMMDeviceCollection& c,unsigned i) {
    IMMDevice* raw=nullptr;
    check_hr(c.Item(i,&raw),"Read WASAPI device");
    return Com<IMMDevice>(raw);
}
Com<IMMDevice> find_in_collection(IMMDeviceCollection& collection,const std::wstring& requested,bool& duplicate) {
    unsigned count=0;
    check_hr(collection.GetCount(&count),"Count WASAPI endpoints");
    const auto match=lowercase(requested);
    Com<IMMDevice> found;
    duplicate=false;
    for (unsigned i=0;i<count;++i) {
        auto device=device_at(collection,i);
        if (lowercase(device_id(*device))==match) return device;
        if (!match.empty() && lowercase(device_name(*device)).find(match)!=std::wstring::npos) {
            if (found) duplicate=true;
            found=std::move(device);
        }
    }
    return found;
}
Com<IMMDevice> find_endpoint(const std::wstring& requested) {
    auto e=enumerator();
    if (requested==L"default") {
        IMMDevice* raw=nullptr;
        check_hr(e->GetDefaultAudioEndpoint(eRender,eMultimedia,&raw),"Get default playback endpoint");
        return Com<IMMDevice>(raw);
    }
    auto collection=render_devices(*e);
    bool duplicate=false;
    auto found=find_in_collection(*collection,requested,duplicate);
    if (!found || duplicate) throw std::runtime_error("WASAPI endpoint not found or ambiguous. Use --list.");
    return found;
}
Com<IMMDevice> find_capture_endpoint(const std::wstring& requested,bool& out_is_loopback) {
    auto e=enumerator();
    if (requested.empty() || requested==L"default") {
        out_is_loopback=true;
        IMMDevice* raw=nullptr;
        check_hr(e->GetDefaultAudioEndpoint(eRender,eMultimedia,&raw),"Get default loopback endpoint");
        return Com<IMMDevice>(raw);
    }
    if (requested==L"default-capture") {
        out_is_loopback=false;
        IMMDevice* raw=nullptr;
        check_hr(e->GetDefaultAudioEndpoint(eCapture,eMultimedia,&raw),"Get default capture endpoint");
        return Com<IMMDevice>(raw);
    }
    bool dup_r=false;
    auto rcol=render_devices(*e);
    if (auto found=find_in_collection(*rcol,requested,dup_r); found && !dup_r) {
        out_is_loopback=true;
        return found;
    }
    bool dup_c=false;
    auto ccol=capture_devices(*e);
    if (auto found=find_in_collection(*ccol,requested,dup_c); found && !dup_c) {
        out_is_loopback=false;
        return found;
    }
    throw std::runtime_error("WASAPI input/loopback endpoint not found or ambiguous. Use --list.");
}
Com<IAudioClient> activate(IMMDevice& d) {
    IAudioClient* raw=nullptr;
    check_hr(d.Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
        reinterpret_cast<void**>(&raw)),"Activate WASAPI audio client");
    return Com<IAudioClient>(raw);
}
template<class T> Com<T> service(IAudioClient& client) {
    T* raw=nullptr;
    check_hr(client.GetService(__uuidof(T),reinterpret_cast<void**>(&raw)),"Get WASAPI service");
    return Com<T>(raw);
}

WAVEFORMATEXTENSIBLE pcm_format(unsigned rate,unsigned container_bits,unsigned valid_bits) {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels=2;
    f.Format.nSamplesPerSec=rate;
    f.Format.wBitsPerSample=static_cast<WORD>(container_bits);
    f.Format.nBlockAlign=static_cast<WORD>(container_bits/4);
    f.Format.nAvgBytesPerSec=f.Format.nBlockAlign*rate;
    f.Format.cbSize=22;
    f.Samples.wValidBitsPerSample=static_cast<WORD>(valid_bits);
    f.dwChannelMask=SPEAKER_FRONT_LEFT|SPEAKER_FRONT_RIGHT;
    f.SubFormat=KSDATAFORMAT_SUBTYPE_PCM;
    return f;
}

WAVEFORMATEXTENSIBLE dop_format(unsigned rate,unsigned bits) {
    return pcm_format(rate,bits,24);
}

class DopOutput final : public AudioOut {
public:
    DopOutput(std::wstring endpoint,unsigned rate,DsdQueue& queue)
        : endpoint_(std::move(endpoint)),rate_(rate),queue_(queue) {
        stop_.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        play_.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        event_.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!stop_ || !play_ || !event_) throw std::runtime_error("Create WASAPI events");
        auto ready=ready_.get_future();
        thread_=std::thread([this]{ run(); });
        try { ready.get(); }
        catch (...) { thread_.join(); throw; }
    }
    ~DopOutput() override {
        SetEvent(stop_);
        if (thread_.joinable()) thread_.join();
    }
    void start() override {
        auto result=started_.get_future();
        SetEvent(play_);
        result.get();
    }
    bool failed() const override { return failure_.load(); }
    uint64_t underruns() const override { return gaps_.load(); }
    size_t chunk() const override { return 2*frames_; }
private:
    std::wstring endpoint_;
    unsigned rate_;
    DsdQueue& queue_;
    Handle stop_,play_,event_;
    std::thread thread_;
    std::promise<void> ready_,started_;
    UINT32 frames_=0;
    std::vector<BytePair> bytes_;
    bool marker_=false;
    std::atomic<bool> failure_=false;
    std::atomic<uint64_t> gaps_=0;

    void fill(IAudioRenderClient& render,unsigned sample_bytes,bool play_data) {
        BYTE* destination=nullptr;
        check_hr(render.GetBuffer(frames_,&destination),"Get WASAPI DoP buffer");
        const size_t n=play_data?queue_.take(bytes_,true):0;
        std::fill(bytes_.begin()+n,bytes_.end(),BytePair{0x96,0x96});
        if (play_data && n<bytes_.size()) ++gaps_;
        pack_dop(bytes_,destination,sample_bytes,marker_);
        check_hr(render.ReleaseBuffer(frames_,0),"Submit WASAPI DoP buffer");
    }

    void run() {
        bool prepared=false,started=false;
        const auto initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        DWORD task=0;
        const HANDLE mmcss=AvSetMmThreadCharacteristicsW(L"Pro Audio",&task);
        try {
            check_hr(initialized,"Initialize WASAPI COM");
            auto device=find_endpoint(endpoint_);
            auto client=activate(*device);
            if (rate_%16) throw std::runtime_error("Invalid DoP carrier");
            const auto pcm=rate_/16;
            auto wave=dop_format(pcm,32);
            if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,&wave.Format,nullptr)!=S_OK) {
                wave=dop_format(pcm,24);
                if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,&wave.Format,nullptr)!=S_OK)
                    throw std::runtime_error("Endpoint does not expose the exact 24-bit DoP carrier in exclusive mode");
            }
            constexpr DWORD flag=AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
            REFERENCE_TIME normal=0,minimum=0;
            check_hr(client->GetDevicePeriod(&normal,&minimum),"Read WASAPI period");
            REFERENCE_TIME period=std::max<REFERENCE_TIME>(normal,200000);
            auto hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,flag,period,period,&wave.Format,nullptr);
            if (hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
                UINT32 aligned=0;
                check_hr(client->GetBufferSize(&aligned),"Read aligned WASAPI period");
                client=activate(*device);
                period=(10000000ll*aligned+pcm/2)/pcm;
                hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,flag,period,period,&wave.Format,nullptr);
            }
            check_hr(hr,"Initialize exclusive event-driven DoP");
            check_hr(client->SetEventHandle(event_),"Set WASAPI render event");
            check_hr(client->GetBufferSize(&frames_),"Get WASAPI DoP buffer size");
            if (!frames_ || frames_>pcm) throw std::runtime_error("Unexpected WASAPI render buffer size");
            bytes_.resize(2*frames_);
            const unsigned sample_bytes=wave.Format.wBitsPerSample/8;
            auto render=service<IAudioRenderClient>(*client);
            std::cout<<"WASAPI exclusive DoP: "<<pcm<<" Hz, "<<sample_bytes*8<<"-bit container\n";
            ready_.set_value();
            prepared=true;
            const HANDLE gate[]={stop_,play_};
            if (WaitForMultipleObjects(2,gate,FALSE,INFINITE)==WAIT_OBJECT_0+1) {
                fill(*render,sample_bytes,false);
                check_hr(client->Start(),"Start exclusive DoP");
                started_.set_value();
                started=true;
                const HANDLE handles[]={stop_,event_};
                for (;;) {
                    const auto event=WaitForMultipleObjects(2,handles,FALSE,2000);
                    if (event==WAIT_OBJECT_0) break;
                    if (event!=WAIT_OBJECT_0+1) throw std::runtime_error("WASAPI output event timed out");
                    fill(*render,sample_bytes,true);
                }
                client->Stop();
            }
        } catch (...) {
            if (!prepared) ready_.set_exception(std::current_exception());
            else if (!started) started_.set_exception(std::current_exception());
            else failure_=true;
        }
        if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
        if (SUCCEEDED(initialized)) CoUninitialize();
    }
};

class WasapiPcmOutput final : public AudioOut {
public:
    WasapiPcmOutput(std::wstring endpoint,unsigned rate,unsigned bits,PcmQueue& queue)
        : endpoint_(std::move(endpoint)),rate_(rate),bits_(bits),queue_(queue) {
        stop_.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        play_.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        event_.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!stop_ || !play_ || !event_) throw std::runtime_error("Create WASAPI events");
        auto ready=ready_.get_future();
        thread_=std::thread([this]{ run(); });
        try { ready.get(); }
        catch (...) { thread_.join(); throw; }
    }
    ~WasapiPcmOutput() override {
        SetEvent(stop_);
        if (thread_.joinable()) thread_.join();
    }
    void start() override {
        auto result=started_.get_future();
        SetEvent(play_);
        result.get();
    }
    bool failed() const override { return failure_.load(); }
    uint64_t underruns() const override { return gaps_.load(); }
    size_t chunk() const override { return frames_; }
private:
    std::wstring endpoint_;
    unsigned rate_,bits_;
    PcmQueue& queue_;
    Handle stop_,play_,event_;
    std::thread thread_;
    std::promise<void> ready_,started_;
    UINT32 frames_=0;
    std::vector<PcmFrame32> scratch_;
    std::atomic<bool> failure_=false;
    std::atomic<uint64_t> gaps_=0;

    void fill(IAudioRenderClient& render,unsigned sample_bytes,bool play_data) {
        BYTE* destination=nullptr;
        check_hr(render.GetBuffer(frames_,&destination),"Get WASAPI PCM buffer");
        const size_t n=play_data?queue_.take(scratch_):0;
        if (play_data && n<scratch_.size()) ++gaps_;
        if (sample_bytes==4) {
            auto* out=reinterpret_cast<int32_t*>(destination);
            for (size_t i=0;i<n;++i) {
                out[2*i]=scratch_[i].l;
                out[2*i+1]=scratch_[i].r;
            }
            std::memset(out+2*n,0,(scratch_.size()-n)*8);
        } else {
            auto* out=destination;
            for (size_t i=0;i<n;++i) {
                for (int32_t s : {scratch_[i].l,scratch_[i].r}) {
                    const uint32_t v=static_cast<uint32_t>(s)>>8;
                    *out++=static_cast<BYTE>(v&0xffu);
                    *out++=static_cast<BYTE>((v>>8)&0xffu);
                    *out++=static_cast<BYTE>((v>>16)&0xffu);
                }
            }
            std::memset(out,0,(scratch_.size()-n)*6);
        }
        check_hr(render.ReleaseBuffer(frames_,0),"Submit WASAPI PCM buffer");
    }

    void run() {
        bool prepared=false,started=false;
        const auto initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        DWORD task=0;
        const HANDLE mmcss=AvSetMmThreadCharacteristicsW(L"Pro Audio",&task);
        try {
            check_hr(initialized,"Initialize WASAPI COM");
            auto device=find_endpoint(endpoint_);
            auto client=activate(*device);
            const std::array<std::pair<unsigned,unsigned>,3> candidates=bits_==32
                ? std::array<std::pair<unsigned,unsigned>,3>{{{32,32},{32,24},{24,24}}}
                : std::array<std::pair<unsigned,unsigned>,3>{{{32,24},{24,24},{32,32}}};
            WAVEFORMATEXTENSIBLE wave{};
            bool supported=false;
            for (const auto [container,valid] : candidates) {
                wave=pcm_format(rate_,container,valid);
                if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,&wave.Format,nullptr)==S_OK) {
                    supported=true;
                    break;
                }
            }
            if (!supported)
                throw std::runtime_error("Endpoint does not expose requested 24/32-bit PCM rate in exclusive mode");
            constexpr DWORD flag=AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
            REFERENCE_TIME normal=0,minimum=0;
            check_hr(client->GetDevicePeriod(&normal,&minimum),"Read WASAPI period");
            REFERENCE_TIME period=std::max<REFERENCE_TIME>(normal,200000);
            auto hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,flag,period,period,&wave.Format,nullptr);
            if (hr==AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
                UINT32 aligned=0;
                check_hr(client->GetBufferSize(&aligned),"Read aligned WASAPI period");
                client=activate(*device);
                period=(10000000ll*aligned+rate_/2)/rate_;
                hr=client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,flag,period,period,&wave.Format,nullptr);
            }
            check_hr(hr,"Initialize exclusive event-driven PCM");
            check_hr(client->SetEventHandle(event_),"Set WASAPI render event");
            check_hr(client->GetBufferSize(&frames_),"Get WASAPI PCM buffer size");
            if (!frames_ || frames_>rate_) throw std::runtime_error("Unexpected WASAPI render buffer size");
            scratch_.resize(frames_);
            const unsigned sample_bytes=wave.Format.wBitsPerSample/8;
            auto render=service<IAudioRenderClient>(*client);
            std::cout<<"WASAPI exclusive PCM: "<<rate_<<" Hz, "<<wave.Samples.wValidBitsPerSample
                     <<"-bit in "<<sample_bytes*8<<"-bit container\n";
            ready_.set_value();
            prepared=true;
            const HANDLE gate[]={stop_,play_};
            if (WaitForMultipleObjects(2,gate,FALSE,INFINITE)==WAIT_OBJECT_0+1) {
                fill(*render,sample_bytes,false);
                check_hr(client->Start(),"Start exclusive PCM");
                started_.set_value();
                started=true;
                const HANDLE handles[]={stop_,event_};
                for (;;) {
                    const auto event=WaitForMultipleObjects(2,handles,FALSE,2000);
                    if (event==WAIT_OBJECT_0) break;
                    if (event!=WAIT_OBJECT_0+1) throw std::runtime_error("WASAPI output event timed out");
                    fill(*render,sample_bytes,true);
                }
                client->Stop();
            }
        } catch (...) {
            if (!prepared) ready_.set_exception(std::current_exception());
            else if (!started) started_.set_exception(std::current_exception());
            else failure_=true;
        }
        if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
        if (SUCCEEDED(initialized)) CoUninitialize();
    }
};

class Activator final : public IActivateAudioInterfaceCompletionHandler {
public:
    Activator() { event_.value=CreateEventW(nullptr,TRUE,FALSE,nullptr); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid!=IID_IUnknown && iid!=__uuidof(IActivateAudioInterfaceCompletionHandler)
            && iid!=__uuidof(IAgileObject)) return E_NOINTERFACE;
        *out=static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto refs=--refs_;
        if (!refs) delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
        IUnknown* unknown=nullptr;
        HRESULT status=E_FAIL;
        result_=op->GetActivateResult(&status,&unknown);
        if (SUCCEEDED(result_)) result_=status;
        Com<IUnknown> object(unknown);
        if (SUCCEEDED(result_) && object)
            result_=object->QueryInterface(__uuidof(IAudioClient),reinterpret_cast<void**>(&client_));
        SetEvent(event_);
        return S_OK;
    }
    HANDLE event() const { return event_; }
    Com<IAudioClient> finish() {
        check_hr(result_,"Activate process loopback");
        return Com<IAudioClient>(std::exchange(client_,nullptr));
    }
private:
    ~Activator() { if (client_) client_->Release(); }
    Handle event_;
    HRESULT result_=E_FAIL;
    IAudioClient* client_=nullptr;
    std::atomic<ULONG> refs_=1;
};

Com<IAudioClient> activate_process(unsigned pid) {
    // Public AUDIOCLIENT_ACTIVATION_PARAMS layout; some MinGW SDKs omit the header.
    struct ProcessActivation { DWORD activation_type,target_process,mode; };
    ProcessActivation params{1,pid,0};
    PROPVARIANT blob{};
    blob.vt=VT_BLOB;
    blob.blob.cbSize=sizeof(params);
    blob.blob.pBlobData=reinterpret_cast<BYTE*>(&params);
    Com<Activator> completion(new Activator);
    if (!completion->event()) throw std::runtime_error("Create activation event");
    IActivateAudioInterfaceAsyncOperation* raw=nullptr;
    check_hr(ActivateAudioInterfaceAsync(L"VAD\\Process_Loopback",__uuidof(IAudioClient),&blob,
        completion.get(),&raw),"Request process loopback");
    Com<IActivateAudioInterfaceAsyncOperation> operation(raw);
    if (WaitForSingleObject(completion->event(),5000)!=WAIT_OBJECT_0)
        throw std::runtime_error("WASAPI process activation timed out");
    return completion->finish();
}
}

struct Capture::Impl {
    explicit Impl(const std::wstring& endpoint,unsigned pid) {
        bool is_loopback=true;
        if (pid) {
            client=activate_process(pid);
            format.wFormatTag=WAVE_FORMAT_PCM;
            format.nChannels=2;
            format.nSamplesPerSec=44100;
            format.wBitsPerSample=16;
            format.nBlockAlign=4;
            format.nAvgBytesPerSec=176400;
        } else {
            auto device=find_capture_endpoint(endpoint,is_loopback);
            client=activate(*device);
            WAVEFORMATEX* raw=nullptr;
            check_hr(client->GetMixFormat(&raw),"Read WASAPI input mix format");
            mix.reset(raw);
            format=*mix;
        }

        if ((format.nChannels!=1 && format.nChannels!=2) || !supported_pcm(format.nSamplesPerSec))
            throw std::runtime_error("WASAPI input requires a mono/stereo mix format at 32–192 kHz");
        floating=format.wFormatTag==WAVE_FORMAT_IEEE_FLOAT;
        bool pcm=format.wFormatTag==WAVE_FORMAT_PCM;
        if (format.wFormatTag==WAVE_FORMAT_EXTENSIBLE && format.cbSize>=22 && mix) {
            const auto* extensible=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix.get());
            floating=extensible->SubFormat==KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
            pcm=extensible->SubFormat==KSDATAFORMAT_SUBTYPE_PCM;
        }
        if ((floating && format.wBitsPerSample!=32)
            || (!floating && (!pcm || (format.wBitsPerSample!=16 && format.wBitsPerSample!=24 && format.wBitsPerSample!=32))))
            throw std::runtime_error("Unsupported WASAPI PCM input format");
        const DWORD flags=(is_loopback?AUDCLNT_STREAMFLAGS_LOOPBACK:0u)|AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        check_hr(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,0,0,mix?mix.get():&format,nullptr),
            is_loopback?"Initialize WASAPI loopback":"Initialize WASAPI capture");
        event.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!event) throw std::runtime_error("Create WASAPI capture event");
        check_hr(client->SetEventHandle(event),"Set WASAPI capture event");
        capture=service<IAudioCaptureClient>(*client);
        check_hr(client->Start(),is_loopback?"Start WASAPI loopback":"Start WASAPI capture");
    }
    ~Impl() { client->Stop(); }

    double sample(const uint8_t* src) const {
        if (floating) {
            float v=0;
            std::memcpy(&v,src,4);
            return v;
        }
        if (format.wBitsPerSample==16) {
            int16_t v=0;
            std::memcpy(&v,src,2);
            return v/32768.;
        }
        if (format.wBitsPerSample==24) {
            const uint32_t bits=(uint32_t(src[0])<<8)|(uint32_t(src[1])<<16)|(uint32_t(src[2])<<24);
            return static_cast<int32_t>(bits)/2147483648.;
        }
        int32_t v=0;
        std::memcpy(&v,src,4);
        return v/2147483648.;
    }

    void poll(std::vector<Frame>& pending) {
        for (unsigned packet=0;packet<32;++packet) {
            UINT32 count=0;
            check_hr(capture->GetNextPacketSize(&count),"Read WASAPI capture packet size");
            if (!count) return;
            pending.reserve(pending.size()+count);
            BYTE* data=nullptr;
            DWORD flags=0;
            check_hr(capture->GetBuffer(&data,&count,&flags,nullptr,nullptr),"Read WASAPI samples");
            const bool silent=(flags&AUDCLNT_BUFFERFLAGS_SILENT) || !data;
            const unsigned bytes=format.wBitsPerSample/8;
            for (unsigned i=0;i<count;++i) {
                const auto at=silent?nullptr:data+i*format.nBlockAlign;
                if (silent) pending.push_back(Frame{});
                else if (format.nChannels==1) {
                    const double s=sample(at);
                    pending.push_back(Frame{s,s});
                } else {
                    pending.push_back(Frame{sample(at),sample(at+bytes)});
                }
            }
            check_hr(capture->ReleaseBuffer(count),"Release WASAPI capture packet");
        }
    }

    Handle event;
    Com<IAudioClient> client;
    Com<IAudioCaptureClient> capture;
    std::unique_ptr<WAVEFORMATEX,CoFree<WAVEFORMATEX>> mix;
    WAVEFORMATEX format{};
    bool floating=false;
};

Capture::Capture(const std::wstring& endpoint,unsigned pid):impl_(std::make_unique<Impl>(endpoint,pid)) {}
Capture::~Capture()=default;
unsigned Capture::rate() const { return impl_->format.nSamplesPerSec; }
void Capture::poll(std::vector<Frame>& pending) { impl_->poll(pending); }

std::unique_ptr<AudioOut> open_dop(const std::wstring& endpoint,unsigned rate,DsdQueue& queue) {
    return std::make_unique<DopOutput>(endpoint,rate,queue);
}

std::unique_ptr<AudioOut> open_wasapi_pcm(const std::wstring& endpoint,unsigned rate,unsigned bits,PcmQueue& queue) {
    return std::make_unique<WasapiPcmOutput>(endpoint,rate,bits,queue);
}

bool same_endpoint(const std::wstring& first,const std::wstring& second) {
    try {
        bool is_lb=true;
        auto a=find_capture_endpoint(first,is_lb);
        if (!is_lb) return false;
        auto b=find_endpoint(second);
        return device_id(*a)==device_id(*b);
    } catch (...) {
        return false;
    }
}

bool wasapi_available(const std::wstring& endpoint) {
    try {
        auto dev=find_endpoint(endpoint);
        return dev!=nullptr;
    } catch (...) {
        return false;
    }
}

void list_devices(bool machine_readable) {
    HKEY key=nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\ASIO",0,KEY_ENUMERATE_SUB_KEYS,&key)==ERROR_SUCCESS) {
        if (!machine_readable) std::cout<<"ASIO drivers:\n";
        for (DWORD index=0;;++index) {
            wchar_t name[256]{};
            DWORD length=256;
            if (RegEnumKeyExW(key,index,name,&length,nullptr,nullptr,nullptr,nullptr)!=ERROR_SUCCESS) break;
            if (machine_readable) std::cout<<"ASIO\t"<<utf8(name)<<"\n";
            else std::cout<<"  "<<utf8(name)<<"\n";
        }
        RegCloseKey(key);
    }
    auto e=enumerator();
    auto devices=render_devices(*e);
    unsigned count=0;
    check_hr(devices->GetCount(&count),"Count WASAPI render endpoints");
    if (!machine_readable) std::cout<<"WASAPI playback endpoints:\n";
    for (unsigned i=0;i<count;++i) {
        auto device=device_at(*devices,i);
        auto name=utf8(device_name(*device));
        if (machine_readable) {
            for (auto& c:name) if (c=='\t' || c=='\n' || c=='\r') c=' ';
            std::cout<<"WASAPI\t"<<utf8(device_id(*device))<<"\t"<<name<<"\n";
        } else {
            std::cout<<"  "<<name<<"\n    "<<utf8(device_id(*device))<<"\n";
        }
    }
    try {
        auto cap_devices=capture_devices(*e);
        unsigned cap_count=0;
        check_hr(cap_devices->GetCount(&cap_count),"Count WASAPI capture endpoints");
        if (!machine_readable && cap_count>0) std::cout<<"WASAPI capture endpoints:\n";
        for (unsigned i=0;i<cap_count;++i) {
            auto device=device_at(*cap_devices,i);
            auto name=utf8(device_name(*device));
            if (machine_readable) {
                for (auto& c:name) if (c=='\t' || c=='\n' || c=='\r') c=' ';
                std::cout<<"WASAPI_IN\t"<<utf8(device_id(*device))<<"\t"<<name<<"\n";
            } else {
                std::cout<<"  "<<name<<"\n    "<<utf8(device_id(*device))<<"\n";
            }
        }
    } catch (...) {}
}
}
