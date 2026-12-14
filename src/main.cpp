#include "audio.hpp"
#include "audio_file_reader.hpp"
#include "cuda_fir.hpp"
#include "pre_dsp.hpp"
#include "profiles.hpp"
#include "realtime_qos.hpp"
#include "spectrum.hpp"
#include "trellis.hpp"
#include <objbase.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dsd {
void run_self_test(const std::filesystem::path&);
void run_dsp_test(const std::filesystem::path&);
void run_dsp_audit();
void run_gpu_fdl_test(const std::filesystem::path&,bool required,const wchar_t* selector=nullptr);
}

namespace {
using namespace dsd;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
std::atomic<bool> quit=false;
HANDLE stop_event=nullptr;
bool stopping() {
    return quit || (stop_event && WaitForSingleObject(stop_event,0)==WAIT_OBJECT_0);
}
std::mutex& stdout_mutex() {
    static std::mutex m;
    return m;
}
void emit_stdout(const std::string& text) {
    std::lock_guard<std::mutex> guard(stdout_mutex());
    std::cout<<text;
}
void state(const char* description) {
    if (stop_event) {
        std::lock_guard<std::mutex> guard(stdout_mutex());
        std::cout<<"@bridge\t"<<description<<"\n";
    }
}
BOOL WINAPI on_console(DWORD event) {
    if (event==CTRL_C_EVENT || event==CTRL_BREAK_EVENT) {
        quit=true;
        return TRUE;
    }
    return FALSE;
}

struct ComSession {
    ComSession() { check_hr(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"Initialize COM"); }
    ~ComSession() { CoUninitialize(); }
};

void dispatch_messages() {
    MSG message{};
    while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

std::filesystem::path executable_directory() {
    std::wstring name(32768,L'\0');
    const auto count=GetModuleFileNameW(nullptr,name.data(),static_cast<DWORD>(name.size()));
    if (!count || count>=name.size()) throw std::runtime_error("Get application directory");
    name.resize(count);
    return std::filesystem::path(name).parent_path();
}

void print_profiles(bool include_experimental=false) {
    for (const auto& f:filter_presets)
        std::cout<<"FILTER\t"<<f.name<<"\t"<<f.settings.fft_taps<<'\n';
    for (const auto& m:modulator_presets) {
        const auto limit=m.playback_limit[trellis_avx512_available()];
        if (!limit && !include_experimental && !(m.settings.beam && m.settings.high_rate)) continue;
        std::cout<<"MOD\t"<<m.name<<"\t"<<m.label;
        if (!limit && include_experimental) std::cout<<" (benchmark / segment-parallel)";
        std::cout<<"\t"<<(m.settings.high_rate?512:64)<<"\t"<<limit<<'\n';
    }
    for (const auto& p:pcm_shaper_presets)
        std::cout<<"PCMSHAPER\t"<<p.name<<"\t"<<p.label<<"\t"<<p.min_rate<<'\n';
}
void print_gpus(bool machine_readable) {
    const auto gpus=list_gpu_devices();
    if (machine_readable) {
        for (const auto& g:gpus)
            std::cout<<"GPU\t"<<g.id<<"\t"<<g.label()<<'\n';
        return;
    }
    std::cout<<"GPU acceleration devices (FP64):\n";
    if (gpus.empty()) {
        std::cout<<"  (none detected)\n";
    } else {
        for (const auto& g:gpus)
            std::cout<<"  "<<g.id<<"  "<<g.label()<<'\n';
    }
    const auto topo=query_cpu_topology();
    if (topo.hybrid_detected) {
        std::cout<<"CPU topology: Hybrid ("<<topo.preferred_pcores<<" P-cores prioritized of "
                 <<topo.total_logical<<" logical CPUs, HighQoS + MMCSS Pro Audio)\n";
    } else if (topo.total_logical) {
        std::cout<<"CPU topology: Homogeneous ("<<topo.total_logical
                 <<" logical CPUs, HighQoS + MMCSS Pro Audio)\n";
    }
}
unsigned integer(const std::wstring& s,unsigned min,unsigned max) {
    if (s.empty() || s.find_first_not_of(L"0123456789")!=std::wstring::npos)
        throw std::runtime_error("Expected an unsigned integer");
    const auto n=std::stoul(s);
    if (n<min || n>max) throw std::runtime_error("Numeric option out of range");
    return static_cast<unsigned>(n);
}

struct Settings {
    std::wstring dac=L"generic",mode=L"dsd",input=L"asio",output=L"native",family=L"44";
    std::wstring asio,playback,capture=L"default",stop_name,gpu_device,predsp_file;
    unsigned ratio=0,latency_ms=750,pid=0,bench_rate=44100,bench_seconds=3,bench_block=2048;
    unsigned pcm_max_rate=768000,pcm_bits=32;
    bool pcm_integer_multiple=true;
    PcmShaper pcm_shaper=PcmShaper::shaper15;
    std::string pcm_shaper_name="shaper-15";
    Filter one=reference_fir(ReferenceDesign::apod),nx=reference_fir(ReferenceDesign::hires,Phase::intermediate);
    std::string one_name="aura-apod-minimax-Linear",nx_name="aura-hires-clean-Inter",modulator_name="sdm7-balanced";
    NoiseShaper noise;
    double volume_db=-3.;
    bool muted=false,live_control=false,auto_reconnect=false;
    bool noise_selected=false,safe_headroom=true,audit=false;
    bool parallel_modulation=true,cuda_test=false,prefer_pcores=true;
    unsigned trellis_segment_threads=0,trellis_segment_ms=250,trellis_warmup_ms=25;
    bool trellis_force_ecores=false,test_trellis_segments=false;
    unsigned modulator_limit=512;
    bool gpu=false,help=false,list=false,list_tsv=false,profiles=false,probe=false,diagnose=false,bench=false,self_test=false,dsp_test=false,asio_bytes=false,asio_specified=false;
    AsioDsdOrder asio_dsd_order=AsioDsdOrder::auto_detect;
    AmpOptions amp{};
    std::wstring module;

    unsigned base(unsigned pcm) const {
        if (family==L"44") return 44100;
        if (family==L"48") return 48000;
        return pcm%44100==0?44100:48000;
    }
    unsigned pcm_target_rate(unsigned pcm) const {
        const unsigned mult=pcm_max_rate%44100==0?pcm_max_rate/44100:pcm_max_rate/48000;
        if (pcm_integer_multiple) {
            const unsigned base_rate=pcm%44100==0?44100u:48000u;
            return base_rate*mult;
        }
        if (family==L"44") return 44100u*mult;
        if (family==L"48") return 48000u*mult;
        return pcm_max_rate;
    }
    DspOptions dsp(unsigned pcm) const {
        DspOptions o{pcm,base(pcm),ratio,pcm<=48000?one:nx,.4,input==L"loopback",gpu?module.c_str():nullptr,
                     noise,volume_db,safe_headroom,parallel_modulation};
        o.gpu_device=(gpu && !gpu_device.empty())?gpu_device.c_str():nullptr;
        o.trellis_segment_threads=trellis_segment_threads;
        o.trellis_segment_ms=trellis_segment_ms;
        o.trellis_warmup_ms=trellis_warmup_ms;
        o.trellis_force_ecores=trellis_force_ecores;
        o.amp=amp;
        if (mode==L"pcm") {
            o.pcm_output=true;
            o.pcm_output_rate=pcm_target_rate(pcm);
            o.pcm_bits=pcm_bits;
            o.pcm_shaper=pcm_shaper;
        }
        return o;
    }
};

Settings arguments(int argc,wchar_t** argv) {
    Settings s;
    s.module=(executable_directory()/L"polyphase.ptx").wstring();
    for (int i=1;i<argc;++i) {
        const std::wstring key=argv[i];
        const auto value=[&]() -> std::wstring {
            if (++i>=argc) throw std::runtime_error("Missing option value");
            return argv[i];
        };
        if (key==L"--help" || key==L"-h") s.help=true;
        else if (key==L"--list") s.list=true;
        else if (key==L"--list-tsv") s.list_tsv=true;
        else if (key==L"--profiles") s.profiles=true;
        else if (key==L"--probe") s.probe=true;
        else if (key==L"--diagnose") s.diagnose=true;
        else if (key==L"--benchmark") s.bench=true;
        else if (key==L"--self-test") s.self_test=true;
        else if (key==L"--dsp-test") s.dsp_test=true;
        else if (key==L"--test-cuda-fdl" || key==L"--test-gpu-fdl") s.cuda_test=true;
        else if (key==L"--audit" || key==L"--dsp-test-full") s.audit=true;
        else if (key==L"--headroom-off") s.safe_headroom=false;
        else if (key==L"--muted") s.muted=true;
        else if (key==L"--live-control") s.live_control=true;
        else if (key==L"--auto-reconnect") s.auto_reconnect=true;
        else if (key==L"--predsp-file") s.predsp_file=value();
        else if (key==L"--serial-modulation") s.parallel_modulation=false;
        else if (key==L"--no-pcore-pin") s.prefer_pcores=false;
        else if (key==L"--cuda" || key==L"--gpu") s.gpu=true;
        else if (key==L"--gpu-device") {
            s.gpu=true;
            s.gpu_device=value();
        }
        else if (key==L"--dac") s.dac=value();
        else if (key==L"--mode") s.mode=value();
        else if (key==L"--input") s.input=value();
        else if (key==L"--output") s.output=value();
        else if (key==L"--family") s.family=value();
        else if (key==L"--rate") s.ratio=integer(value(),64,512);
        else if (key==L"--pcm-max-rate") s.pcm_max_rate=integer(value(),44100,768000);
        else if (key==L"--pcm-bits") s.pcm_bits=integer(value(),24,32);
        else if (key==L"--pcm-integer-multiple") s.pcm_integer_multiple=true;
        else if (key==L"--no-pcm-integer-multiple") s.pcm_integer_multiple=false;
        else if (key==L"--pcm-shaper") {
            const auto id=value();
            s.pcm_shaper_name=std::string(id.begin(),id.end());
            s.pcm_shaper=pcm_shaper_from(s.pcm_shaper_name);
        }
        else if (key==L"--latency-ms") s.latency_ms=integer(value(),150,2500);
        else if (key==L"--capture-pid") s.pid=integer(value(),1,0x7fffffff);
        else if (key==L"--capture-device") s.capture=value();
        else if (key==L"--output-device") s.playback=value();
        else if (key==L"--asio-driver") { s.asio=value(); s.asio_specified=true; }
        else if (key==L"--stop-event") s.stop_name=value();
        else if (key==L"--1x") {
            const auto id=value();
            s.one_name=std::string(id.begin(),id.end());
            s.one=filter_from(s.one_name);
        }
        else if (key==L"--nx") {
            const auto id=value();
            s.nx_name=std::string(id.begin(),id.end());
            s.nx=filter_from(s.nx_name);
        }
        else if (key==L"--modulator") {
            const auto id=value();
            s.modulator_name=std::string(id.begin(),id.end());
            const auto& preset=modulator_preset(s.modulator_name);
            s.noise=preset.settings;
            s.modulator_limit=preset.playback_limit[trellis_avx512_available()];
            s.noise_selected=true;
        }
        else if (key==L"--volume-db") {
            const auto w=value();
            const std::string text(w.begin(),w.end());
            const auto end=text.data()+text.size();
            const auto begin=text.data()+(text.starts_with('+') && !text.starts_with("+-")?1:0);
            const auto parsed=std::from_chars(begin,end,s.volume_db);
            if (parsed.ec!=std::errc{} || parsed.ptr!=end || !(s.volume_db>=-99. && s.volume_db<=0.))
                throw std::runtime_error("Volume must be between -99.0 and 0.0 dB.");
        }
        else if (key==L"--pcm") s.bench_rate=integer(value(),32000,192000);
        else if (key==L"--seconds") s.bench_seconds=integer(value(),1,3600);
        else if (key==L"--benchmark-block") s.bench_block=integer(value(),32,8192);
        else if (key==L"--trellis-segments") s.trellis_segment_threads=integer(value(),0,16);
        else if (key==L"--trellis-segment-ms") s.trellis_segment_ms=integer(value(),50,1000);
        else if (key==L"--trellis-warmup-ms") s.trellis_warmup_ms=integer(value(),0,200);
        else if (key==L"--trellis-ecores") s.trellis_force_ecores=true;
        else if (key==L"--test-trellis-segments") s.test_trellis_segments=true;
        else if (key==L"--amp") {
            const auto w=value();
            std::string raw;
            raw.reserve(w.size());
            for (wchar_t ch : w) {
                if (ch<0x20 || ch>0x7e) throw std::runtime_error("Invalid characters in --amp");
                raw.push_back(static_cast<char>(ch));
            }
            if (!parse_amp_options(raw,s.amp))
                throw std::runtime_error("Use --amp \"<0|1> <aura-tube-warm|aura-tube-rich|aura-classa-pure> <drive> <iron> <harmonic> <voicing>\"");
        }
        else if (key==L"--asio-units") {
            const auto units=value();
            if (units!=L"bits" && units!=L"bytes") throw std::runtime_error("Use bits or bytes for --asio-units");
            s.asio_bytes=units==L"bytes";
        }
        else if (key==L"--asio-dsd-order") {
            const auto order=value();
            if (order==L"auto") s.asio_dsd_order=AsioDsdOrder::auto_detect;
            else if (order==L"msb1") s.asio_dsd_order=AsioDsdOrder::msb1;
            else if (order==L"lsb1") s.asio_dsd_order=AsioDsdOrder::lsb1;
            else if (order==L"msb1-bswap32") s.asio_dsd_order=AsioDsdOrder::msb1_bswap32;
            else if (order==L"lsb1-bswap32") s.asio_dsd_order=AsioDsdOrder::lsb1_bswap32;
            else throw std::runtime_error("Use auto, msb1, lsb1, msb1-bswap32 or lsb1-bswap32 for --asio-dsd-order");
        } else throw std::runtime_error("Unknown option. Use --help.");
    }
    if (s.dac!=L"generic")
        throw std::runtime_error("Use --dac generic");
    if (s.mode!=L"dsd" && s.mode!=L"pcm")
        throw std::runtime_error("Use --mode dsd or pcm");
    if (s.input!=L"asio" && s.input!=L"loopback" && s.input!=L"player") throw std::runtime_error("Use --input asio, loopback or player");
    if (s.mode==L"dsd" && s.output!=L"native" && s.output!=L"dop")
        throw std::runtime_error("Use --output native or dop for DSD mode");
    if (s.mode==L"pcm" && s.output!=L"native" && s.output!=L"wasapi")
        throw std::runtime_error("Use --output native or wasapi for PCM mode");
    if (s.family!=L"auto" && s.family!=L"44" && s.family!=L"48")
        throw std::runtime_error("Use --family auto, 44 or 48");
    if (s.mode==L"pcm") {
        constexpr unsigned valid_pcm_max[]={44100,48000,88200,96000,176400,192000,352800,384000,705600,768000};
        if (std::find(std::begin(valid_pcm_max),std::end(valid_pcm_max),s.pcm_max_rate)==std::end(valid_pcm_max))
            throw std::runtime_error("Unsupported --pcm-max-rate (use 88200..768000)");
        if (s.pcm_bits!=24 && s.pcm_bits!=32)
            throw std::runtime_error("Use --pcm-bits 24 or 32");
        if (!s.ratio) s.ratio=256;
    } else {
        if (!s.ratio) s.ratio=256;
        if (s.ratio!=64 && s.ratio!=128 && s.ratio!=256 && s.ratio!=512)
            throw std::runtime_error("Use --rate 64, 128, 256 or 512");
        if (s.ratio>256 && s.output==L"dop" && !s.bench)
            throw std::runtime_error("This output combination does not support DSD512");
        if (!s.noise_selected) {
            s.modulator_name=s.ratio>=512?"sdm7-balanced-512":"sdm7-balanced";
            s.noise=modulator_from(s.modulator_name);
        }
        if (s.noise.high_rate && s.ratio<512)
            throw std::runtime_error("512x modulator requires a DSD512 output.");
        const unsigned eff_mod_limit=s.trellis_segment_threads>=2?512u:s.modulator_limit;
        if (s.noise.beam && !s.bench && !s.test_trellis_segments && !s.help && !s.profiles && s.ratio>eff_mod_limit) {
            if (!eff_mod_limit) throw std::runtime_error("This Aurallis7 modulator is available for benchmarking on this CPU");
            throw std::runtime_error("This Aurallis7 modulator supports playback through DSD"+std::to_string(eff_mod_limit));
        }
    }
    if (s.input!=L"loopback" && s.pid) throw std::runtime_error("--capture-pid requires --input loopback");
    const bool needs_audio=!s.help && !s.list && !s.list_tsv && !s.profiles && !s.diagnose && !s.bench && !s.test_trellis_segments && !s.self_test && !s.dsp_test && !s.audit && !s.cuda_test;
    if (needs_audio && s.output==L"native" && s.asio.empty())
        throw std::runtime_error("Select a hardware ASIO output (--asio-driver).");
    if (needs_audio && (s.output==L"dop" || s.output==L"wasapi") && s.playback.empty())
        throw std::runtime_error("Select a WASAPI output device (--output-device).");
    return s;
}

void usage() {
    std::cout<<R"help(Aurallis Core 1.3.0 (Windows x64)
  --list                    List ASIO drivers, WASAPI endpoints and FP64 GPUs
  --profiles                List filter, modulator and PCM shaper IDs
  --probe                   Check selected ASIO DSD/PCM rate without streaming
  --diagnose                Print environment, devices, GPUs, CPU topology, and ASIO probe
  --self-test               Run DSP, packet and virtual driver checks
  --dsp-test                Run DSP checks without opening the virtual driver
  --test-gpu-fdl            Require and verify GPU execution of the 4M FIR
  --test-cuda-fdl           Alias of --test-gpu-fdl
  --audit                   Measure the reference FIR cascade and DSD spectra (no audio device)
  --benchmark               Convert a synthetic signal without an audio device
  --mode dsd|pcm            Output format: 1-bit DSD or upsampled PCM (default dsd)
  --input asio|loopback|player PCM input (default asio)
  --output native|dop|wasapi Native ASIO / WASAPI exclusive DoP (DSD) or WASAPI PCM
  --rate 64|128|256|512     DSD rate multiplier
  --pcm-max-rate 768000     PCM max output rate (88200..768000 Hz)
  --pcm-integer-multiple    Preserve 44.1/48 kHz integer multiples in PCM mode (default)
  --no-pcm-integer-multiple Fixed PCM output rate using --family / --pcm-max-rate
  --pcm-bits 32|24          PCM quantization bit depth (default 32)
  --pcm-shaper shaper-15    PCM multi-bit noise shaper (shaper-15|shaper-9|shaper-5|shaped-tpdf|tpdf|none)
  --family 44|auto|48       Output base rate family (default 44)
  --1x aura-apod-minimax-Linear  Filter for 44.1/48 kHz input
  --nx aura-hires-clean-Inter    Filter for 88.2 kHz+ input
  --modulator               Default sdm7-balanced, or sdm7-balanced-512 at DSD512
  --volume-db -3.0          Digital attenuation, -99.0 to 0.0 dB
  --muted                   Start muted (0.0 digital gain)
  --live-control            Accept live volume/mute/filter/modulator/predsp commands on stdin
  --auto-reconnect          Automatically wait and reconnect when DAC disconnects or resets
  --predsp-file "path"      Load 64-bit Pre-DSP config (PEQ, WAV convolution, crossfeed, balance)
  --amp "0 aura-tube-warm 45 40 50 1"  Vacuum Tube Stage (enabled mode drive iron harmonic voicing)
  --headroom-off            Disable the stereo-linked true-peak protection
  --serial-modulation       Measure without overlapping interpolation and modulation
  --no-pcore-pin            Do not restrict DSP threads to P-cores on hybrid CPUs
  --latency-ms 750          Startup queue target (150 to 2500 ms)
  --cuda / --gpu            Enable GPU FP64 polyphase and long-tier FDL (CUDA / OpenCL)
  --gpu-device "selector"   Select GPU ("auto", "cuda:0", "opencl:0", "Radeon", "Arc", etc.)
  --asio-driver "name"      Hardware ASIO driver name
  --asio-dsd-order auto     Native ASIO DSD bit order override (auto|msb1|lsb1|msb1-bswap32|lsb1-bswap32)
  --asio-units bits|bytes   Native ASIO DSD buffer size units (default bits)
  --output-device "id"      WASAPI exclusive output endpoint ID or name substring
  --capture-device "id"     Loopback source endpoint (default: Windows default)
  --capture-pid 1234        Process loopback instead of endpoint loopback
  --pcm 44100 --seconds 3   Benchmark source PCM rate and duration
  --benchmark-block 2048    PCM frames per block sent to the benchmark converter
  --trellis-segments N      Opt-in multi-core segment-parallel trellis threads (0=off, 2..16)
  --trellis-segment-ms 250  Segment length S in ms for segment-parallel trellis (50..1000)
  --trellis-warmup-ms 25    Warm-up length W in ms for segment-parallel trellis (0..200)
  --trellis-ecores          Pin segment-parallel workers to E-cores (hybrid CPU testing)
  --test-trellis-segments   Verify segment-parallel trellis quality via 4th-order CIC
)help";
}

void print_dsp_stats(const Converter& engine) {
    const auto peak=engine.peak_linear();
    std::cout<<"Peak dBTP "<<(peak>0?std::to_string(20.*std::log10(peak)):"-inf")
             <<" | look-ahead reduction "<<engine.peak_gain_reduction_db()
             <<" dB | headroom clamps "<<engine.overloads()<<" | modulator resets "<<engine.resets();
}

std::string fir_backend(const Converter& engine) {
    if (!engine.gpu_active()) return "CPU FP64 FIR";
    auto prefix=engine.gpu_backend();
    if (prefix.empty()) prefix="GPU";
    if (engine.gpu_fdl_active())
        return engine.gpu_polyphase_active()?(prefix+" FP64 FDL + polyphase"):(prefix+" FP64 FDL");
    return prefix+" FP64 polyphase";
}

void benchmark(const Settings& s) {
    if (!supported_pcm(s.bench_rate)) throw std::runtime_error("Unsupported benchmark PCM rate");
    const RealtimeProcessScope process_qos(s.prefer_pcores);
    const RealtimeDspThread thread_qos(s.prefer_pcores);
    auto options=s.dsp(s.bench_rate);
    options.adaptive_clock=false;
    const auto block=s.bench_block;
    std::vector<Frame> pcm(block);
    const auto started=Clock::now();
    Converter engine(options);
    const auto prepared=Clock::now();
    const auto frames=static_cast<uint64_t>(s.bench_seconds)*s.bench_rate;
    uint64_t produced=0, guard=0;
    FILETIME ft_create{},ft_exit{},ft_k0{},ft_u0{},ft_k1{},ft_u1{};
    GetProcessTimes(GetCurrentProcess(),&ft_create,&ft_exit,&ft_k0,&ft_u0);
    auto ft_sec=[](FILETIME f){
        ULARGE_INTEGER u{}; u.LowPart=f.dwLowDateTime; u.HighPart=f.dwHighDateTime;
        return static_cast<double>(u.QuadPart)*1e-7;
    };
    const uint64_t window_frames=static_cast<uint64_t>(s.bench_rate)*10;
    uint64_t win_start_frame=0;
    auto win_start_time=prepared;
    double min_win_rt=1e9, max_win_rt=0.;
    unsigned win_count=0;
    for (uint64_t first=0;first<frames;first+=block) {
        const auto count=std::min<uint64_t>(block,frames-first);
        for (uint64_t j=0;j<count;++j) {
            const double t=double(first+j)/s.bench_rate;
            pcm[j]={.70*std::sin(2*std::numbers::pi*997*t),.70*std::sin(2*std::numbers::pi*16001*t)};
        }
        if (options.pcm_output) {
            const auto data=engine.process_pcm(std::span<const Frame>(pcm).first(count));
            produced+=data.size();
            if (!data.empty()) guard+=static_cast<uint32_t>(data.back().l);
        } else {
            const auto data=engine.process(std::span<const Frame>(pcm).first(count));
            produced+=data.size();
            if (!data.empty()) guard+=data.back().l;
        }
        const uint64_t done=first+count;
        if (done-win_start_frame>=window_frames) {
            const auto now=Clock::now();
            const double w_el=std::chrono::duration<double>(now-win_start_time).count();
            const double w_audio=double(done-win_start_frame)/s.bench_rate;
            if (w_el>0.) {
                const double w_rt=w_audio/w_el;
                min_win_rt=std::min(min_win_rt,w_rt);
                max_win_rt=std::max(max_win_rt,w_rt);
                ++win_count;
            }
            win_start_frame=done;
            win_start_time=now;
        }
    }
    produced+=options.pcm_output?engine.finish_pcm().size():engine.finish().size();
    const double elapsed=std::chrono::duration<double>(Clock::now()-prepared).count();
    GetProcessTimes(GetCurrentProcess(),&ft_create,&ft_exit,&ft_k1,&ft_u1);
    const double proc_cpu_sec=(ft_sec(ft_k1)-ft_sec(ft_k0))+(ft_sec(ft_u1)-ft_sec(ft_u0));
    const auto expected=options.pcm_output
        ?(frames*options.pcm_output_rate/options.input_rate)
        :(frames*options.base_rate*options.multiplier/(8ull*options.input_rate));
    if (options.pcm_output) {
        std::cout<<fir_backend(engine)<<" | PCM "<<options.input_rate<<" -> PCM "<<options.pcm_output_rate
            <<" Hz / "<<options.pcm_bits<<"-bit ("<<s.pcm_shaper_name
            <<", order "<<engine.pcm_active_shaper_order()<<", "<<block<<" PCM frames/block)"
            <<"\nFIR taps "<<engine.fir_taps()
            <<((options.filter.fft_taps || options.filter.reference!=ReferenceDesign::none)?" (time-domain prototype)":" per phase")
            <<", FIR look-ahead "<<engine.fir_delay_seconds()<<" s"
            <<"\nPreparation "<<std::chrono::duration<double>(prepared-started).count()
            <<" s, conversion "<<elapsed<<" s, "<<s.bench_seconds/elapsed<<"x real time"
            <<"\nFrames "<<produced<<"/"<<expected<<" | ";
    } else {
        std::cout<<fir_backend(engine)<<" | PCM "<<options.input_rate<<" -> DSD"
            <<options.multiplier<<" ("<<options.base_rate<<" Hz base, "<<block<<" PCM frames/block)"
            <<"\nFIR taps "<<engine.fir_taps()
            <<((options.filter.fft_taps || options.filter.reference!=ReferenceDesign::none)?" (time-domain prototype)":" per phase")
            <<", FIR look-ahead "<<engine.fir_delay_seconds()<<" s"
            <<" | "<<(engine.parallel_modulation()?"pipelined":"serial")<<" modulation"
            <<(options.noise.beam?(options.noise.avx2_hybrid?" (AVX2 Hybrid Aurallis7)":(trellis_avx512_available()?" (AVX-512 Aurallis7)":" (AVX2 Aurallis7)")):"")
            <<"\nPreparation "<<std::chrono::duration<double>(prepared-started).count()
            <<" s, conversion "<<elapsed<<" s, "<<s.bench_seconds/elapsed<<"x real time"
            <<"\nBytes/channel "<<produced<<"/"<<expected<<" | ";
    }
    print_dsp_stats(engine);
    std::cout<<" | GPU FDL blocks "<<engine.gpu_fdl_blocks()<<" | checksum "<<guard<<"\n";
    const auto st=engine.stage_timings();
    std::cout<<"Stages: FIR "<<st.fir_seconds<<" s, amp "<<st.amp_seconds<<" s, pre-DSP "<<st.pre_dsp_seconds
             <<" s, mod-wait "<<st.mod_wait_seconds<<" s, trellis-L "<<st.trellis_l_seconds
             <<" s, trellis-R "<<st.trellis_r_seconds<<" s | proc CPU "<<proc_cpu_sec
             <<" s ("<<(elapsed>0.?proc_cpu_sec/elapsed:0.)<<" cores avg)";
    if (s.trellis_segment_threads>=2) {
        std::cout<<" | segments "<<s.trellis_segment_threads<<" thr"
                 <<(s.trellis_force_ecores?" (E-cores)":" (P-cores)")
                 <<" S="<<s.trellis_segment_ms<<"ms W="<<s.trellis_warmup_ms<<"ms";
    }
    if (win_count>0) {
        std::cout<<" | 10s-win RT min "<<min_win_rt<<"x max "<<max_win_rt<<"x (n="<<win_count<<")";
    }
    std::cout<<"\n";
    if (produced!=expected || engine.resets()) throw std::runtime_error("Benchmark stream integrity check failed");
}

void run_trellis_segment_quality_test(const Settings& s) {
    const unsigned rate=s.bench_rate;
    const unsigned ratio=s.ratio?s.ratio:512;
    const unsigned dur_frames=rate*3/2; // 1.5 seconds (multiple segment boundaries)
    const unsigned seg_ms=s.trellis_segment_ms;
    const unsigned warm_ms=s.trellis_warmup_ms;
    const unsigned threads=s.trellis_segment_threads>=2?s.trellis_segment_threads:4;
    auto decimate_dsd=[ratio](const std::vector<BytePair>& dsd,unsigned ch) -> std::vector<double> {
        // Exact integer 4th-order CIC (Sinc^4) decimator from DSD bit rate to 1x PCM rate
        // Using unsigned 64-bit modular arithmetic avoids IEEE-754 double cancellation completely.
        const size_t total_bits=dsd.size()*8;
        const size_t out_n=total_bits/ratio;
        std::vector<double> out(out_n,0.);
        uint64_t i1=0,i2=0,i3=0,i4=0;
        uint64_t c1=0,c2=0,c3=0,c4=0;
        const double inv_gain=1./(double(ratio)*ratio*ratio*ratio);
        size_t bit_idx=0, out_idx=0;
        for (const auto& bp:dsd) {
            const uint8_t byte=ch==0?bp.l:bp.r;
            for (unsigned b=0;b<8;++b) {
                const uint64_t x=((byte>>b)&1)?1ull:static_cast<uint64_t>(-1ll);
                i1+=x; i2+=i1; i3+=i2; i4+=i3;
                if (++bit_idx%ratio==0 && out_idx<out_n) {
                    const uint64_t d1=i4-c1; c1=i4;
                    const uint64_t d2=d1-c2; c2=d1;
                    const uint64_t d3=d2-c3; c3=d2;
                    const uint64_t d4=d3-c4; c4=d3;
                    out[out_idx++]=static_cast<double>(static_cast<int64_t>(d4))*inv_gain;
                }
            }
        }
        return out;
    };
    auto to_db=[](double v){ return v>1e-15?20.*std::log10(v):-300.; };
    struct Case { const char* name; std::vector<Frame> pcm; };
    std::vector<Case> cases;
    {
        std::vector<Frame> p(dur_frames,{0.,0.});
        cases.push_back({"silence",std::move(p)});
    }
    {
        std::vector<Frame> p(dur_frames);
        for (unsigned i=0;i<dur_frames;++i) {
            const double t=double(i)/rate;
            const double v=0.707*std::sin(2.*std::numbers::pi*50.*t);
            p[i]={v,v};
        }
        cases.push_back({"sine_50hz",std::move(p)});
    }
    {
        std::vector<Frame> p(dur_frames);
        for (unsigned i=0;i<dur_frames;++i) {
            const double t=double(i)/rate;
            const double v=0.47*std::sin(2.*std::numbers::pi*997.*t)+0.47*std::sin(2.*std::numbers::pi*6007.*t);
            p[i]={v,v};
        }
        cases.push_back({"high_level_-0.5dBFS",std::move(p)});
    }
    {
        std::vector<Frame> p(dur_frames,{0.,0.});
        for (unsigned i=0;i<dur_frames;++i) {
            const double t=double(i)/rate;
            if ((t>=0.249 && t<0.30) || (t>=0.499 && t<0.55) || (t>=0.749 && t<0.80)) {
                const double env=std::min(1.,(t-std::floor(t*4.)/4.+0.001)*2000.);
                const double v=0.85*env*std::sin(2.*std::numbers::pi*2000.*t);
                p[i]={v,v};
            }
        }
        cases.push_back({"transient_at_boundary",std::move(p)});
    }
    std::cout<<"=== Trellis Segment Quality Test (DSD"<<ratio<<", "<<s.modulator_name
             <<", S="<<seg_ms<<"ms, W="<<warm_ms<<"ms, thr="<<threads<<") ===\n";
    for (const auto& c:cases) {
        auto run_one=[&](unsigned seg_thr,uint64_t& resets_out) {
            auto opt=s.dsp(rate);
            opt.multiplier=ratio;
            opt.adaptive_clock=false;
            opt.trellis_segment_threads=seg_thr;
            opt.trellis_segment_ms=seg_ms;
            opt.trellis_warmup_ms=warm_ms;
            Converter conv(opt);
            std::vector<BytePair> out;
            const size_t blk=2048;
            for (size_t i=0;i<c.pcm.size();i+=blk) {
                const auto n=std::min(blk,c.pcm.size()-i);
                const auto d=conv.process(std::span<const Frame>(c.pcm).subspan(i,n));
                out.insert(out.end(),d.begin(),d.end());
            }
            const auto tail=conv.finish();
            out.insert(out.end(),tail.begin(),tail.end());
            resets_out=conv.resets();
            return out;
        };
        uint64_t r_seq=0, r_seg=0;
        const auto dsd_seq=run_one(0,r_seq);
        const auto dsd_seg=run_one(threads,r_seg);
        const auto pcm_seq=decimate_dsd(dsd_seq,0);
        const auto pcm_seg=decimate_dsd(dsd_seg,0);
        const size_t n=std::min(pcm_seq.size(),pcm_seg.size());
        const size_t skip_head=rate/10; // skip CIC settle
        double sum_sq=0., max_bnd=0., max_nonbnd=0.;
        size_t max_bnd_idx=0;
        const size_t seg_pcm=rate*seg_ms/1000;
        const size_t margin_1ms=std::max<size_t>(1,rate/1000);
        size_t cnt=0;
        for (size_t i=skip_head;i+skip_head<n;++i) {
            const double d=pcm_seg[i]-pcm_seq[i];
            sum_sq+=d*d; ++cnt;
            const size_t mod=i%seg_pcm;
            const bool near_bnd=(mod<=margin_1ms || mod+margin_1ms>=seg_pcm);
            const double ad=std::abs(d);
            if (near_bnd) {
                if (ad>max_bnd) { max_bnd=ad; max_bnd_idx=i; }
            }
            else max_nonbnd=std::max(max_nonbnd,ad);
        }
        const double diff_rms=cnt?std::sqrt(sum_sq/cnt):0.;
        const int rel_bnd=static_cast<int>(max_bnd_idx%seg_pcm);
        const int signed_off=(rel_bnd>static_cast<int>(seg_pcm/2))?(rel_bnd-static_cast<int>(seg_pcm)):rel_bnd;
        std::cout<<c.name
                 <<" | diff_rms "<<to_db(diff_rms)<<" dBFS"
                 <<" | bnd_1ms_peak "<<to_db(max_bnd)<<" dBFS (off="<<signed_off<<" pcm)"
                 <<" | nonbnd_peak "<<to_db(max_nonbnd)<<" dBFS"
                 <<" | resets seq="<<r_seq<<" seg="<<r_seg<<"\n";
    }
}

struct LiveControlState {
    std::mutex lock;
    uint64_t vol_gen=0;
    double volume_db=-3.;
    bool muted=false;
    uint64_t dsp_gen=0;
    Filter one{},nx{};
    std::string one_name,nx_name,mod_name,pcm_shaper_name;
    NoiseShaper noise{};
    PcmShaper pcm_shaper=PcmShaper::shaper15;
    unsigned seg_threads=0;
    bool seg_ecores=false;
    bool one_dirty=false,nx_dirty=false,mod_dirty=false,shaper_dirty=false,seg_dirty=false;
    uint64_t power_gen=0;
    bool suspended=false;
    uint64_t predsp_gen=0;
    PreDspConfig predsp{};
    uint64_t amp_gen=0;
    AmpOptions amp{};

