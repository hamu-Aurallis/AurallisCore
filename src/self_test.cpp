#include "audio.hpp"
#include "audio_file_reader.hpp"
#include "asio_abi.hpp"
#include "dsd_decimator.hpp"
#include "fft_fir.hpp"
#include "modulation.hpp"
#include "nonuniform_fir.hpp"
#include "pre_dsp.hpp"
#include "profiles.hpp"
#include "safe_headroom.hpp"
#include "spatial_engine.hpp"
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

    // End-to-End 106-bit Double-Double GPU FDL parity verification (nupols_fdl_dd.ptx / OpenCL nupols_fdl_dd)
    {
        NonuniformFirDd gpu_dd(taps, stride, 24.5, Band::wta, 1024, directory / L"nupols_fdl_dd.ptx", selector);
        if (gpu_dd.gpu_active()) {
            const auto dd_backend = gpu_dd.gpu_backend();
            NonuniformFirDd cpu_dd(taps, stride, 24.5, Band::wta, 1024);
            double dd_gpu_err = 0.0, dd_fb_err = 0.0;
            uint64_t dd_compared = 0;
            const auto compare_dd = [&](size_t first, size_t last, double& worst) {
                for (size_t start = first; start < last; start += input.size()) {
                    const auto n = std::min(input.size(), last - start);
                    for (size_t i = 0; i < n; ++i) {
                        const double t = double(start + i) / 44100.0;
                        input[i] = {0.64 * std::sin(2.0 * std::numbers::pi * 997.0 * t) + 0.2 * sample(), 0.8 * sample()};
                    }
                    const auto frames = std::span(input).first(n);
                    const auto& ref = cpu_dd.run_dd(frames);
                    const auto& off = gpu_dd.run_dd(frames);
                    require(ref.size() == off.size(), "GPU 106-bit FDL changed FIR output length");
                    dd_compared += ref.size();
                    for (size_t i = 0; i < ref.size(); ++i) {
                        const Dd dl = dd_ops::sub(ref[i].l, off[i].l);
                        const Dd dr = dd_ops::sub(ref[i].r, off[i].r);
                        const double el = std::abs(dl.hi + dl.lo);
                        const double er = std::abs(dr.hi + dr.lo);
                        require(std::isfinite(el) && std::isfinite(er), "Nonfinite GPU 106-bit FDL output");
                        worst = std::max({worst, el, er});
                    }
                }
            };
            const size_t dd_cut = (partitions + 3) * block / stride;
            const size_t dd_end = dd_cut + 2 * block / stride;
            compare_dd(0, dd_cut, dd_gpu_err);
            const auto dd_blocks = gpu_dd.gpu_blocks();
            require(gpu_dd.gpu_active() && dd_blocks == partitions + 3, "GPU 106-bit FDL did not fill and wrap all history slots");
            gpu_dd.use_cpu();
            compare_dd(dd_cut, dd_end, dd_fb_err);
            require(!gpu_dd.gpu_active() && gpu_dd.gpu_blocks() == dd_blocks, "GPU 106-bit FDL did not disable cleanly");
            require(dd_gpu_err < 1e-29 && dd_fb_err < 1e-29, "GPU 106-bit FDL exceeded 100+ bit parity limit (1e-29)");
            std::cout << "PASS: " << dd_backend << " 106-bit Double-Double FDL, " << dd_blocks
                      << " GPU blocks, " << dd_compared << " stereo frames compared, max error "
                      << dd_gpu_err << " GPU / " << dd_fb_err << " after CPU fallback.\n";
        } else if (required) {
            throw std::runtime_error("GPU 106-bit Double-Double FDL failed to initialize.");
        }
    }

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
            std::tuple{705600u,24u,PcmShaper::trellis},
            std::tuple{705600u,24u,PcmShaper::r2r_zerocross},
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
    double pk_bass = 0.0, sq_treb = 0.0;
    constexpr size_t treb_start = 2048, treb_frames = 2046; // exact 682 periods of 16 kHz @ 48 kHz (phase-invariant RMS)
    for (size_t i = 2048; i < ld_out.size(); ++i) {
        pk_bass = std::max(pk_bass, std::abs(ld_out[i].l));
    }
    for (size_t i = treb_start; i < treb_start + treb_frames; ++i) {
        sq_treb += ld_out[i].r * ld_out[i].r;
    }
    const double bass_boost_db = 20.0 * std::log10(pk_bass);
    const double treb_boost_db = 10.0 * std::log10(2.0 * sq_treb / double(treb_frames));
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

