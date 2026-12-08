#include "audio.hpp"
#include "asio_abi.hpp"
#include "fft_fir.hpp"
#include "modulation.hpp"
#include "nonuniform_fir.hpp"
#include "pre_dsp.hpp"
#include "profiles.hpp"
#include "safe_headroom.hpp"
#include "trellis.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace dsd {
namespace {
using namespace std::chrono_literals;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::vector<BytePair> convert(const DspOptions& settings,std::span<const Frame> pcm,
                             size_t block,uint64_t* resets=nullptr) {
    Converter engine(settings);
    std::vector<BytePair> bytes;
    for (size_t pos=0;pos<pcm.size();pos+=block) {
        const auto output=engine.process(pcm.subspan(pos,std::min(block,pcm.size()-pos)));
        bytes.insert(bytes.end(),output.begin(),output.end());
    }
    const auto tail=engine.finish();
    bytes.insert(bytes.end(),tail.begin(),tail.end());
    if (resets) *resets=engine.resets();
    return bytes;
}

ASIOBufferInfo asio_buffers[2]{};
constexpr int32_t left_value=0x12345600,right_value=-0x23456700;
unsigned asio_frames=128;
std::atomic<unsigned> switches=0;
std::atomic<unsigned> last_rate=0;

void buffer_switch(long half,ASIOBool) {
    std::fill_n(static_cast<int32_t*>(asio_buffers[0].buffers[half]),asio_frames,left_value);
    std::fill_n(static_cast<int32_t*>(asio_buffers[1].buffers[half]),asio_frames,right_value);
    ++switches;
}
ASIOTime* buffer_switch_timed(ASIOTime* t,long half,ASIOBool direct) {
    last_rate=static_cast<unsigned>(t->timeInfo.sampleRate);
    buffer_switch(half,direct);
    return t;
}
long message(long selector,long,void*,double*) { return selector==kAsioSupportsTimeInfo; }
void sample_rate_changed(ASIOSampleRate) {}

struct Dll {
    HMODULE handle=nullptr;
    ~Dll() { if (handle) FreeLibrary(handle); }
};
template<class T> struct ComRelease { void operator()(T* obj) const { obj->Release(); } };

void check_asio(const std::filesystem::path& directory) {
    Mapping mapping;
    mapping.create();
    Dll dll{LoadLibraryW((directory/L"AurallisCoreDriver.dll").c_str())};
    require(dll.handle!=nullptr,"Self-test: load virtual ASIO DLL");
    using GetClass=HRESULT (WINAPI*)(REFCLSID,REFIID,void**);
    const auto entry=reinterpret_cast<GetClass>(GetProcAddress(dll.handle,"DllGetClassObject"));
    require(entry!=nullptr,"Self-test: virtual ASIO factory export");
    IClassFactory* factory_raw=nullptr;
    check_hr(entry(asio_guid,IID_IClassFactory,reinterpret_cast<void**>(&factory_raw)),"Get virtual ASIO factory");
    std::unique_ptr<IClassFactory,ComRelease<IClassFactory>> factory(factory_raw);
    IASIO* driver_raw=nullptr;
    check_hr(factory->CreateInstance(nullptr,asio_guid,reinterpret_cast<void**>(&driver_raw)),"Create virtual ASIO instance");
    std::unique_ptr<IASIO,ComRelease<IASIO>> driver(driver_raw);
    require(driver->init(nullptr)==ASIOTrue,"Self-test: ASIO init");
    require(driver->canSampleRate(192000)==ASE_OK && driver->canSampleRate(384000)!=ASE_OK,
            "Self-test: validate Qobuz rate range");
    asio_buffers[0].channelNum=0;
    asio_buffers[1].channelNum=1;
    ASIOCallbacks callbacks{buffer_switch,sample_rate_changed,message,buffer_switch_timed};
    require(driver->createBuffers(asio_buffers,2,asio_frames,&callbacks)==ASE_OK,"Self-test: ASIO buffers");
    require(driver->start()==ASE_OK,"Self-test: start virtual ASIO");
    const auto wait_until=[](auto condition) {
        for (int retry=0;retry<250;++retry) {
            if (condition()) return true;
            std::this_thread::sleep_for(2ms);
        }
        return false;
    };
    require(wait_until([]{return switches>=2;}),"Self-test: ASIO audio callback timeout");
    require(driver->setSampleRate(192000)==ASE_OK,"Self-test: set ASIO PCM rate");
    require(wait_until([]{return last_rate==192000;}),"Self-test: ASIO rate change timeout");
    require(driver->stop()==ASE_OK,"Self-test: stop virtual ASIO");
    bool found_44100=false,found_192000=false;
    while (const auto* pcm=mapping.get()->front()) {
        require(pcm->length==asio_frames,"Self-test: ASIO PCM block length");
        if (pcm->pcm[0].l!=0 || pcm->pcm[0].r!=0) {
            for (const auto& f:std::span(pcm->pcm).first(asio_frames))
                require(f.l==left_value/2147483648. && f.r==right_value/2147483648.,
                        "Self-test: 24-bit PCM lost in ASIO transfer");
            found_44100|=pcm->rate==44100;
            found_192000|=pcm->rate==192000;
        }
        const auto queued=mapping.get()->queued_frames();
        mapping.get()->pop();
        require(mapping.get()->queued_frames()+asio_frames==queued,"Self-test: ASIO PCM backlog count");
    }
    require(found_44100 && found_192000,"Self-test: shared ASIO stream lost a rate");
    require(driver->disposeBuffers()==ASE_OK,"Self-test: dispose ASIO buffers");
    asio_frames=1024;
    switches=0;
    require(driver->createBuffers(asio_buffers,2,asio_frames,&callbacks)==ASE_OK &&
            driver->start()==ASE_OK,"Self-test: start ASIO with 1024 frames");
    require(wait_until([]{return switches>=2;}),"Self-test: 1024-frame ASIO callback timeout");
    require(driver->stop()==ASE_OK && driver->disposeBuffers()==ASE_OK,"Self-test: stop 1024-frame ASIO");
    require(mapping.get()->queued_frames()>=asio_frames,"Self-test: missing 1024-frame ASIO backlog");
    while (const auto* pcm=mapping.get()->front()) {
        const auto queued=mapping.get()->queued_frames();
        require(pcm->length==asio_frames,"Self-test: 1024-frame ASIO packet had the wrong size");
        mapping.get()->pop();
        require(mapping.get()->queued_frames()+asio_frames==queued,"Self-test: 1024-frame ASIO backlog count");
    }
    require(!mapping.get()->queued_frames(),"Self-test: ASIO PCM backlog not empty");
    asio_frames=128;
}

void check_dop() {
    constexpr std::array<BytePair,4> dsd={{{0x01,0x02},{0x80,0x40},{0x07,0x08},{0x03,0x10}}};
    constexpr std::array<uint8_t,16> expected={0,1,128,5,0,2,64,5,0,192,224,250,0,8,16,250};
    std::array<uint8_t,16> out{};
    bool marker=false;
    pack_dop(std::span(dsd).first(2),out.data(),4,marker);
    pack_dop(std::span(dsd).last(2),out.data()+8,4,marker);
    require(out==expected && !marker,"Self-test: DoP 32-bit marker, channel or payload order");
    std::array<uint8_t,12> packed{};
    pack_dop(dsd,packed.data(),3,marker);
    constexpr std::array<uint8_t,12> expected24={1,128,5,2,64,5,192,224,250,8,16,250};
    require(packed==expected24,"Self-test: DoP 24-bit bytes");
}

void check_queue() {
    DsdQueue q(4);
    constexpr std::array<BytePair,3> input={{{1,2},{3,4},{5,6}}};
    std::array<BytePair,4> out{};
    q.push(input);
    require(q.take(std::span(out).first(2))==2,"Self-test: DSD ring dequeue");
    q.push(input);
    require(q.take(out)==4 && out[0].l==5 && out[1].l==1 && out[3].r==6 && q.available()==0,
            "Self-test: DSD ring wrap");
}

void check_dsp() {
    constexpr unsigned pcm_rate=48000,frames=4800;
    std::array<Frame,frames> input{};
    for (unsigned i=0;i<frames;++i)
        input[i]={.5*std::sin(i*2*std::numbers::pi*1000/pcm_rate),0};
    for (const bool long_filter:{false,true}) {
        for (const auto phase:{Phase::linear,Phase::intermediate,Phase::minimum}) {
            const DspOptions s{pcm_rate,44100,64,{long_filter,phase}};
            uint64_t resets=0;
            const auto reference=convert(s,input,1024,&resets);
            const auto stream=convert(s,input,177);
            require(reference.size()==35280 && stream.size()==reference.size() && !resets,
                    "Self-test: 48 kHz conversion length or stability");
            require(std::memcmp(reference.data(),stream.data(),reference.size()*sizeof(BytePair))==0,
                    "Self-test: DSD changed at PCM block boundaries");
            double i=0,q=0,dc=0;
            size_t n=0;
            for(size_t byte=7056;byte<reference.size()-7056;++byte) {
                for(unsigned bit=0;bit<8;++bit) {
                    const double t=(8*byte+bit)/2822400.;
                    const double level=(reference[byte].l&(1<<bit))?1:-1;
                    i+=level*std::sin(2*std::numbers::pi*1000*t);
                    q+=level*std::cos(2*std::numbers::pi*1000*t);
                    dc+=(reference[byte].r&(1<<bit))?1:-1;
                    ++n;
                }
            }
            const double expected=.5*s.noise.drive*std::pow(10.,s.volume_db/20.);
            require(std::abs(2*std::hypot(i,q)/n-expected)<.002 && std::abs(dc/n)<.0001,
                    "Self-test: recovered tone or silent channel failed");
        }
    }
    std::array<Frame,4096> stress{};
    for (unsigned i=0;i<stress.size();++i) {
        const double x=i<1024?(i%2?1:-1):i<2048?1:i<3072?-1:0;
        stress[i]={x,i%255==0?1.:0.};
    }
    for (const auto [base,multiplier]:{std::pair{44100u,256u},std::pair{48000u,256u},std::pair{44100u,512u}}) {
        uint64_t resets=0;
        const auto out=convert({pcm_rate,base,multiplier,{true,Phase::linear}},stress,512,&resets);
        require(out.size()==uint64_t(stress.size())*base*multiplier/(8*pcm_rate) && !resets,
                "Self-test: requested DSD format length or stress stability");
    }
}

void check_long_fir() {
    for (auto taps : {65537u,4194305u}) {
        PartitionedFir engine(44100,taps,21);
        const auto prototype=long_kernel(taps,16,21);
        require(prototype.size()==taps && engine.taps()==taps,"Self-test: incorrect long FIR support");
        const size_t center=taps/2;
        size_t produced=0;
        double max_error=0;
        std::array<Frame,509> block{};
        block[0].l=1;
        block[17].r=-.25;
        for (size_t k=0;produced<73728;++k) {
            const auto samples=engine.run(block);
            if (k==0) block.fill({});
            for (const auto& frame:samples) {
                const auto left=center+produced;
                const auto right=left-17*16;
                const double want_left=left<taps?prototype[left]:0;
                const double want_right=right<taps?-.25*prototype[right]:0;
                max_error=std::max({max_error,std::abs(frame.l-want_left),std::abs(frame.r-want_right)});
                ++produced;
            }
        }
        require(max_error<2e-13,"Self-test: long FIR overlap, compensation or stereo isolation");
        const auto restart_at=std::chrono::steady_clock::now();
        const PartitionedFir restarted(44100,taps,21);
        const auto restart_time=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-restart_at).count();
        require(restarted.cached_coefficients(),"Self-test: repeat FIR regenerated coefficient spectra");
        std::cout<<"FIR "<<taps<<" impulse vs coefficients: max error "<<max_error
                 <<", cached initialization "<<restart_time<<" ms\n";
    }
}