    explicit LiveControlState(const Settings& s)
        : volume_db(s.volume_db),muted(s.muted),one(s.one),nx(s.nx),
          one_name(s.one_name),nx_name(s.nx_name),mod_name(s.modulator_name),
          pcm_shaper_name(s.pcm_shaper_name),noise(s.noise),pcm_shaper(s.pcm_shaper),
          seg_threads(s.trellis_segment_threads),seg_ecores(s.trellis_force_ecores),
          amp(s.amp) {
        if (!s.predsp_file.empty()) predsp=PreDspConfig::load_file(s.predsp_file);
    }
};

bool is_transient_dac_error(const std::string& raw) {
    std::string lower=raw;
    for (auto& c:lower) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    // Configuration / capability errors must still report immediately to the user.
    const auto has=[&](std::string_view sub){ return lower.find(sub)!=std::string::npos; };
    if (has("at requested dsd rate") || has("at requested pcm rate") ||
        has("different dsd rate") || has("different pcm rate") ||
        has("set native dsd mode") || has("rejected native dsd") ||
        has("remained outside native dsd") || has("unsupported asio") ||
        has("changed to non-dsd") ||
        has("dop carrier") || has("driver not found") ||
        has("select a hardware asio") || has("use separate loopback"))
        return false;
    return has("asio init failed") || has("no device") || has("no stereo output") ||
           has("output stopped") || has("requested reset") ||
           has("dac stopped consuming") || has("wasapi endpoint not found") ||
           has("0x88890004") || has("0x8889000f") || has("0x80070490") || has("0x88890017") ||
           has("load hardware asio") || has("start native") || has("create asio") ||
           has("get asio");
}

class LiveStdinReader {
public:
    explicit LiveStdinReader(bool enabled) : enabled_(enabled) {
        if (!enabled_) return;
        handle_=GetStdHandle(STD_INPUT_HANDLE);
        if (!handle_ || handle_==INVALID_HANDLE_VALUE) enabled_=false;
    }