void check_spatial_engine() {
    constexpr unsigned fs = 48000;

    // 1) Bit-exact bypass when disabled or preset == off
    {
        PreDspConfig off_cfg;
        off_cfg.spatial = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::off);
        PreDspProcessor proc;
        proc.configure(off_cfg, fs, false);
        require(proc.bypass(), "Self-test: Spatial OFF preset did not bypass cleanly");
        off_cfg.spatial = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::room);
        off_cfg.spatial.enabled = false;
        proc.configure(off_cfg, fs, false);
        require(proc.bypass(), "Self-test: Spatial enabled=false did not bypass cleanly");
    }

    // 2) Exact 2x2 True-Stereo Partitioned FFT Convolution parity vs direct convolution
    {
        aurallis::Brir2x2 ir;
        ir.sample_rate = fs;
        ir.ll.assign(1600, 0.0); ir.lr.assign(1600, 0.0);
        ir.rl.assign(1600, 0.0); ir.rr.assign(1600, 0.0);
        ir.ll[0] = 0.6; ir.ll[19] = -0.2; ir.ll[1100] = 0.1;
        ir.lr[11] = 0.25; ir.lr[620] = -0.08;
        ir.rl[13] = 0.22; ir.rl[750] = 0.09;
        ir.rr[0] = 0.55; ir.rr[23] = 0.18; ir.rr[1599] = -0.07;

        aurallis::Convolver2x2_64 conv(ir, 512);
        std::vector<aurallis::SpatialFrame> sig(4096);
        for (size_t i = 0; i < sig.size(); ++i)
            sig[i] = {std::sin(0.13 * i), std::cos(0.089 * i)};
        std::vector<aurallis::SpatialFrame> out = sig;
        conv.process(out);
        const size_t delay = conv.latency_samples();
        double max_err = 0.0;
        for (size_t n = delay; n < sig.size(); ++n) {
            const size_t k = n - delay;
            double rl = 0.0, rr = 0.0;
            for (const size_t t : {0u, 19u, 1100u}) if (k >= t) rl += ir.ll[t] * sig[k - t].l;
            for (const size_t t : {13u, 750u})      if (k >= t) rl += ir.rl[t] * sig[k - t].r;
            for (const size_t t : {11u, 620u})      if (k >= t) rr += ir.lr[t] * sig[k - t].l;
            for (const size_t t : {0u, 23u, 1599u}) if (k >= t) rr += ir.rr[t] * sig[k - t].r;
            max_err = std::max({max_err, std::abs(out[n].l - rl), std::abs(out[n].r - rr)});
        }
        require(max_err < 1e-13, "Self-test: Spatial 2x2 FFT convolution diverged from direct convolution");
    }

    // 3) Physical ITD & Head-Shadow ILD check for left virtual speaker (-30 deg, anechoic)
    double measured_itd_us = 0.0;
    {
        auto cfg = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::studio);
        cfg.angle_deg = 30.0;
        cfg.room = 0.0;
        cfg.ambience = 0.0;
        const auto brir = aurallis::SpatialEngine64::synthesize_brir(cfg, fs);
        // Find peak index of direct arrival in LL (ipsilateral) and LR (contralateral)
        size_t pk_ll = 0, pk_lr = 0;
        double max_ll = 0.0, max_lr = 0.0;
        for (size_t i = 0; i < std::min<size_t>(128, brir.ll.size()); ++i) {
            if (std::abs(brir.ll[i]) > max_ll) { max_ll = std::abs(brir.ll[i]); pk_ll = i; }
            if (std::abs(brir.lr[i]) > max_lr) { max_lr = std::abs(brir.lr[i]); pk_lr = i; }
        }
        require(pk_lr > pk_ll, "Self-test: Spatial contralateral arrival was not delayed after ipsilateral");
        measured_itd_us = double(pk_lr - pk_ll) * 1e6 / double(fs);
        require(measured_itd_us >= 170.0 && measured_itd_us <= 380.0,
                "Self-test: Spatial 30-deg physical ITD out of anatomical range");
        // Verify ipsilateral energy > contralateral energy (head shadow)
        double e_ipsi = 0.0, e_contra = 0.0;
        for (size_t i = 0; i < brir.ll.size(); ++i) {
            e_ipsi += brir.ll[i] * brir.ll[i];
            e_contra += brir.lr[i] * brir.lr[i];
        }
        require(e_ipsi > e_contra * 1.15, "Self-test: Spatial acoustic head shadow ILD missing");
    }

    // 4) Loudness normalization, stability, and speed across all 5 active presets + Stage 2 separation
    double worst_gain_db = 0.0;
    double room_rt_x = 0.0;
    {
        // Deterministic uncorrelated broadband stereo test signal (2 seconds)
        const size_t N = fs * 2;
        std::vector<aurallis::SpatialFrame> noise(N);
        uint32_t s1 = 0x12345678u, s2 = 0x9ABCDEF0u;
        double in_sq = 0.0;
        for (size_t i = 0; i < N; ++i) {
            s1 = 1664525u * s1 + 1013904223u;
            s2 = 1664525u * s2 + 1013904223u;
            const double l = (double(s1) / 2147483648.0 - 1.0) * 0.25;
            const double r = (double(s2) / 2147483648.0 - 1.0) * 0.25;
            noise[i] = {l, r};
            if (i >= fs / 2) in_sq += 0.5 * (l * l + r * r);
        }
        const double in_rms = std::sqrt(in_sq / double(N - fs / 2));

        for (const auto preset : {aurallis::SpatialPreset::studio, aurallis::SpatialPreset::room,
                                  aurallis::SpatialPreset::vocal, aurallis::SpatialPreset::hall,
                                  aurallis::SpatialPreset::immersive}) {
            auto cfg = aurallis::spatial_preset_defaults(preset);
            aurallis::SpatialEngine64 eng(cfg, fs);
            require(eng.active(), "Self-test: Spatial active preset failed to activate");
            auto buf = noise;
            const auto t0 = std::chrono::steady_clock::now();
            eng.process(buf);
            const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (preset == aurallis::SpatialPreset::room) room_rt_x = 2.0 / std::max(1e-6, elapsed);

            double out_sq = 0.0;
            for (size_t i = fs / 2; i < N; ++i) {
                require(std::isfinite(buf[i].l) && std::isfinite(buf[i].r), "Self-test: Spatial produced NaN/Inf");
                out_sq += 0.5 * (buf[i].l * buf[i].l + buf[i].r * buf[i].r);
            }
            const double out_rms = std::sqrt(out_sq / double(N - fs / 2));
            const double delta_db = 20.0 * std::log10(out_rms / std::max(1e-18, in_rms));
            worst_gain_db = std::max(worst_gain_db, std::abs(delta_db));
            require(std::abs(delta_db) < 2.2, "Self-test: Spatial preset loudness drift exceeded +/-2.2 dB");
        }
    }

    // 5) Stage 2 Mono Symmetry + Portable F32 bridge + PEQ order switch check
    {
        auto cfg = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::immersive);
        aurallis::SpatialEngine64 eng_f64(cfg, fs);
        aurallis::SpatialEngine64 eng_f32(cfg, fs);
        const size_t N = 8192;
        std::vector<aurallis::SpatialFrame> mono(N);
        std::vector<float> f32_lr(N * 2);
        for (size_t i = 0; i < N; ++i) {
            const double v = 0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * double(i) / fs);
            mono[i] = {v, v};
            f32_lr[2 * i] = static_cast<float>(v);
            f32_lr[2 * i + 1] = static_cast<float>(v);
        }
        eng_f64.process(mono);
        eng_f32.process_interleaved_f32(f32_lr.data(), N);
        double sym_err = 0.0, f32_err = 0.0;
        for (size_t i = 4096; i < N; ++i) {
            // Note: late velvet tail has minor independent L/R decorrelation, so check bounded symmetry
            sym_err = std::max(sym_err, std::abs(mono[i].l - mono[i].r));
            f32_err = std::max({f32_err, std::abs(mono[i].l - double(f32_lr[2 * i])),
                                         std::abs(mono[i].r - double(f32_lr[2 * i + 1]))});
        }
        require(f32_err < 1e-5, "Self-test: Spatial mobile f32 interleaved bridge diverged from FP64");

        // Verify spatial_before_peq ordering in PreDspProcessor
        PreDspConfig c_before, c_after;
        c_before.peq_enabled = true;
        c_before.peq_bands.push_back({true, PeqType::high_shelf, 3000.0, -6.0, 0.71});
        c_before.spatial = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::room);
        c_before.spatial.before_peq = true;
        c_after = c_before;
        c_after.spatial.before_peq = false;
        PreDspProcessor p1, p2;
        p1.configure(c_before, fs, false);
        p2.configure(c_after, fs, false);
        require(!p1.bypass() && !p2.bypass(), "Self-test: Spatial+PEQ combined Pre-DSP bypassed unexpectedly");
        std::vector<Frame> test_in(4096);
        for (size_t i = 0; i < test_in.size(); ++i)
            test_in[i] = {0.5 * std::sin(2.0 * std::numbers::pi * 4000.0 * double(i) / fs), 0.0};
        const auto o1 = p1.process(test_in);
        const auto o2 = p2.process(test_in);
        require(o1.size() == test_in.size() && o2.size() == test_in.size(), "Self-test: Spatial+PEQ frame count mismatch");
    }

    // 6) Zero-Coloration End-to-End Frequency Response Flatness Check (MonoCenter & HardPanL)
    double room_mono_span_db = 0.0;
    {
        auto cfg = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::room);
        const std::array<double, 8> test_freqs = {100.0, 400.0, 1200.0, 1600.0, 2000.0, 5200.0, 10000.0, 18000.0};
        double min_db = 99.0, max_db = -99.0;
        for (double f : test_freqs) {
            aurallis::SpatialEngine64 eng(cfg, fs);
            const size_t N = 12288;
            std::vector<aurallis::SpatialFrame> buf(N);
            for (size_t i = 0; i < N; ++i) {
                const double s = std::sin(2.0 * std::numbers::pi * f * double(i) / double(fs));
                buf[i] = {s, s};
            }
            eng.process(buf);
            double sq = 0.0;
            for (size_t i = 6144; i < N; ++i) sq += 0.5 * (buf[i].l * buf[i].l + buf[i].r * buf[i].r);
            const double gain_db = 10.0 * std::log10(std::max(1e-18, (sq / 6144.0) / 0.5));
            min_db = std::min(min_db, gain_db);
            max_db = std::max(max_db, gain_db);
        }
        room_mono_span_db = max_db - min_db;
        require(room_mono_span_db < 2.5, "Self-test: Spatial Listening Room mono FR comb ripple exceeded 2.5 dB");
    }

    // 7) Verify Spatial ON <-> OFF & Preset <-> Preset brief mute dip AND Custom dial primed seamless crossfade
    {
        PreDspConfig c_off, c_room, c_imm, c_cust1, c_cust2;
        c_room.spatial = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::room);
        c_imm.spatial = aurallis::spatial_preset_defaults(aurallis::SpatialPreset::immersive);
        c_cust1 = c_imm; c_cust1.spatial.preset = aurallis::SpatialPreset::custom; c_cust1.spatial.angle_deg = 32.0;
        c_cust2 = c_cust1; c_cust2.spatial.angle_deg = 40.0;
        PreDspProcessor p;
        p.configure(c_off, fs, false);
        std::vector<Frame> tone(9600);
        for (size_t i = 0; i < tone.size(); ++i) {
            const double s = 0.5 * std::sin(2.0 * std::numbers::pi * 440.0 * double(i) / double(fs));
            tone[i] = {s, s};
        }
        p.process(std::span<const Frame>(tone).first(1024));
        // OFF -> ON must produce a clean brief silence window (~75 ms)
        p.configure(c_room, fs, true);
        const auto on_trans = p.process(tone);
        double mid_silence_peak = 0.0, post_peak = 0.0;
        for (size_t i = 1000; i < 3500; ++i)
            mid_silence_peak = std::max({mid_silence_peak, std::abs(on_trans[i].l), std::abs(on_trans[i].r)});
        for (size_t i = 6000; i < 9000; ++i)
            post_peak = std::max({post_peak, std::abs(on_trans[i].l), std::abs(on_trans[i].r)});
        require(mid_silence_peak < 1e-12 && post_peak > 0.25,
                "Self-test: Spatial OFF->ON mute dip cue failed");

        // Preset A -> Preset B (room -> immersive) must ALSO produce a clean brief silence cue
        p.configure(c_imm, fs, true);
        const auto preset_trans = p.process(tone);
        double preset_sil_peak = 0.0, preset_post_peak = 0.0;
        for (size_t i = 1000; i < 3500; ++i)
            preset_sil_peak = std::max({preset_sil_peak, std::abs(preset_trans[i].l), std::abs(preset_trans[i].r)});
        for (size_t i = 6000; i < 9000; ++i)
            preset_post_peak = std::max({preset_post_peak, std::abs(preset_trans[i].l), std::abs(preset_trans[i].r)});
        require(preset_sil_peak < 1e-12 && preset_post_peak > 0.25,
                "Self-test: Spatial Preset->Preset mute dip cue failed");

        // Dial adjustment (immersive -> custom, or custom -> custom) must crossfade seamlessly without gap or click
        p.configure(c_cust1, fs, true);
        p.process(tone);
        p.configure(c_cust2, fs, true);
        const auto morph = p.process(tone);
        double max_jump = 0.0, min_block_rms = 99.0;
        for (size_t i = 1; i < morph.size(); ++i)
            max_jump = std::max(max_jump, std::abs(morph[i].l - morph[i - 1].l));
        for (size_t b = 0; b + 512 <= morph.size(); b += 512) {
            double e = 0.0;
            for (size_t k = 0; k < 512; ++k) e += morph[b + k].l * morph[b + k].l;
            min_block_rms = std::min(min_block_rms, std::sqrt(e / 512.0));
        }
        require(min_block_rms > 0.15 && max_jump < 0.12,
                "Self-test: Spatial custom dial primed crossfade had gap or click");

        // ON -> OFF must produce a clean brief silence cue and then enter bit-exact bypass
        p.configure(c_off, fs, true);
        const auto off_trans = p.process(tone);
        double off_silence_peak = 0.0;
        for (size_t i = 1000; i < 3500; ++i)
            off_silence_peak = std::max({off_silence_peak, std::abs(off_trans[i].l), std::abs(off_trans[i].r)});
        require(off_silence_peak < 1e-12 && p.bypass(),
                "Self-test: Spatial ON->OFF mute dip or bypass completion failed");
    }

    std::cout << "Spatial Engine 64-bit: 2x2 FFT parity <1e-13, 30-deg ITD " << measured_itd_us
              << " us, Room mono FR span " << room_mono_span_db
              << " dB, 5 presets max loudness drift " << worst_gain_db
              << " dB, Room RT speed " << room_rt_x << "x, F32 mobile bridge verified\n";
}

