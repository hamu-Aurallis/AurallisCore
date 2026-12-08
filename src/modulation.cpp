#include "modulation.hpp"
#include "noise_transfer.hpp"
#include "realtime_qos.hpp"
#include "trellis.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <immintrin.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>



namespace dsd {
namespace {
// Each vector state holds the two independent audio channels.
class Modulator {
public:
    Modulator(NoiseShaper preset,unsigned bit_rate,double gain)
        :transfer_(preset,bit_rate),dither_(preset.dither),gain_(_mm_set1_pd(gain*preset.drive)),
         maximum_(_mm_set1_pd(preset.clamp_limit)),minimum_(_mm_set1_pd(-preset.clamp_limit)) {}

    uint32_t bit(Frame input) {
        const auto pcm=_mm_loadu_pd(&input.l);
        const auto absolute=_mm_andnot_pd(_mm_set1_pd(-0.),pcm);
        const auto finite=_mm_cmpord_pd(_mm_sub_pd(pcm,pcm),_mm_setzero_pd());
        max_pcm_=_mm_max_pd(max_pcm_,_mm_and_pd(absolute,finite));
        const auto x=_mm_mul_pd(_mm_and_pd(pcm,finite),gain_);
        overloads+=std::popcount(static_cast<unsigned>(_mm_movemask_pd(
            _mm_or_pd(_mm_cmpgt_pd(x,maximum_),_mm_cmplt_pd(x,minimum_)))));
        auto feedback=_mm_add_pd(states_[0],states_[2]);
        feedback=_mm_add_pd(feedback,transfer_.pairs==3?_mm_add_pd(states_[4],states_[6]):states_[4]);
        const auto t=_mm_add_pd(_mm_min_pd(maximum_,_mm_max_pd(minimum_,x)),feedback);
        if (_mm_movemask_pd(_mm_and_pd(_mm_cmpge_pd(t,_mm_set1_pd(-8.)),
                                       _mm_cmple_pd(t,_mm_set1_pd(8.))))!=3) {
            for (auto& state:states_) state=_mm_setzero_pd();
            ++resets;
            return (sequence_++&1)?3:0;
        }
        const auto u=dither_==0?t:_mm_add_pd(t,_mm_setr_pd(noise(0),noise(1)));
        const auto positive=_mm_cmpge_pd(u,_mm_setzero_pd());
        const auto quantized=_mm_blendv_pd(_mm_set1_pd(-1),_mm_set1_pd(1),positive);
        auto e=_mm_sub_pd(quantized,t);
        for (unsigned i=0;i<transfer_.pairs;++i) {
            const auto v=_mm_add_pd(e,states_[2*i]);
            states_[2*i]=_mm_fnmadd_pd(_mm_set1_pd(transfer_.a1[i]),v,
                _mm_fmadd_pd(_mm_set1_pd(transfer_.b1[i]),e,states_[2*i+1]));
            states_[2*i+1]=_mm_fnmadd_pd(_mm_set1_pd(transfer_.a2[i]),v,e);
            e=v;
        }
        auto& last=states_[2*transfer_.pairs];
        last=_mm_fmsub_pd(_mm_set1_pd(transfer_.last),_mm_add_pd(e,last),e);
        return static_cast<uint32_t>(_mm_movemask_pd(positive));
    }
    double peak() const {
        return _mm_cvtsd_f64(_mm_max_sd(max_pcm_,_mm_unpackhi_pd(max_pcm_,max_pcm_)));
    }
    uint64_t overloads=0,resets=0;
private:
    NoiseTransfer transfer_;
    double dither_=0;
    __m128d gain_,maximum_,minimum_,max_pcm_{};
    alignas(16) __m128d states_[7]{};
    uint64_t seed_[2]={0x89b62a4bef0c5915ull,0xac872e47e3c42ca9ull};
    unsigned sequence_=0;
    uint64_t random(unsigned ch) {
        constexpr uint64_t step[]={0x9e3779b97f4a7c15ull,0xd1342543de82ef95ull};
        uint64_t z=(seed_[ch]+=step[ch]);
        z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;
        z=(z^(z>>27))*0x94d049bb133111ebull;
        return z^(z>>31);
    }
    double noise(unsigned ch) {
        const auto first=random(ch)>>11;
        const auto second=random(ch)>>11;
        return (double(first)+double(second)-0x1p53)*(dither_*0x1p-53);
    }
};

class BlockWorker {
public:
    explicit BlockWorker(std::function<void()> work)
        :work_(std::move(work)),thread_([this]{run();}) {}
    ~BlockWorker() {
        {
            const std::lock_guard guard(lock_);
            stopping_=true;
        }
        changed_.notify_one();
        thread_.join();
    }
    void start() {
        {
            const std::lock_guard guard(lock_);
            busy_=true;
        }
        changed_.notify_one();
    }
    void wait() {
        std::unique_lock guard(lock_);
        changed_.wait(guard,[this]{return !busy_;});
        if (error_) std::rethrow_exception(error_);
    }
private:
    std::function<void()> work_;
    std::mutex lock_;
    std::condition_variable changed_;
    std::exception_ptr error_;
    bool busy_=false,stopping_=false;
    std::thread thread_;