    template<class Handler> void poll(Handler&& on_line) {
        if (!enabled_) return;
        DWORD avail=0;
        if (!PeekNamedPipe(handle_,nullptr,0,nullptr,&avail,nullptr)) {
            const auto err=GetLastError();
            if (err==ERROR_BROKEN_PIPE || err==ERROR_INVALID_HANDLE) enabled_=false;
            return;
        }
        while (avail>0) {
            char chunk[512];
            DWORD got=0;
            const DWORD want=std::min<DWORD>(static_cast<DWORD>(sizeof(chunk)),avail);
            if (!ReadFile(handle_,chunk,want,&got,nullptr) || got==0) {
                enabled_=false;
                break;
            }
            buffer_.append(chunk,got);
            avail-=got;
        }
        for (;;) {
            const auto nl=buffer_.find('\n');
            if (nl==std::string::npos) break;
            std::string line=buffer_.substr(0,nl);
            buffer_.erase(0,nl+1);
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (!line.empty()) on_line(line);
        }
    }
private:
    bool enabled_=false;
    HANDLE handle_=nullptr;
    std::string buffer_;
};

class Playback {
public:
    explicit Playback(const Settings& settings,const std::atomic<bool>& stop,LiveControlState& live,
                      dsd::RealtimeSpectrum& spectrum)
        : s_(settings),stop_(stop),live_(live),live_muted_(settings.muted),spectrum_(spectrum) {
        std::lock_guard guard(live_.lock);
        predsp_cfg_=live_.predsp;
    }
    bool running() const { return !stopping() && !stop_.load(); }
    bool has_converter() const { return converter_!=nullptr; }
    bool is_reconnecting() const { return reconnecting_; }
    bool is_suspended() const { return suspended_; }
    unsigned pcm_rate() const { return pcm_; }
    size_t queued() const { return pcm_queue_?pcm_queue_->available():queue_?queue_->available():0; }
    size_t free_space() const { return pcm_queue_?pcm_queue_->free():queue_?queue_->free():0; }
    size_t target() const { return target_; }
    bool clock_running() const { return output_started_; }
    bool needs_pcm() const {
        if (suspended_ || reconnecting_) return true;
        return (!queue_ && !pcm_queue_) || queued()<target_;
    }