void check_nonuniform_fir_and_limiter() {
    constexpr unsigned stride=2, anchor=384;
    const std::array<std::pair<size_t,double>,8> taps={{{0,.2},{1,.3},{4095,-.02},{4096,.1},
        {16383,.06},{16384,-.2},{65535,-.001},{65536,.007}}};
    std::vector<double> kernel(taps.back().first+1);
    for (const auto [i,h]:taps) kernel[i]=h;
    std::vector<Frame> pcm(36000);
    for (size_t i=0;i<pcm.size();++i)
        pcm[i]={std::sin(.13*i),.73*std::cos(.037*i)};
    NonuniformFir fir(kernel,stride,anchor,1024);
    size_t at=anchor;
    double worst=0;
    for (size_t start=0;start<pcm.size();start+=337) {
        for (const auto& sample:fir.run(std::span(pcm).subspan(start,std::min<size_t>(337,pcm.size()-start)))) {
            Frame want{};
            for (const auto [i,h]:taps) {
                if (at<i || (at-i)%stride) continue;
                const auto x=pcm[(at-i)/stride];
                want.l+=h*x.l;
                want.r+=h*x.r;
            }
            worst=std::max({worst,std::abs(want.l-sample.l),std::abs(want.r-sample.r)});
            ++at;
        }
    }
    require(at==pcm.size()*stride/1024*1024 && worst<2e-14,
            "Nonuniform FIR differs from direct convolution");
    std::cout<<"Nonuniform FIR: direct-convolution max error "<<worst<<"\n";
    {
        const NonuniformFir cold(4194305,16,27.,Band::standard,1024);
        const NonuniformFir alternate(65537,16,20.,Band::standard,1024);
    }
    std::array<double,5> restart_times{};
    for (auto& elapsed:restart_times) {
        const auto start=std::chrono::steady_clock::now();
        const NonuniformFir warm(4194305,16,27.,Band::standard,1024);
        elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        require(warm.cached_coefficients(),"Nonuniform FIR missed the prepared coefficient cache");
    }
    std::sort(restart_times.begin(),restart_times.end());
    std::cout<<"Nonuniform 4M: cached restart median "<<restart_times[2]<<" ms\n";
    DspOptions options{44100,44100,256,filter_from("aura-apod-minimax-Linear")};
    options.noise=modulator_from("sdm7-balanced");
    options.volume_db=0.;
    std::array<Frame,4096> stress{};
    for (unsigned i=1024;i<3072;++i)
        stress[i]={2.*std::sin(2*std::numbers::pi*997*i/44100),.33};
    Converter protected_signal(options);
    auto count=protected_signal.process(stress).size();
    count+=protected_signal.finish().size();
    require(count==stress.size()*32 && protected_signal.peak_gain_reduction_db()>5.2 &&
            !protected_signal.resets() && !protected_signal.overloads(),"Look-ahead peak protection failed");
    options.safe_headroom=false;
    Converter unprotected(options);
    unprotected.process(stress);
    unprotected.finish();
    require(unprotected.overloads()>0,"Peak protection stress did not exceed the modulator ceiling");
    std::cout<<"Peak protection: maximum attenuation "<<protected_signal.peak_gain_reduction_db()
             <<" dB, no clamps or resets\n";
    options.input_rate=48000;
    options.volume_db=-3.;
    for (auto& frame:stress) { frame.l*=.125; frame.r*=.125; }
    const auto bypassed=convert(options,stress,337);
    options.safe_headroom=true;
    const auto guarded=convert(options,stress,512);
    require(guarded.size()==bypassed.size() &&
            std::memcmp(guarded.data(),bypassed.data(),guarded.size()*sizeof(BytePair))==0,
            "Peak protection changed a below-ceiling stream or rational SRC depended on block size");
}

void check_presets() {
    // Check each polyphase design and each NTF on a mixture of low tones, HF,
    // a DC step, a deterministic broadband input and silence.
    std::array<Frame,4608> pcm{};
    uint32_t seed=0xf3249bc1;
    for (size_t i=0;i<pcm.size();++i) {
        seed=1664525u*seed+1013904223u;
        const double noise=double(seed)/2147483648.-1;
        if (i<1024) pcm[i]={std::sin(2*std::numbers::pi*997*i/48000),
                             std::cos(2*std::numbers::pi*19949*i/48000)};
        else if (i<2048) pcm[i]={1,-1};
        else if (i<3072) pcm[i]={noise,-noise*.8};
    }
    for (const auto& p:modulator_presets) {
        if (p.settings.beam) continue;
        const unsigned mult=p.settings.high_rate?512:256;
        uint64_t resets=0;
        const auto out=convert({48000,48000,mult,filter_from("casc-sinc-sharp"),
            .4,false,nullptr,p.settings},pcm,512,&resets);
        if (out.size()!=pcm.size()*mult/8 || resets)
            throw std::runtime_error("Invalid count or reset for "+std::string(p.name));
    }
    for (const auto& p:filter_presets) {
        if (p.settings.fft_taps) continue;
        const unsigned rate=p.settings.band==Band::hires?96000:48000;
        uint64_t resets=0;
        const auto out=convert({rate,48000,64,p.settings},pcm,512,&resets);
        if (out.size()!=pcm.size()*48000ull*64/(8*rate) || resets)
            throw std::runtime_error("Invalid count or reset for "+std::string(p.name));
    }
}

double db(double value) { return 10.*std::log10(std::max(value,1e-34)); }

constexpr std::array<double,7> blackman_harris={
    .2712203605850388,.4334446123274422,.2180041228929303,
    .0657853432956061,.0107618673053428,.0007700127105815,
    .4334446123274422+.0657853432956061+.0007700127105815
        -.2712203605850388-.2180041228929303-.0107618673053428
};

double analysis_window(size_t i,size_t length) {
    if (!i || i==length-1) return 0.;
    const double angle=2*std::numbers::pi*i/(length-1);
    double value=blackman_harris[0];
    for (unsigned k=1;k<blackman_harris.size();++k)
        value+=blackman_harris[k]*std::cos(k*angle)*(k%2?-1:1);
    return value;
}

void check_limiter_sidebands() {
    for (const auto mult:{128u,256u}) {
        const unsigned fs=44100*mult;
        const size_t length=mult*4096, first=fs*7/100;
        std::vector<FftPlan::Complex> response(length);
        SafeHeadroom limiter(fs,1.);
        std::array<Frame,379> input{};
        size_t processed=0;
        bool below_ceiling=true;
        double width_sum=0.;
        for (size_t at=0;processed<first+length;at+=input.size()) {
            for (size_t i=0;i<input.size();++i) {
                const auto time=double(at+i)/fs;
                const double x=(time<.012?2.:.35)*std::sin(2*std::numbers::pi*1000*time);
                input[i]={x,x*.5};
            }
            limiter.run(input,[&](Frame frame) {
                const auto index=processed++;
                below_ceiling&=std::abs(frame.l)<=1.+2e-15 && frame.r==frame.l*.5;
                if (index>=first && index<first+length) {
                    const auto i=index-first;
                    const auto weight=analysis_window(i,length);
                    response[i]=frame.l*weight;
                    width_sum+=weight;
                }
            });
        }
        FftPlan(length).apply(response);
        const double bin=double(fs)/length;
        double worst=0.;
        for (const auto center:{fs/512.-1000,fs/512.+1000}) {
            for (size_t i=static_cast<size_t>(std::ceil((center-50)/bin));i*bin<=center+50;++i)
                worst=std::max(worst,std::norm(response[i]));
        }
        const auto sideband=db(worst/std::pow(width_sum*.35*.5,2));
        std::cout<<"DSD"<<mult<<" limiter: release AM sidebands "<<sideband<<" dBc\n";
        require(below_ceiling && limiter.reduction_db()>6. && sideband<=-145.,
                "True-peak limiter ceiling, stereo link or AM sideband regression");
    }
}