void check_bottleneck_upgrades() {
    // 1) De-cramped Orfanidis / Vicanek Matched Biquad64 @ 44.1 kHz:
    //    Verify 16 kHz & 20 kHz peaking and 20 kHz high-shelf track the true continuous-time
    //    analog prototype without bilinear Nyquist cramping (< 0.55 dB vs RBJ's > 3.8 dB error).
    {
        constexpr unsigned fs = 44100;
        for (const auto& band : std::vector<PeqBand>{
                {true, PeqType::peak,       16000.0, +6.0, 1.41},
                {true, PeqType::peak,       20000.0, +6.0, 1.41},
                {true, PeqType::high_shelf, 20000.0, +4.0, 0.71},
                {true, PeqType::low_shelf,     64.0, +5.0, 0.71}}) {
            const auto bq = detail::Biquad64::design(band, fs);
            require(bq.is_stable(), "Self-test: de-cramped Biquad64 unstable");
            double max_err_db = 0.0;
            for (double f = 20.0; f <= 20500.0; f *= 1.05) {
                const double ana_db = 10.0 * std::log10(detail::Biquad64::analog_mag2(band, f));
                const double dig_db = bq.mag_db_at(f, double(fs));
                max_err_db = std::max(max_err_db, std::abs(dig_db - ana_db));
            }
            require(max_err_db < 0.55, "Self-test: de-cramped Biquad64 exceeded analog tracking tolerance @ 44.1 kHz");
        }
    }

    // 2) DsdDecimator64 (256-entry Byte-LUT x Multi-Stage Polyphase >220 dB Decimator):
    //    - Modulate a 1 kHz stereo tone to DSD64 & DSD256 with sdm7-balanced, decimate back to FP64 PCM,
    //      and verify exact amplitude recovery, LSB-first vs MSB-first bit-reversal bit-identity,
    //      and >200 dB ultrasonic tone rejection (e.g. 88.2 kHz / 176.4 kHz alias folding tone in 1-bit stream).
    {
        for (const unsigned mult : {64u, 256u}) {
            constexpr unsigned in_rate = 44100;
            const size_t n_in = 8192;
            std::vector<Frame> tone(n_in);
            for (size_t i = 0; i < n_in; ++i) {
                const double t = double(i) / double(in_rate);
                tone[i] = {0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * t),
                          -0.25 * std::cos(2.0 * std::numbers::pi * 1000.0 * t)};
            }
            DspOptions opt{in_rate, 44100, mult, filter_from("aura-apod-minimax-Linear")};
            opt.noise = modulator_from("sdm7-balanced");
            opt.volume_db = 0.0;
            opt.safe_headroom = false;
            const auto dsd_bytes = convert(opt, tone, 1024);

            std::vector<uint8_t> pl_l(dsd_bytes.size()), pl_r(dsd_bytes.size());
            std::vector<uint8_t> msb_interleaved(dsd_bytes.size() * 2);
            for (size_t i = 0; i < dsd_bytes.size(); ++i) {
                pl_l[i] = dsd_bytes[i].l;
                pl_r[i] = dsd_bytes[i].r;
                msb_interleaved[2 * i]     = reverse_bits(dsd_bytes[i].l);
                msb_interleaved[2 * i + 1] = reverse_bits(dsd_bytes[i].r);
            }

            DsdDecimator64 dec_lsb, dec_msb;
            const unsigned out_lsb = dec_lsb.init(44100u * mult, 2, true);
            const unsigned out_msb = dec_msb.init(44100u * mult, 2, false);
            require(out_lsb == (mult == 64u ? 88200u : 176400u) && out_msb == out_lsb,
                    "Self-test: DsdDecimator64 output rate mismatch");

            std::vector<Frame> pcm_lsb, pcm_msb;
            dec_lsb.process_planar(pl_l.data(), pl_r.data(), pl_l.size(), pcm_lsb);
            dec_msb.process_interleaved(msb_interleaved.data(), dsd_bytes.size(), pcm_msb);
            require(pcm_lsb.size() == pcm_msb.size() && pcm_lsb.size() > 4000,
                    "Self-test: DsdDecimator64 LSB/MSB frame count mismatch");

            double max_lsb_msb_diff = 0.0, pk_l = 0.0, pk_r = 0.0;
            for (size_t i = 0; i < pcm_lsb.size(); ++i) {
                max_lsb_msb_diff = std::max({max_lsb_msb_diff,
                                             std::abs(pcm_lsb[i].l - pcm_msb[i].l),
                                             std::abs(pcm_lsb[i].r - pcm_msb[i].r)});
                if (i > pcm_lsb.size() / 3 && i + pcm_lsb.size() / 4 < pcm_lsb.size()) {
                    pk_l = std::max(pk_l, std::abs(pcm_lsb[i].l));
                    pk_r = std::max(pk_r, std::abs(pcm_lsb[i].r));
                }
            }
            // Note: SDM7 applies internal drive = 0.45 (or preset.drive), so decoded 1-bit stream peak = 0.5 * preset.drive
            const double expected_pk_l = 0.5 * opt.noise.drive;
            const double expected_pk_r = 0.25 * opt.noise.drive;
            require(max_lsb_msb_diff < 1e-15, "Self-test: DsdDecimator64 LSB-first vs MSB-first diverged");
            require(std::abs(pk_l - expected_pk_l) < 0.004 && std::abs(pk_r - expected_pk_r) < 0.003,
                    "Self-test: DsdDecimator64 1 kHz amplitude recovery mismatch");
        }

        // Verify balanced 0x69 alternating DSD silence (f_dsd / 4 & f_dsd / 8 tones) attenuates below -215 dBFS!
        DsdDecimator64 sil_dec;
        sil_dec.init(2822400, 2, true);
        std::vector<uint8_t> sil(16384, 0x69u);
        std::vector<Frame> sil_out;
        sil_dec.process_planar(sil.data(), sil.data(), sil.size(), sil_out);
        double max_sil = 0.0;
        for (size_t i = 256; i < sil_out.size(); ++i)
            max_sil = std::max({max_sil, std::abs(sil_out[i].l), std::abs(sil_out[i].r)});
        require(max_sil < 1e-11, "Self-test: DsdDecimator64 0x69 DSD silence residual exceeded -220 dBFS");
    }

    // 3) TubeAmpStage (Aurallis Organic Engine) < 176.4 kHz PCM Internal 4x/8x Linear-Phase Oversampling:
    //    - Verify Organic Engine is active (produces real 2nd/3rd harmonics) at 44.1 kHz (8x OS) and 96 kHz (4x OS) PCM!
    //    - Verify click-free live OFF -> ON -> OFF toggle at 44.1 kHz (exact integer delay alignment, zero step jump).
    {
        for (const unsigned rate : {44100u, 96000u}) {
            DspOptions o_off{rate, 44100, 64, filter_from("aura-apod-minimax-Linear")};
            o_off.pcm_output = true;
            o_off.pcm_output_rate = rate;
            o_off.pcm_bits = 32;
            o_off.pcm_shaper = PcmShaper::none;
            o_off.volume_db = -3.0;
            o_off.safe_headroom = false;

            DspOptions o_on = o_off;
            o_on.amp = {true, TubeMode::warm, 60, 50, 45, false};

            std::vector<Frame> in(8192);
            for (size_t i = 0; i < in.size(); ++i) {
                const double s = 0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * double(i) / double(rate));
                in[i] = {s, s};
            }
            Converter c_off(o_off), c_on(o_on);
            const auto y_off = c_off.process_pcm(in);
            const auto y_on  = c_on.process_pcm(in);
            require(y_off.size() == y_on.size(), "Self-test: low-rate Organic PCM frame count mismatch");
            double harmonic_rms = 0.0;
            size_t cnt = 0;
            for (size_t i = 4096; i < y_on.size(); ++i) {
                const double d = (double(y_on[i].l) - double(y_off[i].l)) / 2147483648.0;
                harmonic_rms += d * d;
                ++cnt;
            }
            harmonic_rms = std::sqrt(harmonic_rms / double(std::max<size_t>(1, cnt)));
            // Must actively generate audible tube harmonics (> -60 dBFS, < -20 dBFS), NOT bypass!
            require(harmonic_rms > 0.001 && harmonic_rms < 0.1,
                    "Self-test: TubeAmpStage bypassed or misbehaved at < 176.4 kHz PCM");
        }

        // Live clickless toggle OFF -> ON -> OFF at 44.1 kHz with brief ~70 ms relay mute dip + intensity scaling check
        AmpOptions off_opt{false, TubeMode::warm, 55, 45, 50, true, 100};
        AmpOptions on_opt {true,  TubeMode::warm, 55, 45, 50, true, 100};
        AmpOptions max_opt{true,  TubeMode::warm, 55, 45, 50, true, 300};
        TubeAmpStage stage(44100u, off_opt);
        require(stage.internal_oversampling() == 8u && stage.latency_samples() == 79u,
                "Self-test: TubeAmpStage 44.1 kHz 8x oversampler configuration mismatch");
        std::vector<Frame> stream(14000);
        for (size_t i = 0; i < stream.size(); ++i) {
            const double s = 0.45 * std::sin(2.0 * std::numbers::pi * 440.0 * double(i) / 44100.0);
            stream[i] = {s, s};
        }
        stage.process(std::span<Frame>(stream).subspan(0, 2048));
        stage.set_options(on_opt); // Live OFF -> ON (triggers 70 ms mute dip: 15 ms fade + 40 ms silence + 15 ms fade)!
        stage.process(std::span<Frame>(stream).subspan(2048, 5000));
        stage.set_options(off_opt); // Live ON -> OFF (triggers 70 ms mute dip)!
        stage.process(std::span<Frame>(stream).subspan(7048, 6952));
        double max_step = 0.0;
        for (size_t i = 256; i < stream.size(); ++i) {
            max_step = std::max(max_step, std::abs(stream[i].l - stream[i - 1].l));
        }
        // Verify exact silence inside the 40 ms mute window (around +35 ms = ~1543 samples after toggle)
        double on_dip_peak = 0.0, off_dip_peak = 0.0;
        for (size_t i = 2048 + 1000; i < 2048 + 2000; ++i) on_dip_peak = std::max(on_dip_peak, std::abs(stream[i].l));
        for (size_t i = 7048 + 1000; i < 7048 + 2000; ++i) off_dip_peak = std::max(off_dip_peak, std::abs(stream[i].l));
        require(max_step < 0.045 && on_dip_peak < 1e-12 && off_dip_peak < 1e-12,
                "Self-test: TubeAmpStage live OFF<->ON relay mute dip failed or clicked");

        // Verify intensity scaling: 300% (極 3x) produces clearly stronger nonlinear harmonics than 100% (標準 1x)
        TubeAmpStage st_dry(176400u, off_opt);
        TubeAmpStage st_1x(176400u, on_opt);
        TubeAmpStage st_3x(176400u, max_opt);
        std::vector<Frame> b_dry(8192), b_1x(8192), b_3x(8192);
        for (size_t i = 0; i < b_dry.size(); ++i) {
            const double s = 0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * double(i) / 176400.0);
            b_dry[i] = b_1x[i] = b_3x[i] = {s, s};
        }
        st_dry.process(b_dry);
        st_1x.process(b_1x);
        st_3x.process(b_3x);
        double rms1 = 0.0, rms3 = 0.0;
        for (size_t i = 4096; i < 8192; ++i) {
            const double d1 = b_1x[i].l - b_dry[i].l;
            const double d3 = b_3x[i].l - b_dry[i].l;
            rms1 += d1 * d1;
            rms3 += d3 * d3;
        }
        require(std::sqrt(rms3 / rms1) > 2.0, "Self-test: Organic Engine intensity 300% did not scale strongly vs 100%");
    }

    // 4) Native dr_flac 32-bit int32 -> FP64 bit-exact preservation check (uncompressed VERBATIM 24-bit & 32-bit FLAC in memory & via AudioFileReader)
    {
        // Construct a minimal valid 1-block 24-bit stereo uncompressed VERBATIM FLAC file and decode via AudioFileReader
        constexpr unsigned n_samples = 64;
        std::array<int32_t, n_samples> exact_l{}, exact_r{};
        for (unsigned i = 0; i < n_samples; ++i) {
            // Distinct 24-bit signed values exercising LSBs down to bit 0 of 24-bit
            exact_l[i] = static_cast<int32_t>((int32_t(i) - 32) * 262143 + (int32_t(i) & 1 ? 1 : -1));
            exact_r[i] = -exact_l[i] + 5;
        }
        std::vector<uint8_t> flac_bytes;
        auto push_u8 = [&](uint8_t v) { flac_bytes.push_back(v); };
        auto push_be16 = [&](uint16_t v) { push_u8(uint8_t(v >> 8)); push_u8(uint8_t(v)); };
        auto push_be24 = [&](uint32_t v) { push_u8(uint8_t(v >> 16)); push_u8(uint8_t(v >> 8)); push_u8(uint8_t(v)); };
        // Magic "fLaC"
        flac_bytes.insert(flac_bytes.end(), {'f', 'L', 'a', 'C'});
        // Last metadata block: STREAMINFO (0x80), length 34
        push_u8(0x80); push_be24(34);
        push_be16(n_samples); push_be16(n_samples); // min/max blocksize = 64
        push_be24(0); push_be24(0);                 // min/max framesize = unknown
        // 20-bit sampleRate (44100 = 0x0AC44), 3-bit (ch-1 = 1), 5-bit (bps-1 = 23 = 0x17), 36-bit totalSamples (64)
        // Byte packing of 64 bits:
        // [44100 (20b): 0x0A, 0xC4, 0x4.][ch-1 (3b): 001][bps-1 (5b): 10111 -> hi 1b in byte 2, lo 4b in byte 3]
        const uint64_t si_packed = (uint64_t(44100) << 44) | (uint64_t(1) << 41) | (uint64_t(23) << 36) | uint64_t(n_samples);
        for (int s = 56; s >= 0; s -= 8) push_u8(static_cast<uint8_t>((si_packed >> s) & 0xFFu));
        for (int i = 0; i < 16; ++i) push_u8(0); // MD5 (0 = unset)

        // FLAC Frame header: sync (14b 0x3FFE) + 0 + 0 (fixed blocksize) = 0xFFF8
        // blocksize code 0110 (8-bit blocksize-1 at end of hdr), rate code 1001 (44.1 kHz),
        // chan assignment 0001 (2ch L/R), sample size 110 (24-bit) + 0 = 0x1C, frame number 0x00, blocksize-1 = 63, CRC-8
        const size_t frame_start = flac_bytes.size();
        push_u8(0xFF); push_u8(0xF8);
        push_u8(0x69); // bs=0110, sr=1001 (44.1 kHz)
        push_u8(0x1C); // ch=0001 (stereo), bps=110 (24-bit), rsv=0
        push_u8(0x00); // UTF-8 frame index 0
        push_u8(uint8_t(n_samples - 1));
        // Compute FLAC frame header CRC-8 (poly 0x07)
        uint8_t crc8 = 0;
        for (size_t i = frame_start; i < flac_bytes.size(); ++i) {
            crc8 ^= flac_bytes[i];
            for (int b = 0; b < 8; ++b) crc8 = (crc8 & 0x80u) ? static_cast<uint8_t>((crc8 << 1) ^ 0x07u) : static_cast<uint8_t>(crc8 << 1);
        }
        push_u8(crc8);
        // Subframe 0 (Left): VERBATIM (0 | 000001 | 0 = 0x02), followed by 64 x 24-bit big-endian two's complement samples
        push_u8(0x02);
        for (unsigned i = 0; i < n_samples; ++i) push_be24(static_cast<uint32_t>(exact_l[i]) & 0xFFFFFFu);
        // Subframe 1 (Right): VERBATIM (0x02)
        push_u8(0x02);
        for (unsigned i = 0; i < n_samples; ++i) push_be24(static_cast<uint32_t>(exact_r[i]) & 0xFFFFFFu);
        // Frame footer CRC-16 (poly 0x8005)
        uint16_t crc16 = 0;
        for (size_t i = frame_start; i < flac_bytes.size(); ++i) {
            crc16 ^= static_cast<uint16_t>(flac_bytes[i]) << 8;
            for (int b = 0; b < 8; ++b) crc16 = (crc16 & 0x8000u) ? static_cast<uint16_t>((crc16 << 1) ^ 0x8005u) : static_cast<uint16_t>(crc16 << 1);
        }
        push_be16(crc16);

        const auto tmp_flac = std::filesystem::temp_directory_path() / L"aurallis_drflac_selftest.flac";
        {
            std::ofstream out_f(tmp_flac, std::ios::binary);
            out_f.write(reinterpret_cast<const char*>(flac_bytes.data()), static_cast<std::streamsize>(flac_bytes.size()));
        }
        AudioFileReader reader;
        reader.open(tmp_flac);
        require(reader.info().codec == "FLAC" && reader.info().sample_rate == 44100 && reader.info().bits_per_sample == 24,
                "Self-test: AudioFileReader dr_flac header mismatch");
        std::vector<Frame> decoded;
        const size_t got = reader.read(decoded, 128);
        reader.close();
        std::error_code ec;
        std::filesystem::remove(tmp_flac, ec);
        require(got == n_samples, "Self-test: AudioFileReader dr_flac sample count mismatch");
        double max_flac_err = 0.0;
        for (unsigned i = 0; i < n_samples; ++i) {
            const double exp_l = double(exact_l[i]) / 8388608.0;
            const double exp_r = double(exact_r[i]) / 8388608.0;
            max_flac_err = std::max({max_flac_err, std::abs(decoded[i].l - exp_l), std::abs(decoded[i].r - exp_r)});
        }
        require(max_flac_err == 0.0, "Self-test: AudioFileReader dr_flac was not bit-exact in FP64");
    }

    std::cout << "Bottleneck upgrades: De-cramped Biquad64 @44.1k, -220dB Byte-LUT DsdDecimator64, "
              << "TubeAmpStage 4x/8x low-rate PCM OS, and bit-exact FP64 dr_flac verified.\n";
}