    void apply_live_updates(double trim) {
        bool do_suspend=false,do_resume=false,vol_changed=false,dsp_changed=false,predsp_changed=false,amp_changed=false;
        double new_vol=s_.volume_db;
        bool new_muted=live_muted_;
        AmpOptions new_amp=s_.amp;
        Filter new_one=s_.one,new_nx=s_.nx;
        std::string new_one_name=s_.one_name,new_nx_name=s_.nx_name;
        NoiseShaper new_noise=s_.noise;
        std::string new_mod_name=s_.modulator_name;
        PcmShaper new_shaper=s_.pcm_shaper;
        std::string new_shaper_name=s_.pcm_shaper_name;
        unsigned new_seg_thr=s_.trellis_segment_threads;
        bool new_seg_ecores=s_.trellis_force_ecores;
        bool one_d=false,nx_d=false,mod_d=false,shaper_d=false,seg_d=false;
        PreDspConfig new_predsp{};
        {
            std::lock_guard guard(live_.lock);
            if (live_.power_gen!=applied_power_gen_) {
                applied_power_gen_=live_.power_gen;
                if (live_.suspended && !suspended_) do_suspend=true;
                else if (!live_.suspended && suspended_) do_resume=true;
            }
            if (live_.vol_gen!=applied_vol_gen_) {
                applied_vol_gen_=live_.vol_gen;
                new_vol=live_.volume_db;
                new_muted=live_.muted;
                vol_changed=true;
            }
            if (live_.dsp_gen!=applied_dsp_gen_) {
                applied_dsp_gen_=live_.dsp_gen;
                one_d=live_.one_dirty;
                nx_d=live_.nx_dirty;
                mod_d=live_.mod_dirty;
                shaper_d=live_.shaper_dirty;
                seg_d=live_.seg_dirty;
                new_one=live_.one; new_one_name=live_.one_name;
                new_nx=live_.nx; new_nx_name=live_.nx_name;
                new_noise=live_.noise; new_mod_name=live_.mod_name;
                new_shaper=live_.pcm_shaper; new_shaper_name=live_.pcm_shaper_name;
                new_seg_thr=live_.seg_threads; new_seg_ecores=live_.seg_ecores;
                live_.one_dirty=live_.nx_dirty=live_.mod_dirty=live_.shaper_dirty=live_.seg_dirty=false;
                dsp_changed=one_d || nx_d || mod_d || shaper_d || seg_d;
            }
            if (live_.predsp_gen!=applied_predsp_gen_) {
                applied_predsp_gen_=live_.predsp_gen;
                new_predsp=live_.predsp;
                predsp_changed=true;
            }
            if (live_.amp_gen!=applied_amp_gen_) {
                applied_amp_gen_=live_.amp_gen;
                new_amp=live_.amp;
                amp_changed=true;
            }
        }
        if (do_suspend) enter_suspend();
        if (do_resume) exit_suspend();
        if (amp_changed) {
            s_.amp=new_amp;
            if (converter_) converter_->set_amp(s_.amp);
        }
        if (vol_changed) {
            s_.volume_db=new_vol;
            live_muted_=new_muted;
            if (converter_) converter_->set_volume(s_.volume_db,live_muted_);
            if (pcm_) {
                predsp_.update_volume(s_.volume_db);
                if (predsp_cfg_.loudness_enabled) emit_stdout("@predsp\t"+predsp_.summary()+"\n");
            }
        }
        if (predsp_changed) {
            predsp_cfg_=new_predsp;
            if (pcm_) {
                predsp_.configure(predsp_cfg_,pcm_,true,s_.volume_db);
                const auto sum=predsp_.summary();
                emit_stdout("@predsp\t"+sum+"\n");
                if (!sum.empty()) emit_stdout("Pre-DSP live updated: "+sum+"\n");
                else emit_stdout("Pre-DSP live updated: Bypass\n");
            }
        }
        if (dsp_changed) {
            if (one_d) { s_.one=new_one; s_.one_name=new_one_name; }
            if (nx_d) { s_.nx=new_nx; s_.nx_name=new_nx_name; }
            if (seg_d) { s_.trellis_segment_threads=new_seg_thr; s_.trellis_force_ecores=new_seg_ecores; }
            if (mod_d) {
                const auto& preset=modulator_preset(new_mod_name);
                const unsigned limit=s_.trellis_segment_threads>=2?512u:preset.playback_limit[trellis_avx512_available()];
                if (!(preset.settings.high_rate && s_.ratio<512) && !(preset.settings.beam && s_.ratio>limit)) {
                    s_.noise=new_noise; s_.modulator_name=new_mod_name;
                } else {
                    mod_d=false;
                }
            }
            if (shaper_d) { s_.pcm_shaper=new_shaper; s_.pcm_shaper_name=new_shaper_name; }
            const bool active_filter_changed=converter_ && ((pcm_<=48000 && one_d) || (pcm_>48000 && nx_d));
            const bool active_mod_changed=converter_ && ((s_.mode==L"dsd" && (mod_d || seg_d)) || (s_.mode==L"pcm" && shaper_d));
            if ((active_filter_changed || active_mod_changed) && !suspended_ && !reconnecting_) {
                hot_swap_converter(trim);
            }
        }
    }