    void run() {
        // Prevent Windows 11 EcoQoS clock throttling and E-core migration on
        // hybrid CPUs (e.g. Intel Core Ultra 200S / 12th-14th Gen) during Aurallis7.
        const RealtimeDspThread realtime_qos;
        std::unique_lock guard(lock_);
        for (;;) {
            changed_.wait(guard,[this]{return busy_ || stopping_;});
            if (!busy_) return;
            guard.unlock();
            try { work_(); }
            catch (...) { error_=std::current_exception(); }
            guard.lock();
            busy_=false;
            changed_.notify_all();
            if (stopping_) return;
        }
    }
};
}

struct ModulationPipeline::Impl {
    Impl(NoiseShaper preset,unsigned rate,double gain,unsigned skip,bool parallel)
        :stereo(preset,rate,gain),discard(skip) {
        if (preset.beam) {
            for (unsigned channel=0;channel<2;++channel)
                trellis[channel]=make_trellis(preset,rate,gain,skip,channel);
            if (parallel) {
                worker=std::make_unique<BlockWorker>([this]{render_channel<0>();});
                right_worker=std::make_unique<BlockWorker>([this]{render_channel<1>();});
            }
        } else if (parallel) worker=std::make_unique<BlockWorker>([this]{render();});
    }

    Modulator stereo;
    unsigned discard,used=0;
    BytePair partial{};
    std::vector<Frame> input;
    std::vector<BytePair> output;
    std::array<std::unique_ptr<TrellisChannel>,2> trellis;
    std::array<std::vector<uint8_t>,2> mono_output;
    ModulationStats published;
    bool in_flight=false;
    std::array<double,2> last_sec_{0.,0.};
    double total_mod_sec_=0.;
    std::unique_ptr<BlockWorker> worker,right_worker;

    template<unsigned Channel> void render_channel() {
        const auto t0=std::chrono::steady_clock::now();
        trellis[Channel]->render(input,mono_output[Channel]);
        last_sec_[Channel]=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    }

    void publish_trellis(std::vector<BytePair>& out) {
        auto& left=mono_output[0];
        auto& right=mono_output[1];
        if (left.size()!=right.size()) throw std::logic_error("Trellis stereo channels lost alignment");
        out.resize(left.size());
        for (size_t i=0;i<left.size();++i) out[i]={left[i],right[i]};
        published={};
        for (const auto& channel:trellis) {
            const auto& stats=channel->stats();
            published.overloads+=stats.overloads;
            published.resets+=stats.resets;
            published.peak=std::max(published.peak,stats.peak);
        }
    }

    void render() {
        const auto t0=std::chrono::steady_clock::now();
        const auto skip=std::min<size_t>(discard,input.size());
        for (size_t i=0;i<skip;++i) stereo.bit(input[i]);
        discard-=static_cast<unsigned>(skip);
        size_t at=skip;
        if (used) {
            while (at<input.size() && used<8) {
                const auto bits=stereo.bit(input[at++]);
                partial.l|=(bits&1)<<used;
                partial.r|=(bits>>1)<<used++;
            }
            if (used==8) {
                output.push_back(partial);
                used=0;
                partial={};
            }
        }
        const auto blocks=(input.size()-at)/8;
        const auto first=output.size();
        output.resize(first+blocks);
        for (size_t i=0;i<blocks;++i) {
            unsigned left=0,right=0;
            for (unsigned bit=0;bit<8;++bit) {
                const auto bits=stereo.bit(input[at++]);
                left|=(bits&1)<<bit;
                right|=(bits>>1)<<bit;
            }
            output[first+i]={static_cast<uint8_t>(left),static_cast<uint8_t>(right)};
        }
        for (;at<input.size();++at) {
            const auto bits=stereo.bit(input[at]);
            partial.l|=(bits&1)<<used;
            partial.r|=(bits>>1)<<used++;
        }
        last_sec_[0]=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    }
};

ModulationPipeline::ModulationPipeline(NoiseShaper preset,unsigned rate,double gain,unsigned discard,bool parallel)
    :impl_(std::make_unique<Impl>(preset,rate,gain,discard,parallel)) {}
ModulationPipeline::~ModulationPipeline()=default;
void ModulationPipeline::submit(std::vector<Frame>& frames) {
    auto& s=*impl_;
    if (s.in_flight) throw std::logic_error("Modulation block still in flight");
    if (frames.empty()) return;
    frames.swap(s.input);
    frames.clear();
    s.output.clear();
    s.in_flight=true;
    if (s.worker) s.worker->start();
    if (s.right_worker) s.right_worker->start();
    if (s.worker) return;
    if (s.trellis[0]) {
        s.render_channel<0>();
        s.render_channel<1>();
    }
    else s.render();
}
void ModulationPipeline::collect(std::vector<BytePair>& out) {
    auto& s=*impl_;
    if (!s.in_flight) return;
    if (s.worker) s.worker->wait();
    if (s.right_worker) s.right_worker->wait();
    if (s.trellis[0]) {
        s.total_mod_sec_+=s.right_worker?std::max(s.last_sec_[0],s.last_sec_[1]):(s.last_sec_[0]+s.last_sec_[1]);
        s.publish_trellis(out);
    } else {
        s.total_mod_sec_+=s.last_sec_[0];
        out.swap(s.output);
        s.published={s.stereo.overloads,s.stereo.resets,s.stereo.peak()};
    }
    s.in_flight=false;
}
const ModulationStats& ModulationPipeline::stats() const { return impl_->published; }
bool ModulationPipeline::parallel() const { return impl_->worker!=nullptr; }
double ModulationPipeline::busy_seconds() const { return impl_->total_mod_sec_; }
}