void check_adaptive_grid() {
    constexpr unsigned length=1<<18,fs=44100*64;
    constexpr double tone=19000.,ppm=37.3;
    const auto errors=adaptive_grid_tone_error(length,tone,ppm);
    std::vector<FftPlan::Complex> spectrum(length);
    double window_sum=0.;
    for (unsigned i=0;i<length;++i) {
        const auto w=analysis_window(i,length);
        spectrum[i]=errors[i]*w;
        window_sum+=w;
    }
    FftPlan(length).apply(spectrum);
    double worst=0;
    for (unsigned i=8;i<=length/2;++i) {
        if (std::abs(i*double(fs)/length-tone)<8.*fs/length) continue;
        worst=std::max(worst,std::norm(spectrum[i]));
    }
    const double level=db(worst/std::pow(window_sum*.5,2));
    std::cout<<"Adaptive 48-to-44.1 kHz family, 19 kHz, +37.3 ppm, 4096 phase intervals: "
             <<level<<" dBc max spur\n";
    require(level<=-190.,"Adaptive reference SRC spurious response");
}

void check_pcm_frames() {
    const auto pcm=std::make_unique<SharedPcm>();
    for (const auto size:{128u,1024u,512u}) {
        auto* packet=pcm->begin_write();
        require(packet!=nullptr,"PCM queue failed to reserve a packet");
        packet->length=size;
        pcm->finish_write(size);
    }
    for (const auto left:{1664u,1536u,512u}) {
        require(pcm->front() && pcm->queued_frames()==left,"PCM queue counted packets instead of frames");
        pcm->pop();
    }
    require(!pcm->front() && !pcm->queued_frames(),"PCM queue frame count did not return to zero");
}

class DsdSpectrum {
public:
    static constexpr unsigned length=1<<20, warmup=length/2;
    DsdSpectrum():window_(length),fft_(length) {
        for (unsigned i=1;i<length-1;++i) {
            const double weight=analysis_window(i,length);
            window_[i]=weight;
            window_square_+=weight*weight;
        }
    }
    std::vector<double> run(std::span<const BytePair> bytes,double bit_rate,
                            double first_tone=0,double second_tone=0) const {
        require(bytes.size()*8>=warmup+length,"Short DSD spectrum input");
        std::vector<FftPlan::Complex> spectrum(length);
        constexpr unsigned maximum_terms=5;
        const unsigned terms=second_tone?5:first_tone?3:1;
        const double omega_first=2*std::numbers::pi*first_tone/bit_rate;
        const double omega_second=2*std::numbers::pi*second_tone/bit_rate;
        const auto basis=[&](unsigned i) {
            std::array<double,maximum_terms> values{1.};
            if (first_tone) { values[1]=std::sin(omega_first*i); values[2]=std::cos(omega_first*i); }
            if (second_tone) { values[3]=std::sin(omega_second*i); values[4]=std::cos(omega_second*i); }
            return values;
        };
        std::array<std::array<long double,maximum_terms+1>,maximum_terms> gram{};
        for (unsigned i=0;i<length;++i) {
            const double y=sample(bytes,i), w=window_[i];
            const auto values=basis(i);
            for (unsigned row=0;row<terms;++row) {
                const long double weighted=w*values[row];
                for (unsigned col=row;col<terms;++col) gram[row][col]+=weighted*values[col];
                gram[row][terms]+=weighted*y;
            }
        }
        for (unsigned row=0;row<terms;++row)
            for (unsigned col=0;col<row;++col) gram[row][col]=gram[col][row];
        for (unsigned pivot=0;pivot<terms;++pivot) {
            for (unsigned row=pivot+1;row<terms;++row) {
                const auto scale=gram[row][pivot]/gram[pivot][pivot];
                for (unsigned col=pivot+1;col<=terms;++col) gram[row][col]-=scale*gram[pivot][col];
            }
        }
        std::array<double,maximum_terms> fitted_coeffs{};
        for (unsigned row=terms;row-->0;) {
            for (unsigned col=row+1;col<terms;++col) gram[row][terms]-=gram[row][col]*fitted_coeffs[col];
            fitted_coeffs[row]=static_cast<double>(gram[row][terms]/gram[row][row]);
        }
        for (unsigned i=0;i<length;++i) {
            const auto values=basis(i);
            double fitted=0.;
            for (unsigned j=0;j<terms;++j) fitted+=fitted_coeffs[j]*values[j];
            spectrum[i]=(sample(bytes,i)-fitted)*window_[i];
        }
        fft_.apply(spectrum);
        std::vector<double> power(length/2+1);
        const double normalization=2./(length*window_square_);
        for (unsigned i=0;i<power.size();++i) power[i]=std::norm(spectrum[i])*normalization;
        return power;
    }
    static double band(std::span<const double> spectrum,double bit_rate,double lo,double hi) {
        const auto first=static_cast<size_t>(std::ceil(lo*length/bit_rate));
        const auto last=std::min(spectrum.size()-1,static_cast<size_t>(std::floor(hi*length/bit_rate)));
        double sum=0;
        for (auto i=first;i<=last;++i) sum+=spectrum[i];
        return sum;
    }
private:
    std::vector<double> window_;
    FftPlan fft_;
    double window_square_=0;
    static double sample(std::span<const BytePair> bytes,unsigned i) {
        const unsigned at=warmup+i;
        return bytes[at/8].l&(1<<(at%8))?1.:-1.;
    }
};

std::vector<BytePair> quantized_probe(NoiseShaper preset,unsigned mult,double amplitude,double tone,
                                     bool expect_headroom=false,double second_tone=0.,double volume=-3.) {
    constexpr unsigned rate=44100,step=512;
    const unsigned frames=(DsdSpectrum::length+DsdSpectrum::warmup)/mult+4096;
    Converter converter({rate,rate,mult,filter_from("aura-apod-minimax-Linear"),.4,false,nullptr,preset,volume});
    std::array<Frame,step> block{};
    std::vector<BytePair> bytes;
    const double omega=2*std::numbers::pi*tone/rate;
    for (unsigned start=0;start<frames;start+=step) {
        const auto n=std::min(step,frames-start);
        for (unsigned i=0;i<n;++i) {
            const auto first=tone?std::sin(omega*(start+i)):1.;
            const auto sample=second_tone?amplitude*.5*(first+std::sin(2*std::numbers::pi*second_tone*(start+i)/rate)):
                amplitude*first;
            block[i]={sample,sample};
        }
        const auto data=converter.process(std::span(block).first(n));
        bytes.insert(bytes.end(),data.begin(),data.end());
    }
    const auto tail=converter.finish();
    bytes.insert(bytes.end(),tail.begin(),tail.end());
    if (converter.resets() || converter.overloads())
        throw std::runtime_error("Spectral probe clipped or reset: clamps "+std::to_string(converter.overloads())
                                 +", resets "+std::to_string(converter.resets()));
    if (expect_headroom) require(converter.peak_linear()>=amplitude*.999,
                               "Self-test: True Peak meter did not track the input overshoot");
    return bytes;
}

void check_headroom_and_noise() {
    const DsdSpectrum measure;
    constexpr double tone=997,over=1.4125;
    constexpr unsigned base=44100;
    double max_thd=-300;
    bool thd_ok=true, floor_ok=true;
    for (const auto& p:modulator_presets) {
        if (p.settings.beam) continue;
        for (const unsigned mult:{256u,512u}) {
            if (mult!=512 && p.settings.high_rate) continue;
            const auto stream=quantized_probe(p.settings,mult,over,tone,true);
            const double fs=base*mult;
            const auto spectrum=measure.run(stream,fs,tone);
            const double width=7.5*fs/DsdSpectrum::length;
            double harmonics=0;
            for (unsigned harmonic=2;harmonic*tone<=20000;++harmonic)
                harmonics+=measure.band(spectrum,fs,harmonic*tone-width,std::min(20000.,harmonic*tone+width));
            const double fundamental=over*p.settings.drive*std::pow(10.,-3./20.);
            const double thd=db(harmonics/(.5*fundamental*fundamental));
            max_thd=std::max(thd,max_thd);
            thd_ok&=thd<-120;
            std::cout<<p.name<<" DSD"<<mult<<" +3 dBTP: THD "<<thd<<" dB\n";
        }
    }
    std::cout<<"Maximum +3 dBTP THD: "<<max_thd<<" dB\n";
    constexpr double fs=base*256.;
    for (const auto name:{"sdm7-balanced","sdm7-precision","aurallis7-256-optimized","aurallis7-256-avx2"}) {
        const auto preset=modulator_from(name);
        const auto silence=measure.run(quantized_probe(preset,256,0.,0.),fs);
        const auto dc=measure.run(quantized_probe(preset,256,1e-4,0.),fs);
        const auto tone_spectrum=measure.run(quantized_probe(preset,256,std::pow(10.,-3./20.),1000.),fs,1000.);
        const double variation=std::abs(db(measure.band(tone_spectrum,fs,200,20000)/
                                          measure.band(silence,fs,200,20000)));
        const double ultrasonic=std::max(
            std::abs(db(measure.band(dc,fs,50000,500000)/measure.band(silence,fs,50000,500000))),
            std::abs(db(measure.band(tone_spectrum,fs,50000,500000)/measure.band(silence,fs,50000,500000))));
        const auto reference=.5*preset.drive*preset.drive;
        const double dr=std::min({db(reference/measure.band(silence,fs,20,20000)),
                                  db(reference/measure.band(dc,fs,20,20000)),
                                  db(reference/measure.band(tone_spectrum,fs,20,20000))});
        std::cout<<name<<": DR change "<<variation<<" dB, 50-500 kHz change "
                 <<ultrasonic<<" dB, worst DR20k "<<dr<<" dB\n";
        const double oob_limit=(std::string_view(name)=="aurallis7-256-optimized" ||
                                std::string_view(name)=="aurallis7-256-avx2")?1.2:2.6;
        floor_ok&=variation<=3 && ultrasonic<=oob_limit && dr>=200;
    }
    require(thd_ok,"Self-test: +3 dBTP THD exceeded -120 dB");
    require(floor_ok,"Self-test: DSD256 noise-floor criteria failed");
}