    void feed(unsigned rate,std::span<const Frame> frames,double trim) {
        if (frames.empty() || !running()) return;
        if (suspended_) return;
        if (reconnecting_) {
            if (Clock::now()<next_retry_) return;
            next_retry_=Clock::now()+2s;
            if (!start_format(rate)) return;
            reconnecting_=false;
            std::cout<<"DAC reconnected and resumed streaming.\n";
        }
        if (!converter_ || pcm_!=rate) {
            finish();
            if (!running() || !start_format(rate)) return;
        }
        const auto t_pre0=Clock::now();
        const auto processed=predsp_.process(frames);
        const double pre_sec=std::chrono::duration<double>(Clock::now()-t_pre0).count();
        const double vol_gain=live_muted_?0.:std::pow(10.,s_.volume_db/20.);
        spectrum_.push(pcm_,processed,vol_gain);
        last_frame_=processed.back();
        if (s_.mode==L"pcm") put_pcm(converter_->process_pcm(processed,trim));
        else put(converter_->process(processed,trim));
        report_speed(frames.size(),pre_sec,Clock::now());
        report_backend_change();
        start_when_ready();
    }

    void reset_spectrum() {
        spectrum_.reset();
    }

    double queued_seconds() const {
        if (!out_rate_) return 0.;
        return pcm_queue_ ? (double(pcm_queue_->available()) / double(out_rate_))
                          : (double(queue_->available()) * 8. / double(out_rate_));
    }

    double pipeline_latency_seconds() const {
        if (!out_rate_) return double(s_.latency_ms) * 1e-3 + 0.120;
        const double target_sec = double(s_.latency_ms) * 1e-3;
        const double q_sec = output_started_ ? queued_seconds() : std::max(queued_seconds(), target_sec);
        const double fir_sec = converter_ ? converter_->fir_delay_seconds() : 0.;
        double mod_sec = 0.005;
        if (converter_ && s_.mode != L"pcm") {
            if (converter_->segment_parallel_modulation())
                mod_sec = converter_->modulation_buffered_seconds();
            else
                mod_sec = converter_->parallel_modulation() ? 0.080 : 0.008;
        }
        const double hw_sec = output_
            ? (pcm_queue_ ? (2.0 * double(output_->chunk()) / double(out_rate_))
                          : (2.0 * 8.0 * double(output_->chunk()) / double(out_rate_)))
            : 0.025;
        // Include typical USB DAC / ASIO driver safety buffer (~55 ms) minus UI rise (~25 ms) -> +30 ms net
        return q_sec + fir_sec + mod_sec + hw_sec + 0.030;
    }

    // Pop-free idle stop:
    // - If the hardware queue already drained to silence, discard stale converter state so
    //   a delayed FIR tail never bursts into a silent DAC.
    // - Otherwise, append a velvety ~12 ms half-cosine fade-out from the last PCM sample plus
    //   ~30 ms of zero-mean settling before draining the FIR tail seamlessly onto the active queue.
    void soft_finish(double trim) {
        if (!converter_) return;
        if (output_started_ && queued() == 0) {
            report_backend_change();
            print_dsp_stats(*converter_);
            std::cout<<"\n";
            converter_.reset();
            last_frame_={};
            return;
        }
        const double tail_amp=std::max(std::abs(last_frame_.l),std::abs(last_frame_.r));
        if (pcm_ && tail_amp>1e-6) {
            const size_t ramp_n=std::clamp<size_t>(pcm_/80,128,2048); // ~12.5 ms cosine de-click ramp
            std::vector<Frame> ramp(ramp_n);
            constexpr double pi=3.14159265358979323846;
            for (size_t i=0;i<ramp_n;++i) {
                const double w=0.5*(1.0+std::cos(pi*double(i+1)/double(ramp_n)));
                ramp[i]={last_frame_.l*w,last_frame_.r*w};
            }
            if (s_.mode==L"pcm") put_pcm(converter_->process_pcm(ramp,trim));
            else put(converter_->process(ramp,trim));
        }
        last_frame_={};
        if (pcm_) {
            const size_t settle_n=std::clamp<size_t>(pcm_/32,512,4096); // ~31 ms zero-mean modulator settle
            std::vector<Frame> settle(settle_n);
            if (s_.mode==L"pcm") put_pcm(converter_->process_pcm(settle,trim));
            else put(converter_->process(settle,trim));
        }
        finish();
    }

    void finish() {
        if (!converter_) return;
        if (s_.mode==L"pcm") {
            put_pcm(converter_->finish_pcm());
        } else {
            put(converter_->finish());
            if (s_.output==L"dop" && (format_bytes_&1)) {
                const BytePair quiet{0x96,0x96};
                put(std::span<const BytePair>(&quiet,1));
            }
        }
        report_backend_change();
        print_dsp_stats(*converter_);
        std::cout<<"\n";
        converter_.reset();
        last_frame_={};
        reset_speed_meter();
        if (queued()) start_when_ready(true);
    }

    void check() {
        if (suspended_) return;
        if (reconnecting_) {
            if (Clock::now()>=next_retry_) {
                next_retry_=Clock::now()+2s;
                const bool avail=(s_.output==L"native")
                    ?native_available(s_.asio)
                    :wasapi_available(s_.playback);
                if (avail) {
                    reconnecting_=false;
                    std::cout<<"DAC reconnected and ready.\n";
                    state("waiting");
                }
            }
            return;
        }
        if (output_ && output_->failed()) {
            if (!converter_ && !queued()) {
                std::cout<<"Output requested reset while idle; releasing hardware output for next stream.\n";
                release_output();
                if (s_.auto_reconnect) {
                    const bool avail=(s_.output==L"native")
                        ?native_available(s_.asio)
                        :wasapi_available(s_.playback);
                    if (!avail) enter_reconnect("DAC disconnected while idle");
                }
                return;
            }
            if (s_.auto_reconnect) {
                enter_reconnect("Output stopped or requested reset");
                return;
            }
            throw std::runtime_error("Output stopped or requested reset. Check the DAC and restart Aurallis Core.");
        }
        if (!output_started_) return;
        const auto consumed=pcm_queue_?pcm_queue_->consumed():queue_->consumed();
        const auto now=Clock::now();
        if (consumed!=last_consumed_ || !queued()) last_progress_=now;
        else if (now-last_progress_>2s) {
            if (s_.auto_reconnect) {
                enter_reconnect("DAC stopped consuming audio");
                return;
            }
            throw std::runtime_error("DAC stopped consuming audio");
        }
        last_consumed_=consumed;
    }
    void summary() const {
        if (converter_) {
            print_dsp_stats(*converter_);
            std::cout<<"\n";
        }
        if (output_) std::cout<<"Final output silence fills: "<<output_->underruns()
                              <<" (includes idle periods)\n";
    }
private:
    Settings s_;
    const std::atomic<bool>& stop_;
    LiveControlState& live_;
    std::unique_ptr<DsdQueue> queue_;
    std::unique_ptr<PcmQueue> pcm_queue_;
    std::unique_ptr<AudioOut> output_;
    std::unique_ptr<Converter> converter_;
    unsigned pcm_=0,base_=0,out_rate_=0;
    size_t target_=0;
    uint64_t format_bytes_=0;
    uint64_t last_consumed_=0;
    uint64_t applied_vol_gen_=0,applied_dsp_gen_=0,applied_power_gen_=0,applied_predsp_gen_=0,applied_amp_gen_=0;
    PreDspConfig predsp_cfg_{};
    PreDspProcessor predsp_{};
    Clock::time_point last_progress_=Clock::now();
    Clock::time_point next_retry_=Clock::now();
    Clock::time_point last_speed_emit_=Clock::now();
    double speed_audio_sec_=0.,speed_pre_sec_=0.,speed_ema_=0.;
    double prev_fir_sec_=0.,prev_mod_sec_=0.;
    bool output_started_=false;
    bool live_muted_=false;
    bool reconnecting_=false;
    bool suspended_=false;
    Frame last_frame_{};
    std::string backend_;
    dsd::RealtimeSpectrum& spectrum_;