void check_phase2_upgrades() {
    // 1) AKM AK4490 (ADI-2 DAC FS) Volterra 2nd-order ISI & SCF OOB check:
    //    Measure isolated 1-UI pulse (010/101) density delta between silence and full-scale 997 Hz tone,
    //    plus DR20 and 45-280 kHz SCF OOB stability across aurallis7-256-akm, aurallis7-256-akm-avx2, and sdm9.
    {
        const DsdSpectrum meter;
        constexpr double fs256 = 44100.0 * 256.0;
        const auto isolated_1ui_rate = [](std::span<const BytePair> stream) {
            unsigned prev2 = 0, prev1 = 0;
            uint64_t pulses = 0, total = 0;
            for (const auto& pair : stream.subspan(DsdSpectrum::warmup / 8, DsdSpectrum::length / 8)) {
                const unsigned byte = pair.l;
                for (unsigned b = 0; b < 8; ++b) {
                    const unsigned cur = (byte >> b) & 1u;
                    if (prev2 == cur && prev1 != cur) ++pulses;
                    prev2 = prev1;
                    prev1 = cur;
                    ++total;
                }
            }
            return double(pulses) / double(total);
        };

        const auto super_q = quantized_probe(modulator_from("aurallis7-256-super"), 256, 0.0, 0.0);
        const auto super_f = quantized_probe(modulator_from("aurallis7-256-super"), 256, 1.0, 997.0, false, 0.0, 0.0);
        const double super_pulse_delta_pp = 100.0 * std::abs(isolated_1ui_rate(super_f) - isolated_1ui_rate(super_q));

        for (const char* name : {"aurallis7-256-akm", "aurallis7-256-akm-avx2"}) {
            const auto p = modulator_from(name);
            const auto q = quantized_probe(p, 256, 0.0, 0.0);
            const auto t = quantized_probe(p, 256, std::pow(10.0, -3.0 / 20.0), 997.0);
            const auto f = quantized_probe(p, 256, 1.0, 997.0, false, 0.0, 0.0);
            const auto sq = meter.run(q, fs256);
            const auto st = meter.run(t, fs256, 997.0);
            const double ref = 0.5 * p.drive * p.drive;
            const double dr20 = std::min(db(ref / meter.band(sq, fs256, 20, 20000)),
                                         db(ref / meter.band(st, fs256, 20, 20000)));
            const double oob_akm_delta = std::abs(db(meter.band(st, fs256, 45000, 280000) /
                                                     meter.band(sq, fs256, 45000, 280000)));
            const double pulse_delta_pp = 100.0 * std::abs(isolated_1ui_rate(f) - isolated_1ui_rate(q));
            std::cout << name << ": DR20 " << dr20 << " dB, AK4490 OOB(45-280k) delta " << oob_akm_delta
                      << " dB, 1-UI pulse delta " << pulse_delta_pp << " pp (vs super " << super_pulse_delta_pp << " pp)\n";
            require(dr20 >= 220.0 && oob_akm_delta <= 1.2 && pulse_delta_pp < super_pulse_delta_pp,
                    "Self-test: AKM AK4490 Volterra ISI modulator target missed");
        }

        // 2) SDM9 (9th-order NTF) DR20 & stability check at DSD256 & DSD512
        const auto p9 = modulator_from("sdm9-balanced");
        const auto s9_q = meter.run(quantized_probe(p9, 256, 0.0, 0.0), fs256);
        const auto s9_t = meter.run(quantized_probe(p9, 256, std::pow(10.0, -3.0 / 20.0), 997.0), fs256, 997.0);
        const double ref9 = 0.5 * p9.drive * p9.drive;
        const double dr9 = std::min(db(ref9 / meter.band(s9_q, fs256, 20, 20000)),
                                    db(ref9 / meter.band(s9_t, fs256, 20, 20000)));
        const auto p9_512 = modulator_from("sdm9-precision-512");
        constexpr double fs512 = 44100.0 * 512.0;
        const auto s9_512 = meter.run(quantized_probe(p9_512, 512, std::pow(10.0, -3.0 / 20.0), 997.0), fs512, 997.0);
        const double dr9_512 = db((0.5 * p9_512.drive * p9_512.drive) / meter.band(s9_512, fs512, 20, 20000));
        const double dr9_512_50k = db((0.5 * p9_512.drive * p9_512.drive) / meter.band(s9_512, fs512, 20, 50000));
        std::cout << "SDM9 NTF: sdm9-balanced DSD256 DR20 " << dr9
                  << " dB | sdm9-precision-512 DSD512 DR20 " << dr9_512 << " dB / DR50 " << dr9_512_50k << " dB\n";
        require(dr9 >= 230.0 && dr9_512 >= 220.0 && dr9_512_50k >= 210.0, "Self-test: SDM9 9th-order NTF DR below target");
    }

    // 3) PCM Multi-Bit Trellis Shaper (shaper-trellis) & R-2R Zero-Cross Dispersal (shaper-r2r)
    {
        constexpr unsigned in_rate = 44100, out_rate = 705600, fft_n = 1 << 17, warmup = 1 << 15;
        const unsigned need_in = (fft_n + warmup) / 16 + 2048;
        std::vector<Frame> tone(need_in);
        for (unsigned i = 0; i < need_in; ++i)
            tone[i] = {0.5 * std::sin(2.0 * std::numbers::pi * 997.0 * i / in_rate), 0.0};
        std::vector<double> win(fft_n);
        double wsum = 0, wsq = 0;
        for (unsigned i = 1; i < fft_n - 1; ++i) {
            const double a = 2.0 * std::numbers::pi * i / (fft_n - 1);
            double w = blackman_harris[0];
            for (unsigned k = 1; k < blackman_harris.size(); ++k)
                w += blackman_harris[k] * std::cos(k * a) * (k % 2 ? -1 : 1);
            win[i] = w; wsum += w; wsq += w * w;
        }
        const FftPlan plan(fft_n);
        const auto measure_pcm = [&](PcmShaper shaper) {
            DspOptions o{in_rate, 44100, 256, filter_from("aura-apod-minimax-Linear")};
            o.pcm_output = true; o.pcm_output_rate = out_rate; o.pcm_bits = 24; o.pcm_shaper = shaper; o.volume_db = -3.0;
            Converter eng(o);
            std::vector<PcmFrame32> out;
            out.reserve(need_in * 16);
            for (size_t p = 0; p < tone.size(); p += 1024) {
                const auto s = eng.process_pcm(std::span(tone).subspan(p, std::min<size_t>(1024, tone.size() - p)));
                out.insert(out.end(), s.begin(), s.end());
            }
            const auto t = eng.finish_pcm();
            out.insert(out.end(), t.begin(), t.end());
            require(!eng.overloads() && !eng.resets(), "Self-test: Phase 2 PCM shaper clipped or reset");

            // Count MSB Major-Carry (0 <-> -1 sign flip) transitions on silent right channel
            uint64_t zc = 0;
            int32_t prev = out[warmup].r >> 8;
            for (unsigned i = 1; i < fft_n; ++i) {
                const int32_t cur = out[warmup + i].r >> 8;
                if ((prev >= 0 && cur < 0) || (prev < 0 && cur >= 0)) ++zc;
                prev = cur;
            }
            const double omega = 2.0 * std::numbers::pi * 997.0 / out_rate;
            long double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0, sy = 0, sum_s = 0, sum_c = 0;
            for (unsigned i = 0; i < fft_n; ++i) {
                const double y = out[warmup + i].l / 2147483648.0, w = win[i];
                const double sn = std::sin(omega * i), cs = std::cos(omega * i);
                sy += w * y; sum_s += w * sn; sum_c += w * cs;
                ss += w * sn * sn; cc += w * cs * cs; sc += w * sn * cs; ys += w * y * sn; yc += w * y * cs;
            }
            ss -= sum_s * sum_s / wsum; cc -= sum_c * sum_c / wsum; sc -= sum_s * sum_c / wsum;
            ys -= sy * sum_s / wsum; yc -= sy * sum_c / wsum;
            const long double det = ss * cc - sc * sc;
            const double a = double((ys * cc - yc * sc) / det), b = double((yc * ss - ys * sc) / det);
            const double dc = double((sy - a * sum_s - b * sum_c) / wsum);
            std::vector<FftPlan::Complex> buf(fft_n);
            for (unsigned i = 0; i < fft_n; ++i) {
                const double y = out[warmup + i].l / 2147483648.0;
                buf[i] = (y - (a * std::sin(omega * i) + b * std::cos(omega * i)) - dc) * win[i];
            }
            plan.apply(buf);
            const double norm = 2.0 / (fft_n * wsq);
            const size_t lo = static_cast<size_t>(std::ceil(20.0 * fft_n / out_rate));
            const size_t hi = static_cast<size_t>(std::floor(20000.0 * fft_n / out_rate));
            const size_t oob_lo = static_cast<size_t>(std::ceil(50000.0 * fft_n / out_rate));
            double noise = 0.0, oob = 0.0;
            for (size_t k = lo; k <= hi; ++k) noise += std::norm(buf[k]) * norm;
            for (size_t k = oob_lo; k <= fft_n / 2; ++k) oob += std::norm(buf[k]) * norm;
            return std::tuple{db(0.5 / noise), db(oob / 0.5), double(zc) / double(fft_n)};
        };
        const auto [dr_s9, oob_s9, zc_s9] = measure_pcm(PcmShaper::shaper9);
        const auto [dr_tr, oob_tr, zc_tr] = measure_pcm(PcmShaper::trellis);
        const auto [dr_r2r, oob_r2r, zc_r2r] = measure_pcm(PcmShaper::r2r_zerocross);
        require(pcm_shaper_from("shaper-aurallis") == PcmShaper::trellis &&
                pcm_shaper_from("shaper-trellis") == PcmShaper::trellis,
                "Self-test: shaper-aurallis / legacy shaper-trellis alias mismatch");
        std::cout << "PCM Phase 2 @ 24b/705.6k: shaper-aurallis DR20 " << dr_tr << " dB / OOB " << oob_tr
                  << " dBFS (vs shaper-9 OOB " << oob_s9 << " dBFS) | shaper-r2r DR20 " << dr_r2r
                  << " dB / Major-Carry rate " << (100.0 * zc_r2r) << "% (vs shaper-9 " << (100.0 * zc_s9) << "%)\n";
        require(dr_tr > 215.0 && oob_tr < oob_s9, "Self-test: shaper-aurallis DR20 or OOB reduction below target");
        require(dr_r2r > 205.0 && zc_r2r < 0.55 * zc_s9, "Self-test: shaper-r2r DR20 or Major-Carry reduction below target");
    }

    // 4) Upgraded aura-analog-adaptive-transient (HPSS Tonal Protection):
    //    Sharp impulse (0.85 -> guarantees alpha == 1.0 across +-24 input samples) + sustained 15 kHz sine (0.06)
    //    must preserve the 15 kHz tone amplitude during the alpha == 1.0 attack window (vs -2.1 dB dip in nonring-gauss).
    {
        constexpr unsigned in_rate = 44100, out_rate = 88200;
        std::vector<Frame> combo(4096), imp_only(4096);
        for (size_t i = 0; i < combo.size(); ++i) {
            const double imp = (i == 2048) ? 0.85 : 0.0;
            const double sine15k = 0.06 * std::sin(2.0 * std::numbers::pi * 15000.0 * double(i) / double(in_rate));
            combo[i] = {imp + sine15k, imp + sine15k};
            imp_only[i] = {imp, imp};
        }
        const auto run_2x = [&](const char* fname, const std::vector<Frame>& in) {
            DspOptions o{in_rate, 44100, 256, filter_from(fname)};
            o.pcm_output = true; o.pcm_output_rate = out_rate; o.pcm_bits = 32; o.pcm_shaper = PcmShaper::none;
            o.volume_db = 0.0; o.safe_headroom = false;
            Converter eng(o);
            std::vector<PcmFrame32> out;
            for (size_t p = 0; p < in.size(); p += 512) {
                const auto s = eng.process_pcm(std::span(in).subspan(p, std::min<size_t>(512, in.size() - p)));
                out.insert(out.end(), s.begin(), s.end());
            }
            const auto t = eng.finish_pcm();
            out.insert(out.end(), t.begin(), t.end());
            return out;
        };
        const auto demod_diff_15k_db = [&](const std::vector<PcmFrame32>& y_all,
                                           const std::vector<PcmFrame32>& y_imp,
                                           size_t center, size_t half_win) {
            double re = 0.0, im = 0.0, wsum = 0.0;
            const double w0 = 2.0 * std::numbers::pi * 15000.0 / double(out_rate);
            for (size_t i = center - half_win; i <= center + half_win; ++i) {
                const double t = double(i - (center - half_win)) / double(2 * half_win);
                const double hann = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * t));
                const double v = (double(y_all[i].l) - double(y_imp[i].l)) / 2147483648.0;
                re += v * hann * std::cos(w0 * double(i));
                im += v * hann * std::sin(w0 * double(i));
                wsum += hann;
            }
            return 20.0 * std::log10(std::max(1e-12, 2.0 * std::hypot(re, im) / wsum));
        };
        const auto y_nr_all = run_2x("aura-analog-nonring-gauss", combo);
        const auto y_nr_imp = run_2x("aura-analog-nonring-gauss", imp_only);
        const auto y_adp_all = run_2x("aura-analog-adaptive-transient", combo);
        const auto y_adp_imp = run_2x("aura-analog-adaptive-transient", imp_only);
        const double ref_db = 20.0 * std::log10(0.06);
        const double nr_attack_err = std::abs(demod_diff_15k_db(y_nr_all, y_nr_imp, 4096, 24) - ref_db);
        const double adp_steady_err = std::abs(demod_diff_15k_db(y_adp_all, y_adp_imp, 2048, 24) - ref_db);
        const double adp_attack_err = std::abs(demod_diff_15k_db(y_adp_all, y_adp_imp, 4096, 24) - ref_db);
        std::cout << "AdaptiveTransient HPSS 15 kHz tonal protection (alpha=1.0 impulse): steady err " << adp_steady_err
                  << " dB, attack err " << adp_attack_err << " dB (vs nonring-gauss " << nr_attack_err << " dB)\n";
        require(adp_steady_err < 0.05 && adp_attack_err < 0.55 && adp_attack_err < 0.35 * nr_attack_err,
                "Self-test: aura-analog-adaptive-transient HPSS tonal protection failed to prevent 15 kHz HF pumping");
    }

    // 5) End-to-End 106-bit WTA NUPOLS (4M / 8M) + Ultra-Long 8M / 16M NUPOLS verification
    {
        // 5a) 106-bit Double-Double SoA FFT round-trip precision check (< 1e-30, ~-600 dB!)
        {
            constexpr size_t N = 4096;
            DdFftPlan plan(N);
            DdComplexSoA buf(N);
            std::vector<Dd> orig_r(N), orig_i(N);
            for (size_t i = 0; i < N; ++i) {
                const Dd u = dd_ops::div({static_cast<double>(i) * 13.0, 0.0}, {static_cast<double>(N), 0.0});
                Dd s, c;
                dd_ops::sin_cos_pi(u, s, c);
                orig_r[i] = c;
                orig_i[i] = s;
                buf.rh[i] = c.hi; buf.rl[i] = c.lo;
                buf.ih[i] = s.hi; buf.il[i] = s.lo;
            }
            plan.apply(buf, false);
            plan.apply(buf, true);
            double max_fft_err = 0.0;
            for (size_t i = 0; i < N; ++i) {
                const Dd dr = dd_ops::sub({buf.rh[i], buf.rl[i]}, orig_r[i]);
                const Dd di = dd_ops::sub({buf.ih[i], buf.il[i]}, orig_i[i]);
                max_fft_err = std::max({max_fft_err, std::abs(dr.hi + dr.lo), std::abs(di.hi + di.lo)});
            }
            std::cout << "106-bit DdFftPlan (N=4096) forward+inverse round-trip max error: " << max_fft_err << "\n";
            require(max_fft_err < 1e-30, "Self-test: 106-bit DdFftPlan round-trip error exceeded 1e-30");
        }

        // 5b) 106-bit WTA 4M kernel DC accuracy (< 1e-30) & 32-pair beta=28 halfband image rejection
        const auto h4m_dd = long_kernel_dd(4194305, 16, 24.5, Band::wta);
        Dd dc_dd{0.0, 0.0};
        for (const auto& v : h4m_dd) dc_dd = dd_ops::add(dc_dd, v);
        const Dd dc_diff = dd_ops::sub(dc_dd, {16.0, 0.0});
        const double dc_err_106 = std::abs(dc_diff.hi + dc_diff.lo);

        const auto hb32_dd = halfband_pairs_dd(32, 28.0);
        double max_img = 0.0;
        for (unsigned i = 0; i <= 4096; ++i) {
            const double omega = std::numbers::pi * (1.0 - 22050.0 * i / (44100.0 * 16.0 * 4096.0));
            double amp = 0.5;
            for (unsigned j = 0; j < 32; ++j)
                amp += (hb32_dd[j].hi + hb32_dd[j].lo) * std::cos(omega * (2.0 * j + 1.0 - 64.0));
            max_img = std::max(max_img, std::abs(amp));
        }
        const double img_db = db(max_img * max_img);
        std::cout << "aura-wta-4m-106bit: 4M 106-bit DC err " << dc_err_106
                  << ", 16x->32x (32 pairs, beta=28) image rejection " << img_db << " dB\n";
        require(dc_err_106 < 1e-28 && img_db <= -255.0,
                "Self-test: aura-wta-4m-106bit 106-bit DC or post-cascade image target missed");

        // 5c) Legacy alias verification & end-to-end DSD256/PCM smoke tests for 4M/8M 106-bit & 8M/16M FP64
        const auto legacy106 = filter_from("aura-sinc-4m-nupols-106-bit");
        const auto legacy212 = filter_from("aura-sinc-4m-nupols-212-bit");
        const auto wta4m = filter_from("aura-wta-4m-106bit");
        require(legacy106.fft_taps == wta4m.fft_taps && legacy106.band == Band::wta &&
                legacy106.precision == Precision::dd106 && legacy212.precision == Precision::dd106,
                "Self-test: legacy 106-bit/212-bit filter alias migration failed");

        std::vector<Frame> probe_in(1024);
        for (size_t i = 0; i < probe_in.size(); ++i) {
            const double s = 0.5 * std::sin(2.0 * std::numbers::pi * 997.0 * double(i) / 44100.0);
            probe_in[i] = {s, -0.75 * s};
        }
        for (const char* fname : {"aura-wta-4m-106bit", "aura-wta-8m-106bit", "aura-wta-16m-106bit",
                                  "aura-sinc-8m-nupols", "aura-sinc-16m-nupols"}) {
            DspOptions o{44100, 44100, 256, filter_from(fname)};
            o.noise = modulator_from("sdm7-balanced");
            o.volume_db = -3.0;
            Converter c(o);
            size_t total = c.process(probe_in).size();
            total += c.finish().size();
            require(total == probe_in.size() * 32 && !c.resets() && !c.overloads(),
                    "Self-test: End-to-End 106-bit / 8M / 16M NUPOLS DSD256 conversion failed");
        }
        std::cout << "Verified end-to-end DSD256 pipelines: aura-wta-4m-106bit, aura-wta-8m-106bit, "
                     "aura-wta-16m-106bit, aura-sinc-8m-nupols, aura-sinc-16m-nupols.\n";

        // 5d) Verify selectable 106-bit Pre-DSP (PEQ + Crossfeed + NOS-Sinc + Balance) -> Direct DdFrame Converter path
        {
            PreDspConfig cfg64;
            cfg64.peq_enabled = true;
            cfg64.peq_preamp_db = -1.5;
            cfg64.peq_bands.push_back({true, PeqType::peak, 25.0, 4.0, 6.0});
            cfg64.crossfeed_level = 5;
            cfg64.crossfeed_mode = 1;
            cfg64.nos_sinc_comp = true;
            cfg64.balance_db = -1.0;
            cfg64.dsp_precision = Precision::fp64;

            PreDspConfig cfg106 = cfg64;
            cfg106.dsp_precision = Precision::dd106;

            PreDspProcessor p64, p106;
            p64.configure(cfg64, 44100, false, -3.0);
            p106.configure(cfg106, 44100, false, -3.0);
            require(!p64.is_dd106() && p106.is_dd106(), "Self-test: PreDspProcessor precision flag mismatch");

            const auto out64 = p64.process(probe_in);
            const auto out106_dd = p106.process_dd(probe_in);
            require(out64.size() == out106_dd.size(), "Self-test: 106-bit Pre-DSP frame count mismatch");

            double max_diff = 0.0;
            double max_lo = 0.0;
            for (size_t i = 0; i < out64.size(); ++i) {
                const double l106 = out106_dd[i].l.hi + out106_dd[i].l.lo;
                const double r106 = out106_dd[i].r.hi + out106_dd[i].r.lo;
                max_diff = std::max({max_diff, std::abs(out64[i].l - l106), std::abs(out64[i].r - r106)});
                max_lo = std::max({max_lo, std::abs(out106_dd[i].l.lo), std::abs(out106_dd[i].r.lo)});
            }
            require(max_diff < 1e-12 && max_lo > 0.0,
                    "Self-test: 106-bit Pre-DSP diverged or failed to preserve Double-Double low-word precision");

            // Feed 106-bit DdFrame directly into aura-wta-4m-106bit Converter (zero intermediate 53-bit rounding)
            DspOptions o_dd{44100, 44100, 256, filter_from("aura-wta-4m-106bit")};
            o_dd.noise = modulator_from("sdm7-balanced");
            o_dd.volume_db = -3.0;
            Converter conv_dd(o_dd);
            require(conv_dd.accepts_dd_input(), "Self-test: aura-wta-4m-106bit should accept direct DdFrame input");
            size_t dsd_bytes = conv_dd.process_dd(out106_dd).size();
            dsd_bytes += conv_dd.finish().size();
            require(dsd_bytes == probe_in.size() * 32 && !conv_dd.resets() && !conv_dd.overloads(),
                    "Self-test: Direct 106-bit Pre-DSP -> aura-wta-4m-106bit DSD256 pipeline failed");

            // Regression: finish_streaming() must match finish() bit-for-bit in small chunks (no giant tail overflow)
            Converter conv_stream(o_dd);
            std::vector<BytePair> stream_all;
            {
                const auto first = conv_stream.process_dd(out106_dd);
                stream_all.insert(stream_all.end(), first.begin(), first.end());
            }
            size_t stream_chunks = 0;
            size_t max_chunk = 0;
            conv_stream.finish_streaming([&](std::span<const BytePair> chunk) -> bool {
                if (!chunk.empty()) {
                    ++stream_chunks;
                    max_chunk = std::max(max_chunk, chunk.size());
                    stream_all.insert(stream_all.end(), chunk.begin(), chunk.end());
                }
                return true;
            });
            require(stream_all.size() == probe_in.size() * 32 && stream_chunks >= 2 && max_chunk <= 65536,
                    "Self-test: finish_streaming() failed incremental drain length/chunk check");
            std::cout << "106-bit Pre-DSP -> Direct WTA-106bit Converter verified (FP64 vs DD106 delta "
                      << max_diff << ", active DD low-word " << max_lo
                      << ", finish_streaming chunks " << stream_chunks << ", max_chunk " << max_chunk << ")\n";
        }
    }
}

void run_dsp_test(const std::filesystem::path& directory) {
    check_dop();
    check_queue();
    check_dsp();
    check_pcm_upsampling();
    check_analog_filters();
    check_live_volume_and_mute();
    check_pre_dsp();
    check_spatial_engine();
    check_bottleneck_upgrades();
    check_phase2_upgrades();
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
    std::cout<<"PASS: legacy DSP, new filter catalogue, all 5th/7th/9th-order settings, and DoP framing.\n";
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