void check_modulation_pipeline() {
    constexpr unsigned rate=48000;
    std::array<Frame,773> pcm{};
    for (unsigned i=0;i<pcm.size();++i) {
        const auto l=.9*std::sin(2*std::numbers::pi*997*i/rate);
        const auto r=.7*std::sin(2*std::numbers::pi*19001*i/rate);
        pcm[i]={i<417?l:0.,i<417?0.:r};
    }
    for (const auto& p:modulator_presets) {
        if (!p.settings.beam && p.name!="sdm7-balanced-512") continue;
        const unsigned mult=p.settings.high_rate?512:p.settings.beam?64:512;
        DspOptions options{rate,44100,mult,filter_from("aura-apod-minimax-Inter"),.4,false,nullptr,p.settings};
        const auto pipelined=convert(options,pcm,193);
        options.parallel_modulation=false;
        uint64_t resets=0;
        const auto serial=convert(options,pcm,257,&resets);
        const auto target=pcm.size()*44100ull*mult/(rate*8ull);
        require(serial.size()==target && pipelined.size()==target && !resets &&
                std::memcmp(serial.data(),pipelined.data(),target*sizeof(BytePair))==0,
                "Serial and pipelined modulation differ across PCM blocks or at drain");
        if (p.settings.beam && p.playback_limit[1]) {
            // Exercise the configured live ceiling with a +6 dBTP input at 0 dB trim.
            try {
                quantized_probe(p.settings,p.playback_limit[1],2.,997.,true,0.,0.);
            } catch (const std::exception& ex) {
                throw std::runtime_error(std::string(p.name)+": "+ex.what());
            }
        }
    }
    std::cout<<"PASS: serial and pipelined modulation are bit-identical across block sizes and drain.\n";
}

void check_fir_response() {
    constexpr unsigned length=1<<18;
    const auto f=filter_from("casc-sinc-gauss-short");
    const auto h=interpolation_impulse(f,44100,44100*f.stage);
    std::vector<FftPlan::Complex> response(length);
    std::copy(h.begin(),h.end(),response.begin());
    const FftPlan plan(length);
    plan.apply(response);
    const double step=44100.*f.stage/length;
    const double dc=std::norm(response[0]);
    const double at20=db(std::norm(response[std::lround(20000/step)])/dc);
    double stop=0;
    for (auto i=static_cast<unsigned>(std::ceil(22050/step));i<=length/2;++i)
        stop=std::max(stop,std::norm(response[i]));
    const double stop_db=db(stop/dc);
    std::cout<<"gauss-short: 20 kHz "<<at20<<" dB, stop "<<stop_db<<" dB\n";
    require(at20>=-3. && stop_db<=-150.,"Self-test: gauss-short pass/stop response");
    bool images_ok=true;
    for (const unsigned stage:{8u,16u}) {
        double worst=-300.;
        for (const double base:{44100.,48000.}) {
          double input_rate=base*stage;
          for (unsigned i=0;input_rate<base*512;++i,input_rate*=2) {
            const auto pairs=i==0?(stage==8?24u:20u):i==1?16u:12u;
            const auto coefficients=halfband_pairs(pairs);
            double image=0;
            for (unsigned k=0;k<=4096;++k) {
                const double frequency=input_rate-90000.*k/4096;
                const double omega=std::numbers::pi*frequency/input_rate;
                double amplitude=.5;
                for (unsigned j=0;j<pairs;++j)
                    amplitude+=coefficients[j]*std::cos(omega*(2.*j+1-2.*pairs));
                image=std::max(image,std::abs(amplitude));
            }
            const double image_db=db(image*image);
            worst=std::max(worst,image_db);
            images_ok&=image_db<=-170.;
          }
        }
        std::cout<<"DoubleRate "<<stage<<"x (both families): worst image "<<worst<<" dB\n";
    }
    require(images_ok,"Self-test: DoubleRate image exceeded -170 dB");
}

void audit_reference_filters() {
    // Verify the image band of each upsampling geometry, including 16x/32x
    // starters used by the 4M path. This covers a ±22.05 kHz input band.
    double worst_image=-340.;
    for (const unsigned ratio:{2u,4u,8u,16u,32u}) {
        const double fs=44100.*ratio;
        const auto pairs=reference_grid_pairs(ratio);
        const auto h=halfband_pairs(pairs,24.);
        double image=0;
        for (unsigned i=0;i<=8192;++i) {
            const double omega=std::numbers::pi*(1.-22050.*i/(fs*8192));
            double amplitude=.5;
            for (unsigned j=0;j<pairs;++j) amplitude+=h[j]*std::cos(omega*(2.*j+1-2.*pairs));
            image=std::max(image,std::abs(amplitude));
        }
        const auto rejection=db(image*image);
        worst_image=std::max(worst_image,rejection);
        std::cout<<"Reference Kaiser beta 24, "<<ratio<<"x -> "<<2*ratio
                 <<"x, "<<pairs<<" pairs: "<<rejection<<" dB max image\n";
    }
    bool meets_targets=worst_image<=-220.;
    std::cout<<"Filter, PCM Hz, DSD family Hz, DSD ratio, passband ripple dB, peak stopband dB, target\n";
    for (const auto& p:filter_presets) {
        const auto design=p.settings.reference;
        if (design==ReferenceDesign::none || design==ReferenceDesign::analog_adaptive) continue;
        const bool is_analog_asym=design==ReferenceDesign::analog_asym;
        const bool is_analog_nr=design==ReferenceDesign::analog_nonring;
        const std::vector<unsigned> rates=design==ReferenceDesign::hires?
            std::vector<unsigned>{88200,96000,176400,192000}:std::vector<unsigned>{44100,48000};
        for (const auto rate:rates) {
          const unsigned native=rate%44100==0?44100:48000;
          const auto families=native==44100?std::vector<unsigned>{44100}:std::vector<unsigned>{48000,44100};
          for (const auto base:families) {
            const unsigned mult=base==44100?512:256;
            const double pass=design==ReferenceDesign::hires?38000.:is_analog_asym?18000.:is_analog_nr?10000.:20000.;
            const double stop=design==ReferenceDesign::apod?21800.:
                design==ReferenceDesign::hires?(rate==88200?41000.:rate==96000?44000.:rate<=192000?50000.:55000.):
                is_analog_asym?24000.:is_analog_nr?(rate==44100?27000.:29400.):rate*.5;
            const auto h=reference_cascade_impulse({rate,base,mult,p.settings});
            const size_t length=std::max<size_t>(1<<21,std::bit_ceil(h.size()));
            std::vector<FftPlan::Complex> response(length);
            std::copy(h.begin(),h.end(),response.begin());
            FftPlan(length).apply(response);
            const double bin=double(base)*mult/length, dc=std::norm(response[0]);
            double pass_min=1.,pass_max=1.,stop_max=0.;
            for (size_t i=0;i<=length/2;++i) {
                const double power=std::norm(response[i])/dc;
                if (i*bin<=pass) {
                    pass_min=std::min(pass_min,power);
                    pass_max=std::max(pass_max,power);
                } else if (i*bin>=stop) stop_max=std::max(stop_max,power);
            }
            const double ripple=db(pass_max/pass_min), rejection=db(stop_max);
            const double target=design==ReferenceDesign::apod?-215.:design==ReferenceDesign::hires?-215.:
                (is_analog_asym || is_analog_nr)?-130.:-190.;
            const double ripple_target=design==ReferenceDesign::apod?1e-6:design==ReferenceDesign::hires?1e-5:
                is_analog_asym?1e-2:is_analog_nr?1.5:1e-4;
            const bool passed=ripple<=ripple_target && rejection<=target;
            meets_targets&=passed;
            std::cout<<p.name<<", "<<rate<<", "<<base<<", DSD"<<mult<<", "<<ripple<<", "<<rejection<<", "
                     <<(passed?"PASS":"MISS")<<"\n";
          }
        }
    }
    require(meets_targets,"Reference interpolation passband or image rejection target missed");
}

double transition_density(std::span<const BytePair> stream) {
    unsigned previous=0, edges=0;
    for (const auto& pair:stream.subspan(DsdSpectrum::warmup/8,DsdSpectrum::length/8)) {
        const auto value=static_cast<unsigned>(pair.l);
        edges+=std::popcount((value^((value<<1)|previous))&255u);
        previous=value>>7;
    }
    return double(edges)/DsdSpectrum::length;
}