    void reset_speed_meter() {
        speed_audio_sec_=0.;
        speed_pre_sec_=0.;
        speed_ema_=0.;
        prev_fir_sec_=converter_?converter_->fir_busy_seconds():0.;
        prev_mod_sec_=converter_?converter_->mod_busy_seconds():0.;
        last_speed_emit_=Clock::now();
    }

    void report_speed(size_t frame_count,double pre_sec,Clock::time_point now) {
        if (!pcm_ || !frame_count || !converter_) return;
        speed_audio_sec_+=double(frame_count)/double(pcm_);
        speed_pre_sec_+=pre_sec;
        if (now-last_speed_emit_>=400ms) {
            const double cur_fir=converter_->fir_busy_seconds();
            const double cur_mod=converter_->mod_busy_seconds();
            const double dfir=std::max(0.,cur_fir-prev_fir_sec_)+speed_pre_sec_;
            const double dmod=std::max(0.,cur_mod-prev_mod_sec_);
            prev_fir_sec_=cur_fir;
            prev_mod_sec_=cur_mod;
            const double eff_sec=converter_->parallel_modulation()?std::max(dfir,dmod):(dfir+dmod);
            if (eff_sec>1e-6 && speed_audio_sec_>0.) {
                const double inst=std::clamp(speed_audio_sec_/eff_sec,0.01,999.9);
                speed_ema_=speed_ema_>0.?(0.45*inst+0.55*speed_ema_):inst;
                char buf[32];
                std::snprintf(buf,sizeof(buf),"%.2f",speed_ema_);
                emit_stdout(std::string("@speed\t")+buf+"\n");
            }
            speed_audio_sec_=0.;
            speed_pre_sec_=0.;
            last_speed_emit_=now;
        }
    }

    void release_output() {
        converter_.reset();
        output_.reset();
        queue_.reset();
        pcm_queue_.reset();
        output_started_=false;
        out_rate_=0;
        base_=0;
        pcm_=0;
        last_frame_={};
        reset_speed_meter();
    }

    void enter_reconnect(const std::string& reason) {
        release_output();
        spectrum_.reset();
        if (!reconnecting_) {
            emit_stdout("DAC unavailable ("+reason+"); waiting for automatic reconnection...\n");
            reconnecting_=true;
            state("reconnecting");
        }
        next_retry_=Clock::now()+2s;
    }

    void enter_suspend() {
        release_output();
        spectrum_.reset();
        suspended_=true;
        reconnecting_=false;
        emit_stdout("System suspending; released hardware DAC output.\n");
        state("reconnecting");
    }

    void exit_suspend() {
        suspended_=false;
        reconnecting_=true;
        next_retry_=Clock::now()+1s;
        std::cout<<"System resumed; reconnecting to DAC...\n";
        state("reconnecting");
    }

    void wait_queue_space(size_t need) {
        for (int tries=0;tries<250 && running() && free_space()<need;++tries) {
            dispatch_messages();
            if (output_ && output_->failed()) break;
            std::this_thread::sleep_for(2ms);
        }
    }

    void hot_swap_converter(double trim) {
        if (!converter_ || !pcm_) return;
        const auto next_opts=s_.dsp(pcm_);
        std::unique_ptr<Converter> next;
        try {
            next=std::make_unique<Converter>(next_opts);
        } catch (const std::exception& ex) {
            std::cout<<"Hot-swap skipped: "<<ex.what()<<"\n";
            return;
        }
        if (live_muted_) next->set_volume(s_.volume_db,true);
        else next->begin_fade_in(0.015);

        // Smoothly fade out the outgoing converter over ~12 ms without blocking on long FIR tails.
        if (!live_muted_ && output_ && !output_->failed()) {
            converter_->begin_fade_out(0.012);
            const size_t ramp_n=std::clamp<size_t>(pcm_/55,256,3072);
            std::vector<Frame> ramp(ramp_n,last_frame_);
            const size_t est_out=(s_.mode==L"pcm")
                ?(ramp_n*out_rate_/pcm_+512)
                :(ramp_n*out_rate_/(8*pcm_)+512);
            wait_queue_space(est_out);
            if (running() && free_space()>=est_out) {
                if (s_.mode==L"pcm") put_pcm(converter_->process_pcm(ramp,trim));
                else {
                    put(converter_->process(ramp,trim));
                    if (converter_->parallel_modulation()) {
                        std::array<Frame,128> flush{};
                        const size_t est_f=flush.size()*out_rate_/(8*pcm_)+256;
                        wait_queue_space(est_f);
                        if (running() && free_space()>=est_f)
                            put(converter_->process(flush,trim));
                    }
                }
            }
        }
        converter_=std::move(next);
        backend_=fir_backend(*converter_);
        reset_speed_meter();
        emit_route_telemetry(next_opts);
        std::cout<<"Hot-swapped DSP converter seamlessly.\n";
    }

    void emit_route_telemetry(const DspOptions& settings) {
        const bool is_pcm=s_.mode==L"pcm";
        if (is_pcm) {
            std::cout<<"PCM "<<pcm_<<" Hz -> PCM "<<out_rate_<<" Hz / "<<s_.pcm_bits
                     <<"-bit ("<<s_.pcm_shaper_name<<") | "<<backend_<<"\n";
        } else {
            std::cout<<"PCM "<<pcm_<<" Hz -> DSD"<<s_.ratio<<" / "<<base_<<" Hz family | "
                     <<backend_<<"\n";
        }
        const std::string& active_filter=pcm_<=48000?s_.one_name:s_.nx_name;
        if (settings.filter.fft_taps || settings.filter.reference!=ReferenceDesign::none)
            std::cout<<"FIR "<<active_filter<<" ("<<converter_->fir_taps()<<" taps) | look-ahead "
                     <<converter_->fir_delay_seconds()<<" s\n";
        else
            std::cout<<"FIR "<<active_filter<<" ("<<converter_->fir_taps()<<" taps/phase)\n";
    }

    void report_backend_change() {
        const auto backend=fir_backend(*converter_);
        if (backend==backend_) return;
        std::cout<<"FIR backend changed to "<<backend<<"\n";
        backend_=backend;
    }

    void put(std::span<const BytePair> data) {
        if (!data.empty()) {
            queue_->push(data);
            format_bytes_+=data.size();
        }
    }
    void put_pcm(std::span<const PcmFrame32> data) {
        if (!data.empty()) {
            pcm_queue_->push(data);
            format_bytes_+=data.size();
        }
    }
    void start_when_ready(bool force=false) {
        if (!output_started_ && running() && (force || queued()>=target_)) {
            output_->start();
            output_started_=true;
            state("playing");
            last_consumed_=pcm_queue_?pcm_queue_->consumed():queue_->consumed();
            last_progress_=Clock::now();
        }
    }
    bool start_format(unsigned rate) {
        reset_speed_meter();
        const auto settings=s_.dsp(rate);
        auto next=std::make_unique<Converter>(settings);
        const bool is_pcm=s_.mode==L"pcm";
        const unsigned desired_out_rate=is_pcm?settings.pcm_output_rate:(settings.base_rate*s_.ratio);
        if (!output_ || desired_out_rate!=out_rate_) {
            if (output_started_) {
                while (running() && queued() && !output_->failed()) {
                    dispatch_messages();
                    check();
                    std::this_thread::sleep_for(2ms);
                }
                if (running()) {
                    check();
                    // A final hardware buffer can remain queued after the ring drains.
                    const uint64_t drain_ms=is_pcm
                        ?(10+2000ull*output_->chunk()/out_rate_)
                        :(10+16000ull*output_->chunk()/out_rate_);
                    std::this_thread::sleep_for(std::chrono::milliseconds(drain_ms));
                }
            }
            if (!running()) return false;
            output_.reset();
            queue_.reset();
            pcm_queue_.reset();
            output_started_=false;
            base_=settings.base_rate;
            out_rate_=desired_out_rate;
            const unsigned eff_latency_ms=(s_.input==L"player")?std::min<unsigned>(s_.latency_ms,300u):s_.latency_ms;
            if (is_pcm) {
                target_=static_cast<size_t>(eff_latency_ms)*out_rate_/1000;
                const auto tail_reserve=(s_.one.fft_taps || s_.nx.fft_taps)?size_t(out_rate_)*5:0;
                pcm_queue_=std::make_unique<PcmQueue>(target_+out_rate_/2+tail_reserve);
                try {
                    output_=s_.output==L"native"
                        ?open_native_pcm(s_.asio,out_rate_,*pcm_queue_)
                        :open_wasapi_pcm(s_.playback,out_rate_,s_.pcm_bits,*pcm_queue_);
                } catch (const std::exception& ex) {
                    if (s_.auto_reconnect && is_transient_dac_error(ex.what())) {
                        enter_reconnect(ex.what());
                        return false;
                    }
                    throw;
                }
            } else {
                target_=static_cast<size_t>(eff_latency_ms)*out_rate_/8000;
                const auto tail_reserve=(s_.one.fft_taps || s_.nx.fft_taps)?size_t(out_rate_)*5/8:0;
                queue_=std::make_unique<DsdQueue>(target_+out_rate_/4+tail_reserve);
                try {
                    output_=s_.output==L"native"?open_native(s_.asio,out_rate_,*queue_,s_.asio_bytes,s_.asio_dsd_order)
                                                 :open_dop(s_.playback,out_rate_,*queue_);
                } catch (const std::exception& ex) {
                    if (s_.auto_reconnect && is_transient_dac_error(ex.what())) {
                        enter_reconnect(ex.what());
                        return false;
                    }
                    throw;
                }
            }
        }
        pcm_=rate;
        format_bytes_=0;
        predsp_.configure(predsp_cfg_,pcm_,false,s_.volume_db);
        std::cout<<"@predsp\t"<<predsp_.summary()<<"\n";
        if (live_muted_) next->set_volume(s_.volume_db,true);
        else if (output_started_) next->begin_fade_in(0.018);
        converter_=std::move(next);
        backend_=fir_backend(*converter_);
        reset_speed_meter();
        emit_route_telemetry(settings);
        state(output_started_?"playing":"buffering");
        return true;
    }
};

class DspWorker {
public:
    explicit DspWorker(const Settings& settings,LiveControlState& live)
        : asio_(settings.input==L"asio" || settings.input==L"player"),live_(live),
          thread_([this,&settings]{run(settings);}) {}
    ~DspWorker() { close(); }
    DspWorker(const DspWorker&)=delete;
    DspWorker& operator=(const DspWorker&)=delete;

    bool is_holding_input() const { return hold_input_.load(std::memory_order_relaxed); }
    bool is_idle_drained() const { return idle_drained_.load(std::memory_order_relaxed); }