void audit_modulators() {
    const DsdSpectrum meter;
    for (const unsigned mult:{256u,512u}) {
        const double fs=44100.*mult, tone=997.;
        const auto baseline=meter.run(quantized_probe(modulator_from("sdm7-precision"),mult,0.,0.),fs);
        const auto baseline_oob=DsdSpectrum::band(baseline,fs,50000,500000);
        double high_rate_oob=baseline_oob;
        if (mult==512) {
            const auto spectrum=meter.run(quantized_probe(modulator_from("sdm7-precision-512"),mult,0.,0.),fs);
            high_rate_oob=DsdSpectrum::band(spectrum,fs,50000,500000);
        }
        for (const auto& p:modulator_presets) {
            if (p.settings.high_rate && mult<512) continue;
            const auto start=std::chrono::steady_clock::now();
            const auto quiet=quantized_probe(p.settings,mult,0.,0.);
            const auto dc=quantized_probe(p.settings,mult,1e-4,0.);
            const auto tone_stream=quantized_probe(p.settings,mult,std::pow(10.,-3./20.),tone);
            const auto full=quantized_probe(p.settings,mult,1.,tone,false,0.,0.);
            const auto ccif_stream=quantized_probe(p.settings,mult,1.,19000.,false,20000.,0.);
            const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
            const std::array spectra={meter.run(quiet,fs),meter.run(dc,fs),meter.run(tone_stream,fs,tone)};
            std::array<double,3> audio{},broad{},oob{};
            for (size_t i=0;i<spectra.size();++i) {
                audio[i]=DsdSpectrum::band(spectra[i],fs,20,20000);
                broad[i]=DsdSpectrum::band(spectra[i],fs,20,50000);
                oob[i]=DsdSpectrum::band(spectra[i],fs,50000,500000);
            }
            const auto spread=[](const auto& values) {
                const auto [lo,hi]=std::minmax_element(values.begin(),values.end());
                return db(*hi/std::max(*lo,1e-34));
            };
            const double oob_change=db(oob[0]/(p.settings.high_rate?high_rate_oob:baseline_oob));
            const auto spectrum=meter.run(full,fs,tone);
            const double width=7.5*fs/DsdSpectrum::length;
            double harmonics=0;
            for (unsigned h=2;h*tone<=20000;++h)
                harmonics+=DsdSpectrum::band(spectrum,fs,h*tone-width,std::min(20000.,h*tone+width));
            const double transitions=100.*(transition_density(full)-transition_density(quiet));
            const auto ccif=meter.run(ccif_stream,fs,19000.,20000.);
            const double reference=.5*p.settings.drive*p.settings.drive;
            const double imd=db(DsdSpectrum::band(ccif,fs,1000-width,1000+width)/reference);
            std::cout<<p.name<<", DSD"<<mult<<", "<<db(reference/ *std::max_element(audio.begin(),audio.end()))<<", "
                     <<db(reference/ *std::max_element(broad.begin(),broad.end()))<<", "<<oob_change<<", "
                     <<spread(audio)<<", "<<spread(oob)<<", "<<db(harmonics/reference)<<", "<<imd<<", "
                     <<transitions<<", "<<5.*full.size()*8/fs/seconds<<"\n";
        }
    }
}

void audit_stability() {
    std::cout<<"Modulator, DSD ratio, highest tested modulation with no clamps or resets\n";
    for (const auto& p:modulator_presets) {
        if (!p.settings.beam && p.name!="sdm7-precision" && p.name!="sdm7-precision-512") continue;
        for (unsigned mult:{256u,512u}) {
            if (mult<512 && p.settings.high_rate) continue;
            const unsigned rate=44100*mult;
            double stable=0.;
            for (const auto peak:{.45,.50,.54,.60,.64,.68,.70}) {
                ModulationPipeline mod(p.settings,rate,1.,0,true);
                std::vector<Frame> input(32768);
                std::vector<BytePair> discard;
                for (unsigned block=0;block<4;++block) {
                    input.resize(32768);
                    for (size_t i=0;i<input.size();++i) {
                        const auto t=double(i+block*input.size())/rate;
                        const auto level=peak/p.settings.drive;
                        const auto sine=std::sin(2*std::numbers::pi*997*t);
                        const auto high=std::sin(2*std::numbers::pi*19000*t);
                        input[i]={level*sine,level*(block<2?1.:.7*high+.3*sine)};
                    }
                    mod.submit(input);
                    mod.collect(discard);
                }
                if (mod.stats().overloads || mod.stats().resets) break;
                stable=peak;
            }
            std::cout<<p.name<<", DSD"<<mult<<", "<<stable<<"\n";
        }
    }
}
}

void run_gpu_fdl_test(const std::filesystem::path& directory,bool required,const wchar_t* selector) {
    constexpr unsigned taps=4194305,stride=16,block=65536,partitions=64;
    NonuniformFir gpu(taps,stride,27.,Band::standard,1024,directory/L"nupols_fdl.ptx",selector);
    if (!gpu.gpu_active()) {
        if (required) throw std::runtime_error("GPU FP64 FDL is unavailable. Check CUDA/OpenCL FP64 driver or --gpu-device.");
        std::cout<<"SKIP: GPU FP64 FDL device unavailable.\n";
        return;
    }
    const auto active_backend=gpu.gpu_backend();
    NonuniformFir cpu(taps,stride,27.,Band::standard,1024);
    std::array<Frame,773> input{};
    uint32_t seed=0x53b2f341;
    const auto sample=[&]{
        seed=1664525u*seed+1013904223u;
        return double(seed)/2147483648.-1.;
    };
    const size_t cut=(partitions+4)*block/stride;
    const size_t end=cut+4*block/stride;
    double gpu_error=0.,fallback_error=0.;
    uint64_t compared=0;
    const auto compare=[&](size_t first,size_t last,double& worst) {
        for (size_t start=first;start<last;start+=input.size()) {
            const auto n=std::min(input.size(),last-start);
            for (size_t i=0;i<n;++i) {
                const double t=double(start+i)/44100.;
                input[i]={.64*std::sin(2*std::numbers::pi*997*t)+.2*sample(),.8*sample()};
            }
            const auto frames=std::span(input).first(n);
            const auto& reference=cpu.run(frames);
            const auto& offloaded=gpu.run(frames);
            require(reference.size()==offloaded.size(),"GPU FDL changed FIR output length");
            compared+=reference.size();
            for (size_t i=0;i<reference.size();++i) {
                const auto l=std::abs(reference[i].l-offloaded[i].l);
                const auto r=std::abs(reference[i].r-offloaded[i].r);
                require(std::isfinite(l) && std::isfinite(r),"Nonfinite GPU FDL output");
                worst=std::max({worst,l,r});
            }
        }
    };
    compare(0,cut,gpu_error);
    const auto blocks=gpu.gpu_blocks();
    require(gpu.gpu_active() && blocks==partitions+4,"GPU FDL did not fill and wrap all history slots");
    gpu.use_cpu();
    compare(cut,end,fallback_error);
    require(!gpu.gpu_active() && gpu.gpu_blocks()==blocks,"GPU FDL did not disable cleanly");
    require(gpu_error<2e-15 && fallback_error<2e-15,"GPU FDL or CPU fallback exceeded the sample error limit");
    std::cout<<"PASS: "<<active_backend<<" FP64 FDL, "<<blocks<<" GPU blocks, "<<compared
             <<" stereo frames compared, max error "<<gpu_error<<" GPU / "<<fallback_error<<" after CPU fallback.\n";

    if (required) {
        const auto polyphase=(directory/L"polyphase.ptx").wstring();
        DspOptions opts{48000,44100,256,filter_from("aura-sinc-4m-nupols"),.4,false,polyphase.c_str()};
        opts.gpu_device=selector;
        Converter combined(opts);
        require(combined.gpu_fdl_active() && combined.gpu_polyphase_active(),
                "GPU FDL and GPU polyphase did not initialize together");
        const auto initial=combined.process(input).size();
        const auto tail=combined.finish().size();
        require(initial+tail==input.size()*256ull*44100/(8*48000) &&
                combined.gpu_fdl_active() && combined.gpu_polyphase_active() &&
                combined.gpu_fdl_blocks()>0 && !combined.resets() && !combined.overloads(),
                "Combined GPU FDL and polyphase conversion failed");

        PartitionedFir pf_gpu(44100,262145,21,Band::standard,directory/L"nupols_fdl.ptx",selector);
        PartitionedFir pf_cpu(44100,262145,21,Band::standard);
        require(pf_gpu.gpu_active(),"Uniform PartitionedFir GPU FDL did not initialize");
        double pf_err=0.;
        for (int b=0;b<48;++b) {
            const auto& r_cpu=pf_cpu.run(input);
            const auto& r_gpu=pf_gpu.run(input);
            require(r_cpu.size()==r_gpu.size(),"PartitionedFir GPU output size mismatch");
            for (size_t i=0;i<r_cpu.size();++i)
                pf_err=std::max({pf_err,std::abs(r_cpu[i].l-r_gpu[i].l),std::abs(r_cpu[i].r-r_gpu[i].r)});
        }
        require(pf_gpu.gpu_blocks()>0 && pf_err<2e-15,"PartitionedFir GPU FDL exceeded error limit");
        std::cout<<"PASS: "<<combined.gpu_backend()
                 <<" FP64 FDL (NUPOLS + uniform) and polyphase share one context (uniform max error "<<pf_err<<").\n";
    }
}