    double input_queued_seconds() {
        std::lock_guard guard(mutex_);
        return queued_seconds_;
    }

    void flush_for_player() {
        {
            std::lock_guard guard(mutex_);
            blocks_.clear();
            queued_seconds_=0.;
            ++flush_gen_;
        }
        changed_.notify_one();
    }

    void wake() { changed_.notify_one(); }

    void push(unsigned rate,std::span<const Frame> frames) {
        if (frames.empty()) return;
        std::lock_guard guard(mutex_);
        const auto duration=double(frames.size())/rate;
        if (hold_input_.load(std::memory_order_relaxed)) {
            // While waiting for DAC reconnection or system suspend, discard backlog so player stays healthy.
            while (!blocks_.empty() && queued_seconds_+duration>0.25) {
                queued_seconds_=std::max(0.,queued_seconds_-double(blocks_.front().frames.size())/blocks_.front().rate);
                blocks_.pop_front();
            }
            blocks_.push_back({rate,{frames.begin(),frames.end()}});
            queued_seconds_+=duration;
            changed_.notify_one();
            return;
        }
        if (queued_seconds_+duration>8.) {
            // Gracefully drop stale queued PCM blocks instead of crashing the engine on transient stalls.
            size_t dropped=0;
            while (!blocks_.empty() && queued_seconds_+duration>2.) {
                queued_seconds_=std::max(0.,queued_seconds_-double(blocks_.front().frames.size())/blocks_.front().rate);
                blocks_.pop_front();
                ++dropped;
            }
            std::cout<<"Warning: PCM backlog exceeded 8 s; dropped "<<dropped<<" stale block(s) to recover.\n";
        }
        blocks_.push_back({rate,{frames.begin(),frames.end()}});
        queued_seconds_+=duration;
        changed_.notify_one();
    }
    void update_trim(SharedPcm* shared,unsigned rate) {
        const auto now=Clock::now();
        const double dt=std::chrono::duration<double>(now-last_clock_update_).count();
        last_clock_update_=now;
        const double rate_backlog=shared && rate?double(shared->queued_frames())/rate:0;
        double backlog=0;
        {
            std::lock_guard guard(mutex_);
            backlog=queued_seconds_+rate_backlog;
        }
        double request=0;
        if (clock_ready_.load()) {
            const double error=1.-fill_.load();
            if (asio_) request=std::clamp(1800.*error-4500.*std::max(0.,backlog-.025),-1400.,1400.);
            else request=std::clamp(-1100.*error+3000.*std::max(0.,backlog-.035),-1000.,1000.);
        }
        smoothed_+=(1.-std::exp(-dt/.65))*(request-smoothed_);
        trim_.store(smoothed_);
        if (shared) shared->pace_ppm.store(static_cast<int32_t>(std::lround(smoothed_)),std::memory_order_relaxed);
    }
    void close() {
        stop_=true;
        changed_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    int visual_latency_ms() const { return latency_ms_.load(std::memory_order_relaxed); }
    void emit_spectrum() {
        spectrum_.maybe_emit_with(emit_stdout,
                                  spec_delay_ms_.load(std::memory_order_relaxed),
                                  output_started_.load(std::memory_order_relaxed));
    }
    void rethrow_error() {
        std::exception_ptr error;
        { std::lock_guard guard(mutex_); error=error_; }
        if (error) std::rethrow_exception(error);
    }

private:
    struct Block { unsigned rate=0; std::vector<Frame> frames; };
    bool asio_;
    LiveControlState& live_;
    std::atomic<bool> stop_{false},clock_ready_{false},hold_input_{false},idle_drained_{true},output_started_{false};
    std::atomic<double> fill_{0.},trim_{0.};
    std::atomic<int> latency_ms_{0},spec_delay_ms_{0};
    dsd::RealtimeSpectrum spectrum_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Block> blocks_;
    uint64_t flush_gen_=0;
    double queued_seconds_=0,smoothed_=0;
    Clock::time_point last_clock_update_=Clock::now();
    std::exception_ptr error_;
    std::thread thread_;

    void run(const Settings& settings) {
        try {
            // Hardware ASIO objects and GPU contexts stay on this thread.
            const RealtimeDspThread thread_qos(settings.prefer_pcores);
            ComSession session;
            Playback playback(settings,stop_,live_,spectrum_);
            const auto idle_drain_ms=std::chrono::milliseconds(std::clamp<int>(settings.latency_ms/3,120,260));
            auto last=Clock::now();
            bool waiting=true;
            uint64_t applied_flush_gen=0;
            while (playback.running()) {
                dispatch_messages();
                playback.apply_live_updates(asio_?0.:trim_.load());
                playback.check();
                hold_input_.store(playback.is_reconnecting() || playback.is_suspended(),std::memory_order_relaxed);
                const auto target=playback.target();
                fill_.store(target?double(playback.queued())/target:0.);
                clock_ready_.store(target && playback.clock_running() && playback.has_converter() &&
                                   !playback.is_reconnecting() && !playback.is_suspended());
                const bool accept=playback.needs_pcm();
                Block next;
                bool input_pending=false;
                bool do_flush=false;
                double q_in_sec=0.;
                {
                    std::unique_lock guard(mutex_);
                    changed_.wait_for(guard,2ms,[&]{
                        return stop_.load() || flush_gen_!=applied_flush_gen || (accept && !blocks_.empty());
                    });
                    if (flush_gen_!=applied_flush_gen) {
                        applied_flush_gen=flush_gen_;
                        do_flush=true;
                    } else {
                        input_pending=!blocks_.empty();
                        if (input_pending && accept) {
                            next=std::move(blocks_.front());
                            blocks_.pop_front();
                            queued_seconds_=std::max(0.,queued_seconds_-double(next.frames.size())/next.rate);
                        }
                    }
                    q_in_sec=queued_seconds_;
                }
                const double pipe_sec=playback.pipeline_latency_seconds();
                const int pipe_ms=std::clamp(static_cast<int>(std::lround(1000.0*pipe_sec)),0,7000);
                const int est_ms=std::clamp(static_cast<int>(std::lround(1000.0*(pipe_sec+q_in_sec))),0,7000);
                spec_delay_ms_.store(pipe_ms,std::memory_order_relaxed);
                output_started_.store(playback.clock_running(),std::memory_order_relaxed);
                latency_ms_.store(est_ms,std::memory_order_relaxed);
                if (!playback.running()) break;
                if (do_flush) {
                    if (playback.has_converter()) playback.soft_finish(0.);
                    playback.reset_spectrum();
                    idle_drained_.store(true,std::memory_order_relaxed);
                    waiting=true;
                    state("waiting");
                    continue;
                }
                if (next.rate) {
                    idle_drained_.store(false,std::memory_order_relaxed);
                    playback.feed(next.rate,next.frames,asio_?0.:trim_.load());
                    const int post_ms=std::clamp(static_cast<int>(std::lround(1000.0*playback.pipeline_latency_seconds())),0,7000);
                    spec_delay_ms_.store(post_ms,std::memory_order_relaxed);
                    output_started_.store(playback.clock_running(),std::memory_order_relaxed);
                    if (!playback.is_reconnecting() && !playback.is_suspended()) {
                        last=Clock::now();
                        waiting=false;
                    }
                    continue;
                }
                if (playback.is_reconnecting() || playback.is_suspended()) {
                    waiting=true;
                    continue;
                }
                if (input_pending || Clock::now()-last<idle_drain_ms) continue;
                if (playback.has_converter()) playback.soft_finish(asio_?0.:trim_.load());
                if (!playback.queued()) {
                    idle_drained_.store(true,std::memory_order_relaxed);
                    if (!waiting) {
                        state("waiting");
                        waiting=true;
                    }
                }
            }
            playback.summary();
        } catch (...) {
            std::lock_guard guard(mutex_);
            error_=std::current_exception();
        }
    }
};

int stream(const Settings& s) {
    SetConsoleCtrlHandler(on_console,TRUE);
    std::cout<<std::unitbuf;
    const RealtimeProcessScope process_qos(s.prefer_pcores);
    const RealtimeDspThread input_qos(s.prefer_pcores);
    const HighResPoller poller;
    struct GuiStop {
        explicit GuiStop(const std::wstring& name) {
            if (name.empty()) return;
            stop_event=OpenEventW(SYNCHRONIZE,FALSE,name.c_str());
            if (!stop_event) throw std::runtime_error("Open GUI stop event");
        }
        ~GuiStop() {
            if (stop_event) CloseHandle(stop_event);
            stop_event=nullptr;
        }
    } gui(s.stop_name);
    Mapping map;
    std::unique_ptr<Capture> capture;
    std::vector<Frame> pending;
    pending.reserve(8192);
    const bool player_mode=(s.input==L"player");
    if (s.input==L"loopback") {
        if (!s.pid && (s.output==L"dop" || s.output==L"wasapi") && same_endpoint(s.capture,s.playback))
            throw std::runtime_error("Use separate loopback source and exclusive WASAPI output endpoints.");
        capture=std::make_unique<Capture>(s.capture,s.pid);
        std::cout<<"Listening to WASAPI loopback at "<<capture->rate()<<" Hz. Ctrl+C to stop.\n";
        if (s.gpu) std::cout<<"WASAPI clock adjustment uses the CPU filter.\n";
    } else if (player_mode) {
        std::cout<<"Internal direct file player ready. Waiting for track.\n";
    } else {
        map.create();
        std::cout<<"Listening for Aurallis Core virtual driver PCM. Ctrl+C to stop.\n";
    }
    if (s.prefer_pcores) {
        const auto topo=query_cpu_topology();
        if (topo.hybrid_detected)
            std::cout<<"Realtime QoS: HighQoS + MMCSS Pro Audio ("<<topo.preferred_pcores
                     <<" P-cores selected of "<<topo.total_logical<<" logical CPUs)\n";
    }
    state("waiting");
    LiveControlState live(s);
    DspWorker worker(s,live);
    LiveStdinReader stdin_reader(s.live_control || player_mode);
    dsd::AudioFileReader player_reader;
    bool player_playing=false;
    bool player_eof_pending=false;
    auto last_pos_emit=Clock::now();
    const auto emit_player_pos=[&](bool force=false) {
        if (!player_mode) return;
        const auto now=Clock::now();
        if (!force && now-last_pos_emit<200ms) return;
        last_pos_emit=now;
        const double dur=player_reader.is_open()?player_reader.duration_seconds():0.;
        const double raw_pos=player_reader.is_open()?player_reader.position_seconds():0.;
        const double lat=(player_playing || player_eof_pending)?(worker.visual_latency_ms()*0.001):0.;
        const double pos=std::clamp(raw_pos-lat,0.,dur>0.?dur:raw_pos);
        char pbuf[96];
        std::snprintf(pbuf,sizeof(pbuf),"%.2f,%.2f,%d",pos,dur,(player_playing || player_eof_pending)?1:0);
        emit_stdout(std::string("@pos\t")+pbuf+"\n");
    };
    const auto handle_live_command=[&](const std::string& line) {
        const auto sp=line.find(' ');
        const std::string cmd=sp==std::string::npos?line:line.substr(0,sp);
        const std::string arg=sp==std::string::npos?std::string{}:line.substr(sp+1);
        try {
            if (cmd=="vol" && !arg.empty()) {
                double db=0.;
                const auto end=arg.data()+arg.size();
                const auto begin=arg.data()+(arg.starts_with('+') && !arg.starts_with("+-")?1:0);
                const auto res=std::from_chars(begin,end,db);
                if (res.ec==std::errc{} && res.ptr==end && db>=-99. && db<=0.) {
                    std::lock_guard guard(live.lock);
                    live.volume_db=db;
                    ++live.vol_gen;
                    worker.wake();
                }
            } else if (cmd=="mute" && !arg.empty()) {
                const bool m=(arg=="1" || arg=="true" || arg=="on");
                std::lock_guard guard(live.lock);
                live.muted=m;
                ++live.vol_gen;
                worker.wake();
            } else if (cmd=="1x" && !arg.empty()) {
                const auto f=filter_from(arg);
                std::lock_guard guard(live.lock);
                live.one=f;
                live.one_name=arg;
                live.one_dirty=true;
                ++live.dsp_gen;
                worker.wake();
            } else if (cmd=="nx" && !arg.empty()) {
                const auto f=filter_from(arg);
                std::lock_guard guard(live.lock);
                live.nx=f;
                live.nx_name=arg;
                live.nx_dirty=true;
                ++live.dsp_gen;
                worker.wake();
            } else if (cmd=="mod" && !arg.empty()) {
                const auto& preset=modulator_preset(arg);
                std::lock_guard guard(live.lock);
                const auto limit=live.seg_threads>=2?512u:preset.playback_limit[trellis_avx512_available()];
                if (preset.settings.high_rate && s.ratio<512) return;
                if (preset.settings.beam && s.ratio>limit) return;
                live.noise=preset.settings;
                live.mod_name=arg;
                live.mod_dirty=true;
                ++live.dsp_gen;
                worker.wake();
            } else if (cmd=="seg" && !arg.empty()) {
                unsigned thr=0;
                bool ec=false;
                if (arg=="0" || arg=="seq") { thr=0; ec=false; }
                else if (arg=="4e") { thr=4; ec=true; }
                else if (arg=="4p") { thr=4; ec=false; }
                else if (arg=="6p") { thr=6; ec=false; }
                else if (arg=="8p") { thr=8; ec=false; }
                else return;
                std::lock_guard guard(live.lock);
                live.seg_threads=thr;
                live.seg_ecores=ec;
                live.seg_dirty=true;
                ++live.dsp_gen;
                worker.wake();
            } else if (cmd=="shaper" && !arg.empty()) {
                const auto ps=pcm_shaper_from(arg);
                std::lock_guard guard(live.lock);
                live.pcm_shaper=ps;
                live.pcm_shaper_name=arg;
                live.shaper_dirty=true;
                ++live.dsp_gen;
                worker.wake();
            } else if (cmd=="suspend") {
                std::lock_guard guard(live.lock);
                live.suspended=true;
                ++live.power_gen;
                worker.wake();
            } else if (cmd=="resume") {
                std::lock_guard guard(live.lock);
                live.suspended=false;
                ++live.power_gen;
                worker.wake();
            } else if (cmd=="amp" && !arg.empty()) {
                AmpOptions next{};
                if (!parse_amp_options(arg,next)) return;
                std::lock_guard guard(live.lock);
                live.amp=next;
                ++live.amp_gen;
                worker.wake();
            } else if (cmd=="predsp" && !arg.empty()) {
                const auto* u8b=reinterpret_cast<const char8_t*>(arg.data());
                const std::filesystem::path p(u8b,u8b+arg.size());
                auto cfg=PreDspConfig::load_file(p);
                std::lock_guard guard(live.lock);
                live.predsp=std::move(cfg);
                ++live.predsp_gen;
                worker.wake();
            } else if (player_mode && cmd=="play" && !arg.empty()) {
                const auto* u8b=reinterpret_cast<const char8_t*>(arg.data());
                const std::filesystem::path p(u8b,u8b+arg.size());
                player_playing=false;
                player_eof_pending=false;
                worker.flush_for_player();
                try {
                    player_reader.open(p);
                    const auto& ti=player_reader.info();
                    char tbuf[192];
                    std::snprintf(tbuf,sizeof(tbuf),"%u,%u,%u,%.2f,%s",
                        ti.sample_rate,ti.channels,ti.bits_per_sample,ti.duration_sec,ti.codec.c_str());
                    emit_stdout(std::string("@track\t")+tbuf+"\n");
                    player_playing=true;
                    emit_player_pos(true);
                } catch (const std::exception& ex) {
                    player_reader.close();
                    emit_stdout(std::string("@playerr\t")+ex.what()+"\n");
                    emit_player_pos(true);
                }
            } else if (player_mode && cmd=="pause") {
                if (player_playing) {
                    const double lat=worker.visual_latency_ms()*0.001;
                    const double target=std::max(0.,player_reader.position_seconds()-lat);
                    player_playing=false;
                    player_eof_pending=false;
                    worker.flush_for_player();
                    if (player_reader.is_open()) player_reader.seek(target);
                    emit_player_pos(true);
                }
            } else if (player_mode && cmd=="resume_play") {
                if (player_reader.is_open() && !player_playing) {
                    player_eof_pending=false;
                    player_playing=true;
                    emit_player_pos(true);
                }
            } else if (player_mode && cmd=="seek" && !arg.empty()) {
                double sec=0.;
                const auto end=arg.data()+arg.size();
                const auto res=std::from_chars(arg.data(),end,sec);
                if (res.ec==std::errc{} && player_reader.is_open()) {
                    const bool was_playing=player_playing || player_eof_pending;
                    player_eof_pending=false;
                    worker.flush_for_player();
                    player_reader.seek(sec);
                    player_playing=was_playing;
                    emit_player_pos(true);
                }
            } else if (player_mode && cmd=="stop_play") {
                player_playing=false;
                player_eof_pending=false;
                player_reader.close();
                worker.flush_for_player();
                emit_player_pos(true);
            }
        } catch (const std::exception& ex) {
            std::cout<<"Live command ignored ("<<cmd<<"): "<<ex.what()<<"\n";
        }
    };
    unsigned last_rate=0;
    while (!stopping()) {
        dispatch_messages();
        stdin_reader.poll(handle_live_command);
        worker.rethrow_error();
        pending.clear();
        if (player_mode) {
            if (player_playing && player_reader.is_open()) {
                if (worker.input_queued_seconds()<0.30) {
                    const size_t got=player_reader.read(pending,2048);
                    if (got>0) {
                        worker.push(player_reader.info().sample_rate,pending);
                    } else {
                        player_playing=false;
                        player_eof_pending=true;
                    }
                }
            } else if (player_eof_pending) {
                if (worker.is_idle_drained()) {
                    player_eof_pending=false;
                    emit_player_pos(true);
                    emit_stdout("@eof\t\n");
                }
            }
            emit_player_pos(false);
        } else if (capture) {
            capture->poll(pending);
            for (size_t i=0;i<pending.size();i+=2048) {
                worker.push(capture->rate(),std::span<const Frame>(pending).subspan(i,std::min(size_t(2048),pending.size()-i)));
            }
            worker.update_trim(nullptr,capture->rate());
        } else {
            auto* shared=map.get();
            if (shared->dropped.load()) {
                if (worker.is_holding_input()) shared->dropped.store(0,std::memory_order_relaxed);
                else throw std::runtime_error("ASIO input ring overflow");
            }
            for (unsigned batch=0;batch<16 && shared->front();++batch) {
                pending.clear();
                last_rate=shared->front()->rate;
                while (const auto* packet=shared->front()) {
                    if (packet->rate!=last_rate || pending.size()+packet->length>4096) break;
                    if (!packet->length || packet->length>packet_frames || !supported_pcm(last_rate))
                        throw std::runtime_error("Invalid ASIO PCM packet");
                    pending.insert(pending.end(),packet->pcm,packet->pcm+packet->length);
                    shared->pop();
                }
                worker.push(last_rate,pending);
            }
            worker.update_trim(shared,last_rate);
        }
        worker.emit_spectrum();
        poller.sleep_100ns(10000); // 1.0 ms high-resolution waitable timer
    }
    worker.close();
    worker.rethrow_error();
    return 0;
}
}

int wmain(int argc,wchar_t** argv) {
    try {
        SetConsoleOutputCP(CP_UTF8);
        const auto s=arguments(argc,argv);
        if (s.help) { usage(); return 0; }
        if (s.profiles) { print_profiles(true); return 0; }
        if (s.self_test) { dsd::run_self_test(executable_directory()); return 0; }
        if (s.dsp_test) { dsd::run_dsp_test(executable_directory()); return 0; }
        if (s.cuda_test) {
            dsd::run_gpu_fdl_test(executable_directory(),true,s.gpu_device.empty()?nullptr:s.gpu_device.c_str());
            return 0;
        }
        if (s.bench) { benchmark(s); return 0; }
        if (s.test_trellis_segments) { run_trellis_segment_quality_test(s); return 0; }
        if (s.audit) { run_dsp_audit(); return 0; }
        ComSession session;
        if (s.list || s.list_tsv) {
            if (s.list_tsv) print_profiles();
            dsd::list_devices(s.list_tsv);
            print_gpus(s.list_tsv);
            return 0;
        }
        if (s.diagnose) {
            std::cout<<"=== Engine Environment ===\n"
                     <<"Version : 1.3.0\n"
                     <<"AVX-512 : "<<(trellis_avx512_available()?"available":"not available")<<"\n";
            print_gpus(false);
            std::cout<<"\n=== Audio Devices ===\n";
            dsd::list_devices(false);
            if (!s.asio.empty()) {
                std::cout<<"\n";
                try { dsd::diagnose_native(s.asio); }
                catch (const std::exception& ex) { std::cout<<"ASIO Diagnostic Error: "<<ex.what()<<"\n"; }
            }
            return 0;
        }
        if (s.probe) {
            if (s.mode==L"pcm") dsd::probe_native_pcm(s.asio,s.pcm_target_rate(s.bench_rate));
            else dsd::probe_native(s.asio,s.ratio*s.base(s.bench_rate));
            return 0;
        }
        return stream(s);
    } catch (const std::exception& e) {
        std::cerr<<"Aurallis Core: "<<e.what()<<"\n";
        return 1;
    }
}