void check_pcm_upsampling() {
    // 1) PcmQueue wrap check
    PcmQueue pq(4);
    constexpr std::array<PcmFrame32,3> qin={{{10,20},{30,40},{50,60}}};
    std::array<PcmFrame32,4> qout{};
    pq.push(qin);
    require(pq.take(std::span(qout).first(2))==2,"Self-test: PCM ring dequeue");
    pq.push(qin);
    require(pq.take(qout)==4 && qout[0].l==50 && qout[1].l==10 && qout[3].r==60 && pq.available()==0,
            "Self-test: PCM ring wrap");

    // 2) Exact stream length, 24-bit left-justification, block invariance, +3 dBTP headroom
    constexpr unsigned in_rate=44100, in_frames=4096;
    std::vector<Frame> pcm(in_frames);
    for (unsigned i=0;i<in_frames;++i)
        pcm[i]={.70*std::sin(2*std::numbers::pi*997.*i/in_rate),
                .70*std::cos(2*std::numbers::pi*15001.*i/in_rate)};
    for (const auto& [out_rate,bits,shaper] : {
            std::tuple{705600u,32u,PcmShaper::shaper15},
            std::tuple{705600u,24u,PcmShaper::shaper15},
            std::tuple{352800u,24u,PcmShaper::shaper9},
            std::tuple{768000u,32u,PcmShaper::shaper5},
            std::tuple{88200u,24u,PcmShaper::shaped_tpdf},
            std::tuple{176400u,24u,PcmShaper::tpdf}}) {
        DspOptions o{in_rate,44100,256,filter_from("aura-apod-minimax-Min")};
        o.pcm_output=true;
        o.pcm_output_rate=out_rate;
        o.pcm_bits=bits;
        o.pcm_shaper=shaper;
        o.volume_db=-3.;
        const auto run_blocks=[&](size_t blk) {
            Converter eng(o);
            std::vector<PcmFrame32> out;
            for (size_t p=0;p<pcm.size();p+=blk) {
                const auto s=eng.process_pcm(std::span(pcm).subspan(p,std::min(blk,pcm.size()-p)));
                out.insert(out.end(),s.begin(),s.end());
            }
            const auto t=eng.finish_pcm();
            out.insert(out.end(),t.begin(),t.end());
            require(!eng.overloads() && !eng.resets(),"Self-test: PCM upsampling clipped or reset");
            return out;
        };
        const auto ref=run_blocks(1024);
        const auto alt=run_blocks(317);
        const uint64_t expected=uint64_t(in_frames)*out_rate/in_rate;
        require(ref.size()==expected && alt.size()==expected,"Self-test: PCM upsampling length mismatch");
        require(std::memcmp(ref.data(),alt.data(),ref.size()*sizeof(PcmFrame32))==0,
                "Self-test: PCM upsampling changed across block boundaries");
        if (bits==24) {
            for (const auto& f:ref)
                require((f.l&0xff)==0 && (f.r&0xff)==0,"Self-test: 24-bit PCM low 8 bits not zero");
        }
    }

    // 3) Spectral SNR verification: 24-bit @ 705.6 kHz, shaper-15 / shaper-9 / shaper-5 vs flat TPDF
    constexpr unsigned out_rate=705600, fft_n=1<<17, warmup=1<<15;
    const unsigned need_in=(fft_n+warmup)/16+2048;
    std::vector<Frame> tone(need_in);
    for (unsigned i=0;i<need_in;++i)
        tone[i]={.5*std::sin(2*std::numbers::pi*997.*i/in_rate),0.};
    std::vector<double> win(fft_n);
    double wsum=0, wsq=0;
    for (unsigned i=1;i<fft_n-1;++i) {
        const double a=2*std::numbers::pi*i/(fft_n-1);
        double w=blackman_harris[0];
        for (unsigned k=1;k<blackman_harris.size();++k)
            w+=blackman_harris[k]*std::cos(k*a)*(k%2?-1:1);
        win[i]=w; wsum+=w; wsq+=w*w;
    }
    const FftPlan plan(fft_n);
    const auto measure_dr20=[&](PcmShaper shaper) {
        DspOptions o{in_rate,44100,256,filter_from("aura-apod-minimax-Linear")};
        o.pcm_output=true; o.pcm_output_rate=out_rate; o.pcm_bits=24; o.pcm_shaper=shaper; o.volume_db=-3.;
        Converter eng(o);
        std::vector<PcmFrame32> out;
        out.reserve(need_in*16);
        for (size_t p=0;p<tone.size();p+=1024) {
            const auto s=eng.process_pcm(std::span(tone).subspan(p,std::min<size_t>(1024,tone.size()-p)));
            out.insert(out.end(),s.begin(),s.end());
        }
        const auto t=eng.finish_pcm();
        out.insert(out.end(),t.begin(),t.end());
        require(!eng.overloads() && !eng.resets(),"Self-test: PCM shaper clipped or reset");
        // Fit & subtract 997 Hz fundamental + DC on left channel
        const double omega=2*std::numbers::pi*997./out_rate;
        long double ss=0,cc=0,sc=0,ys=0,yc=0,sy=0,sum_s=0,sum_c=0;
        for (unsigned i=0;i<fft_n;++i) {
            const double y=out[warmup+i].l/2147483648., w=win[i];
            const double sn=std::sin(omega*i), cs=std::cos(omega*i);
            sy+=w*y; sum_s+=w*sn; sum_c+=w*cs;
            ss+=w*sn*sn; cc+=w*cs*cs; sc+=w*sn*cs; ys+=w*y*sn; yc+=w*y*cs;
        }
        ss-=sum_s*sum_s/wsum; cc-=sum_c*sum_c/wsum; sc-=sum_s*sum_c/wsum;
        ys-=sy*sum_s/wsum; yc-=sy*sum_c/wsum;
        const long double det=ss*cc-sc*sc;
        const double a=double((ys*cc-yc*sc)/det), b=double((yc*ss-ys*sc)/det);
        const double dc=double((sy-a*sum_s-b*sum_c)/wsum);
        std::vector<FftPlan::Complex> buf(fft_n);
        for (unsigned i=0;i<fft_n;++i) {
            const double y=out[warmup+i].l/2147483648.;
            buf[i]=(y-(a*std::sin(omega*i)+b*std::cos(omega*i))-dc)*win[i];
        }
        plan.apply(buf);
        const double norm=2./(fft_n*wsq);
        const size_t lo=static_cast<size_t>(std::ceil(20.*fft_n/out_rate));
        const size_t hi=static_cast<size_t>(std::floor(20000.*fft_n/out_rate));
        double noise=0;
        for (size_t k=lo;k<=hi;++k) noise+=std::norm(buf[k])*norm;
        return db(.5/noise);
    };
    const double dr_tpdf=measure_dr20(PcmShaper::tpdf);
    const double dr_ns5=measure_dr20(PcmShaper::shaper5);
    const double dr_ns9=measure_dr20(PcmShaper::shaper9);
    const double dr_lns15=measure_dr20(PcmShaper::shaper15);
    std::cout<<"PCM 24-bit @ 705.6 kHz DR20: TPDF "<<dr_tpdf<<" dB | shaper-5 "<<dr_ns5
             <<" dB | shaper-9 "<<dr_ns9<<" dB | shaper-15 "<<dr_lns15<<" dB\n";
    require(dr_tpdf>150. && dr_ns5>200. && dr_ns9>220. && dr_lns15>220.,
            "Self-test: PCM multi-bit noise shaper DR20 below target");
}

void check_analog_filters() {
    constexpr unsigned in_rate=44100, out_rate=705600;
    // 1) Block-size invariance & exact stream length across all 3 analog filters (PCM 705.6 kHz)
    std::vector<Frame> mixed(4096);
    for (size_t i=0;i<mixed.size();++i) {
        double v=0.;
        if (i==1024) v=.8; // sharp impulse transient
        else if (i>=2048 && i<3072) v=.5*std::sin(2*std::numbers::pi*997.*i/in_rate);
        mixed[i]={v,-v*.75};
    }
    for (const char* name:{"aura-analog-asym-transient","aura-analog-nonring-gauss","aura-analog-adaptive-transient"}) {
        DspOptions o{in_rate,44100,256,filter_from(name)};
        o.pcm_output=true; o.pcm_output_rate=out_rate; o.pcm_bits=32; o.pcm_shaper=PcmShaper::none;
        o.volume_db=0.; o.safe_headroom=false;
        const auto run_blk=[&](size_t blk) {
            Converter eng(o);
            std::vector<PcmFrame32> out;
            for (size_t p=0;p<mixed.size();p+=blk) {
                const auto s=eng.process_pcm(std::span(mixed).subspan(p,std::min(blk,mixed.size()-p)));
                out.insert(out.end(),s.begin(),s.end());
            }
            const auto t=eng.finish_pcm();
            out.insert(out.end(),t.begin(),t.end());
            require(!eng.overloads() && !eng.resets(),"Self-test: analog filter clipped or reset");
            return out;
        };
        const auto a=run_blk(1024), b=run_blk(317);
        require(a.size()==mixed.size()*16 && std::memcmp(a.data(),b.data(),a.size()*sizeof(PcmFrame32))==0,
                "Self-test: analog filter changed across block boundaries");
    }

    // 2) Design 4 (aura-analog-adaptive-transient): bit-identical to aura-dpss-gauss-long on steady CCIF 19+20 kHz!
    std::vector<Frame> ccif(4096);
    for (size_t i=0;i<ccif.size();++i) {
        const double v=.25*(std::sin(2*std::numbers::pi*19000.*i/in_rate)+std::sin(2*std::numbers::pi*20000.*i/in_rate));
        ccif[i]={v,v};
    }
    const auto run_pcm=[&](const char* fname,const std::vector<Frame>& in) {
        DspOptions o{in_rate,44100,256,filter_from(fname)};
        o.pcm_output=true; o.pcm_output_rate=out_rate; o.pcm_bits=32; o.pcm_shaper=PcmShaper::none;
        o.volume_db=0.; o.safe_headroom=false;
        Converter eng(o);
        std::vector<PcmFrame32> out;
        for (size_t p=0;p<in.size();p+=1024) {
            const auto s=eng.process_pcm(std::span(in).subspan(p,std::min<size_t>(1024,in.size()-p)));
            out.insert(out.end(),s.begin(),s.end());
        }
        const auto t=eng.finish_pcm();
        out.insert(out.end(),t.begin(),t.end());
        return out;
    };
    const auto st_ref=run_pcm("aura-dpss-gauss-long",ccif);
    const auto st_adp=run_pcm("aura-analog-adaptive-transient",ccif);
    // Check steady-state middle (excluding turn-on / turn-off edges) is 100% bit-identical!
    int64_t max_steady_diff=0;
    for (size_t i=16384;i+16384<st_ref.size();++i) {
        max_steady_diff=std::max(max_steady_diff,std::abs(int64_t(st_ref[i].l)-int64_t(st_adp[i].l)));
    }
    require(max_steady_diff==0,"Self-test: analog-adaptive-transient altered steady CCIF signal");

    // 3) Step overshoot verification: analog-nonring-gauss & analog-adaptive-transient vs ref-dpss-gauss-long
    std::vector<Frame> step_in(2048);
    for (size_t i=1024;i<step_in.size();++i) step_in[i]={.5,.5};
    const auto step_overshoot=[&](const char* fname) {
        const auto out=run_pcm(fname,step_in);
        double hi=0., lo=0.;
        for (size_t i=8192;i+8192<out.size();++i) {
            const double y=out[i].l/(2147483648.*.5);
            hi=std::max(hi,y);
            lo=std::min(lo,y);
        }
        return std::pair{(hi-1.)*100., -lo*100.};
    };
    const auto [ov_dpss, und_dpss]=step_overshoot("aura-dpss-gauss-long");
    const auto [ov_nr, und_nr]=step_overshoot("aura-analog-nonring-gauss");
    const auto [ov_adp, und_adp]=step_overshoot("aura-analog-adaptive-transient");
    const auto [ov_as, und_as]=step_overshoot("aura-analog-asym-transient");
    std::cout<<"Analog step overshoot/undershoot: aura-dpss-long "<<ov_dpss<<"%/"<<und_dpss
             <<"% | aura-analog-nonring "<<ov_nr<<"%/"<<und_nr
             <<"% | aura-analog-adaptive "<<ov_adp<<"%/"<<und_adp
             <<"% | aura-analog-asym "<<ov_as<<"%/"<<und_as<<"% | steady CCIF diff "<<max_steady_diff<<"\n";
    require(ov_nr<6.0 && ov_adp<6.0 && ov_nr<0.5*ov_dpss && und_as<0.15,
            "Self-test: analog step overshoot/undershoot target missed");
}

void check_live_volume_and_mute() {
    // 1) PCM live volume change + mute / unmute precision test
    DspOptions o{44100,44100,256,filter_from("aura-apod-minimax-Min")};
    o.pcm_output=true;
    o.pcm_output_rate=176400;
    o.pcm_bits=32;
    o.pcm_shaper=PcmShaper::none;
    o.volume_db=-3.0;
    o.safe_headroom=true;
    Converter pcm(o);
    std::vector<Frame> block(2048);
    auto gen=[&](size_t offset) {
        for (size_t i=0;i<block.size();++i) {
            const double t=double(offset+i)/44100.0;
            const double s=0.5*std::sin(2.0*std::numbers::pi*1000.0*t);
            block[i]={s,s};
        }
    };
    const auto peak_of=[](std::span<const PcmFrame32> out) {
        double p=0.;
        for (const auto& f:out) p=std::max(p,std::abs(double(f.l))/2147483648.0);
        return p;
    };
    size_t pos=0;
    gen(pos); pos+=block.size(); (void)pcm.process_pcm(block);
    gen(pos); pos+=block.size(); const auto p_init=peak_of(pcm.process_pcm(block));
    const double exp_init=0.5*std::pow(10.0,-3.0/20.0);
    require(std::abs(p_init-exp_init)<0.005,"Self-test: live volume initial level mismatch");

    // Live turn down to -12.0 dB
    pcm.set_volume(-12.0,false);
    gen(pos); pos+=block.size(); (void)pcm.process_pcm(block); // covers 15 ms ramp
    gen(pos); pos+=block.size(); const auto p_down=peak_of(pcm.process_pcm(block));
    const double exp_down=0.5*std::pow(10.0,-12.0/20.0);
    require(std::abs(p_down-exp_down)<0.005,"Self-test: live volume -12 dB level mismatch");

    // Live mute -> exact silence
    pcm.set_volume(-12.0,true);
    gen(pos); pos+=block.size(); (void)pcm.process_pcm(block);
    gen(pos); pos+=block.size(); const auto p_mute=peak_of(pcm.process_pcm(block));
    require(p_mute<1e-7,"Self-test: live mute did not reach silence");

    // Live unmute and raise to 0.0 dB (higher than initial -3.0 dB)
    pcm.set_volume(0.0,false);
    gen(pos); pos+=block.size(); (void)pcm.process_pcm(block);
    gen(pos); pos+=block.size(); const auto p_up=peak_of(pcm.process_pcm(block));
    require(std::abs(p_up-0.5)<0.005 && !pcm.overloads() && !pcm.resets(),
            "Self-test: live unmute / raise to 0 dB mismatch");

    // 2) DSD live raise to 0.0 dB + SafeHeadroom stress (must never reset or overload)
    DspOptions d{44100,44100,128,filter_from("aura-apod-minimax-Min")};
    d.noise=modulator_from("sdm7-balanced");
    d.volume_db=-12.0;
    d.safe_headroom=true;
    Converter dsd_conv(d);
    auto gen_stress=[&](size_t offset) {
        for (size_t i=0;i<block.size();++i) {
            const double t=double(offset+i)/44100.0;
            block[i]={1.6*std::sin(2.0*std::numbers::pi*997.0*t),0.33};
        }
    };
    size_t dpos=0;
    dsd_conv.begin_fade_in(0.015);
    gen_stress(dpos); dpos+=block.size(); (void)dsd_conv.process(block);
    dsd_conv.set_volume(0.0,false);
    gen_stress(dpos); dpos+=block.size(); (void)dsd_conv.process(block);
    gen_stress(dpos); dpos+=block.size(); (void)dsd_conv.process(block);
    dsd_conv.begin_fade_out(0.012);
    gen_stress(dpos); dpos+=block.size(); (void)dsd_conv.process(block);
    (void)dsd_conv.finish();
    std::cout<<"Live volume/mute: PCM -3/-12/mute/0 dB verified, DSD headroom reduction "
             <<dsd_conv.peak_gain_reduction_db()<<" dB (resets="<<dsd_conv.resets()
             <<", overloads="<<dsd_conv.overloads()<<")\n";
    require(!dsd_conv.resets() && !dsd_conv.overloads() && dsd_conv.peak_gain_reduction_db()>3.0,
            "Self-test: DSD live volume raise broke SafeHeadroom protection");
}

void check_pre_dsp() {
    constexpr unsigned fs = 48000;
    // 1) PEQ peaking +6 dB @ 1 kHz + preamp -6 dB -> exact unity at 1 kHz, -6 dB at 100 Hz
    PreDspConfig cfg;
    cfg.peq_enabled = true;
    cfg.peq_preamp_db = -6.0;
    cfg.peq_bands.push_back({true, PeqType::peak, 1000.0, 6.0, 1.414});
    PreDspProcessor proc;
    proc.configure(cfg, fs, false);
    std::vector<Frame> tone(4096);
    for (size_t i = 0; i < tone.size(); ++i) {
        const double t = double(i) / fs;
        tone[i] = {std::sin(2.0 * std::numbers::pi * 1000.0 * t), std::sin(2.0 * std::numbers::pi * 100.0 * t)};
    }
    const auto out_peq = proc.process(tone);
    double pk_1k = 0.0, pk_100 = 0.0;
    for (size_t i = 2048; i < out_peq.size(); ++i) {
        pk_1k = std::max(pk_1k, std::abs(out_peq[i].l));
        pk_100 = std::max(pk_100, std::abs(out_peq[i].r));
    }
    require(std::abs(pk_1k - 1.0) < 0.01 && std::abs(pk_100 - 0.5012) < 0.02,
            "Self-test: 64-bit PEQ peaking/preamp response mismatch");

    // 2) Crossfeed exact mono invariance + hard-panned ILD verification
    //    Level 5 = BS2B Standard (700 Hz / 4.5 dB), Level 10 = Max (1300 Hz / 1.0 dB)
    PreDspConfig xf;
    xf.crossfeed_level = 5;
    proc.configure(xf, fs, false);
    std::vector<Frame> mono(2048);
    for (size_t i = 0; i < mono.size(); ++i) {
        const double s = std::sin(2.0 * std::numbers::pi * 1000.0 * double(i) / fs);
        mono[i] = {s, s};
    }
    const auto out_mono = proc.process(mono);
    double max_mono_err = 0.0;
    for (size_t i = 0; i < mono.size(); ++i)
        max_mono_err = std::max({max_mono_err, std::abs(out_mono[i].l - mono[i].l), std::abs(out_mono[i].r - mono[i].r)});
    require(max_mono_err < 1e-14, "Self-test: complementary crossfeed colored mono signal");

    // Hard-panned 100 Hz tone -> Level 5 (BS2B standard) L/R ratio ~ 4.5 dB
    std::vector<Frame> panned(4096);
    for (size_t i = 0; i < panned.size(); ++i)
        panned[i] = {std::sin(2.0 * std::numbers::pi * 100.0 * double(i) / fs), 0.0};
    const auto out_pan = proc.process(panned);
    double pan_l = 0.0, pan_r = 0.0;
    for (size_t i = 2048; i < out_pan.size(); ++i) {
        pan_l = std::max(pan_l, std::abs(out_pan[i].l));
        pan_r = std::max(pan_r, std::abs(out_pan[i].r));
    }
    const double ild_db = 20.0 * std::log10(pan_l / std::max(1e-12, pan_r));
    require(std::abs(ild_db - 4.5) < 0.35, "Self-test: crossfeed BS2B standard (level 5) ILD mismatch");

    // Level 10 (Max) must remain mono-invariant and deliver stronger crossfeed (~1.0 dB ILD)
    xf.crossfeed_level = 10;
    proc.configure(xf, fs, false);
    const auto out_mono10 = proc.process(mono);
    for (size_t i = 0; i < mono.size(); ++i)
        max_mono_err = std::max({max_mono_err, std::abs(out_mono10[i].l - mono[i].l), std::abs(out_mono10[i].r - mono[i].r)});
    require(max_mono_err < 1e-14, "Self-test: crossfeed level 10 colored mono signal");
    const auto out_pan10 = proc.process(panned);
    double pan10_l = 0.0, pan10_r = 0.0;
    for (size_t i = 2048; i < out_pan10.size(); ++i) {
        pan10_l = std::max(pan10_l, std::abs(out_pan10[i].l));
        pan10_r = std::max(pan10_r, std::abs(out_pan10[i].r));
    }
    const double ild10_db = 20.0 * std::log10(pan10_l / std::max(1e-12, pan10_r));
    require(std::abs(ild10_db - 1.0) < 0.35 && ild10_db < ild_db,
            "Self-test: crossfeed max (level 10) ILD mismatch");

    // 3) Balance (-6 dB -> R attenuated -6 dB, L untouched) + Polarity invert
    PreDspConfig bp;
    bp.balance_db = -6.0;
    bp.invert_polarity = true;
    proc.configure(bp, fs, false);
    std::array<Frame, 64> unit{};
    for (auto& f : unit) f = {1.0, 1.0};
    const auto out_bp = proc.process(unit);
    require(std::abs(out_bp[0].l - (-1.0)) < 1e-14 && std::abs(out_bp[0].r - (-std::pow(10.0, -6.0 / 20.0))) < 1e-12,
            "Self-test: balance or polarity inversion mismatch");

    // 4) Partitioned 64-bit FFT Convolution exact direct-convolution parity (with multi-partition IR)
    detail::WavImpulse ir;
    ir.sample_rate = fs;
    ir.left.assign(1600, 0.0);
    ir.right.assign(1600, 0.0);
    ir.left[0] = 0.5; ir.left[13] = -0.25; ir.left[700] = 0.125; ir.left[1599] = 0.0625;
    ir.right[0] = 0.25; ir.right[512] = 0.5; ir.right[1200] = -0.125;
    detail::WavConvolver64 conv(ir, fs, 0.0);
    std::vector<Frame> sig(4096);
    for (size_t i = 0; i < sig.size(); ++i)
        sig[i] = {std::sin(0.11 * i), std::cos(0.07 * i)};
    std::vector<Frame> conv_out = sig;
    conv.process_in_place(conv_out);
    constexpr size_t delay = detail::WavConvolver64::B;
    double max_conv_err = 0.0;
    for (size_t n = delay; n < sig.size(); ++n) {
        const size_t k = n - delay;
        double ref_l = 0.0, ref_r = 0.0;
        for (const size_t tap : {0u, 13u, 700u, 1599u})
            if (k >= tap) ref_l += ir.left[tap] * sig[k - tap].l;
        for (const size_t tap : {0u, 512u, 1200u})
            if (k >= tap) ref_r += ir.right[tap] * sig[k - tap].r;
        max_conv_err = std::max({max_conv_err, std::abs(conv_out[n].l - ref_l), std::abs(conv_out[n].r - ref_r)});
    }
    require(max_conv_err < 1e-13, "Self-test: 64-bit FFT convolution diverged from direct convolution");

    // 5) ISO 226 Dynamic Loudness: exact 0 dB bypass at vol == vol_ref, +6 dB bass / +4 dB treble at vol_ref - 20 dB
    PreDspConfig ld;
    ld.loudness_enabled = true;
    ld.loudness_bass_db = 6.0;
    ld.loudness_treble_db = 4.0;
    ld.loudness_vol_ref_db = -5.0;
    proc.configure(ld, fs, false, -5.0);
    require(proc.bypass(), "Self-test: Loudness did not bypass cleanly at Vol-Ref");
    proc.configure(ld, fs, false, -25.0);
    require(!proc.bypass(), "Self-test: Loudness did not engage below Vol-Ref");
    std::vector<Frame> ld_sig(4096);
    for (size_t i = 0; i < ld_sig.size(); ++i) {
        const double t = double(i) / fs;
        ld_sig[i] = {std::sin(2.0 * std::numbers::pi * 35.0 * t), std::sin(2.0 * std::numbers::pi * 16000.0 * t)};
    }
    const auto ld_out = proc.process(ld_sig);
    double pk_bass = 0.0, pk_treb = 0.0;
    for (size_t i = 2048; i < ld_out.size(); ++i) {
        pk_bass = std::max(pk_bass, std::abs(ld_out[i].l));
        pk_treb = std::max(pk_treb, std::abs(ld_out[i].r));
    }
    const double bass_boost_db = 20.0 * std::log10(pk_bass);
    const double treb_boost_db = 20.0 * std::log10(pk_treb);
    require(bass_boost_db > 4.5 && bass_boost_db < 6.5 && treb_boost_db > 2.8 && treb_boost_db < 4.5,
            "Self-test: ISO 226 Loudness bass/treble shelf boost out of expected range");

    // 6) Advanced ITD Crossfeed (mode 1, level 5): DC mono unity + ~250 us contralateral impulse arrival delay
    PreDspConfig xfitd;
    xfitd.crossfeed_level = 5;
    xfitd.crossfeed_mode = 1;
    proc.configure(xfitd, fs, false);
    std::vector<Frame> dc_mono(1024, Frame{1.0, 1.0});
    const auto dc_out = proc.process(dc_mono);
    require(std::abs(dc_out.back().l - 1.0) < 1e-6 && std::abs(dc_out.back().r - 1.0) < 1e-6,
            "Self-test: ITD Crossfeed altered DC mono unity gain");
    proc.configure(xfitd, fs, false);
    std::vector<Frame> imp(128, Frame{0.0, 0.0});
    imp[0].l = 1.0;
    const auto imp_out = proc.process(imp);
    // Expected ITD = 250 us @ 44.1 kHz = ~11.025 samples -> R must stay near 0 before sample 10 and rise sharply after
    double early_r = 0.0, delayed_r = 0.0;
    for (size_t i = 0; i < 10; ++i) early_r = std::max(early_r, std::abs(imp_out[i].r));
    for (size_t i = 10; i < 40; ++i) delayed_r = std::max(delayed_r, std::abs(imp_out[i].r));
    require(early_r < 1e-12 && delayed_r > 0.001, "Self-test: ITD Crossfeed contralateral delay missing or leaked early");

    // 7) NOS DAC Linear-Phase Sinc Roll-Off Compensation (@ 48 kHz: 100 Hz ~0.0 dB, 20 kHz ~+2.66 dB; @ 44.1 kHz: 20 kHz ~+3.22 dB)
    PreDspConfig nos;
    nos.nos_sinc_comp = true;
    proc.configure(nos, fs, false);
    std::vector<Frame> nos_sig(2048);
    for (size_t i = 0; i < nos_sig.size(); ++i) {
        const double t = double(i) / fs;
        nos_sig[i] = {std::sin(2.0 * std::numbers::pi * 100.0 * t), std::sin(2.0 * std::numbers::pi * 20000.0 * t)};
    }
    const auto nos_out = proc.process(nos_sig);
    double nos_pk_100 = 0.0, nos_pk_20k = 0.0;
    for (size_t i = 512; i < nos_out.size(); ++i) {
        nos_pk_100 = std::max(nos_pk_100, std::abs(nos_out[i].l));
        nos_pk_20k = std::max(nos_pk_20k, std::abs(nos_out[i].r));
    }
    const double nos_100_db = 20.0 * std::log10(nos_pk_100);
    const double nos_20k_db = 20.0 * std::log10(nos_pk_20k);
    require(std::abs(nos_100_db) < 0.05 && nos_20k_db > 2.50 && nos_20k_db < 2.85,
            "Self-test: NOS DAC inverse-sinc compensation gain @ 48 kHz out of expected range");
    proc.configure(nos, 44100u, false);
    for (size_t i = 0; i < nos_sig.size(); ++i) {
        const double t = double(i) / 44100.0;
        nos_sig[i] = {std::sin(2.0 * std::numbers::pi * 100.0 * t), std::sin(2.0 * std::numbers::pi * 20000.0 * t)};
    }
    const auto nos_out44 = proc.process(nos_sig);
    double nos_pk_20k_44 = 0.0;
    for (size_t i = 512; i < nos_out44.size(); ++i) nos_pk_20k_44 = std::max(nos_pk_20k_44, std::abs(nos_out44[i].r));
    const double nos_20k_44_db = 20.0 * std::log10(nos_pk_20k_44);
    require(nos_20k_44_db > 3.05 && nos_20k_44_db < 3.40,
            "Self-test: NOS DAC inverse-sinc compensation gain @ 44.1 kHz out of expected range");

    std::cout << "Pre-DSP 64-bit: PEQ verified, Crossfeed mono err " << max_mono_err
              << " / ILD " << ild_db << " dB / ITD verified, NOS-Sinc +" << nos_20k_44_db
              << " dB (@44.1k) / +" << nos_20k_db << " dB (@48k), Loudness +" << bass_boost_db << "/+" << treb_boost_db
              << " dB, FFT Conv max err " << max_conv_err << "\n";
}

void run_dsp_test(const std::filesystem::path& directory) {
    check_dop();
    check_queue();
    check_dsp();
    check_pcm_upsampling();
    check_analog_filters();
    check_live_volume_and_mute();
    check_pre_dsp();
    check_long_fir();
    check_nonuniform_fir_and_limiter();
    check_limiter_sidebands();
    check_adaptive_grid();
    check_pcm_frames();
    check_presets();
    check_fir_response();
    check_headroom_and_noise();
    check_trellis_selection();
    check_modulation_pipeline();
    run_gpu_fdl_test(directory,false,nullptr);
    std::cout<<"PASS: legacy DSP, new filter catalogue, all 5th/7th-order settings, and DoP framing.\n";
}

void run_dsp_audit() {
    check_adaptive_grid();
    audit_reference_filters();
    std::cout<<"Modulator, DSD ratio, worst DR20 dB, worst DR50 dB, silence OOB vs matching super dB, "
                "audio noise variation dB, OOB variation dB, harmonics dB re full scale, CCIF 1 kHz dB re full scale, "
                "transition delta pp, conversion speed x\n";
    audit_modulators();
    audit_stability();
}

void run_self_test(const std::filesystem::path& directory) {
    run_dsp_test(directory);
    check_asio(directory);
    std::cout<<"PASS: six filters, 48-to-44.1 kHz conversion, DSD rates, "
                "block invariance, DoP framing, DSD ring, virtual ASIO rate switch and PCM precision.\n";
}
}
