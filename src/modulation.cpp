#include "modulation.hpp"
#include "noise_transfer.hpp"
#include "realtime_qos.hpp"

#ifndef AURALLIS_ENABLE_TRELLIS
#if (defined(__x86_64__) || defined(_M_X64)) && !defined(__ANDROID__)
#define AURALLIS_ENABLE_TRELLIS 1
#else
#define AURALLIS_ENABLE_TRELLIS 0
#endif
#endif

#if AURALLIS_ENABLE_TRELLIS
#include "trellis.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace dsd {
namespace {

// Lightweight stereo FP64 5th/7th/9th-order SDM modulator (sdm5-* / sdm7-* / sdm9-*) for ARM64 NEON & x86_64 SSE2/FMA.
class Modulator {
public:
    Modulator(NoiseShaper preset, unsigned bit_rate, double gain)
        : transfer_(preset, bit_rate),
          dither_(preset.dither),
#if defined(__aarch64__)
          gain_(vdupq_n_f64(gain * preset.drive)),
          maximum_(vdupq_n_f64(preset.clamp_limit)),
          minimum_(vdupq_n_f64(-preset.clamp_limit)),
          max_pcm_(vdupq_n_f64(0.0))
#elif defined(__x86_64__) || defined(_M_X64)
          gain_(_mm_set1_pd(gain * preset.drive)),
          maximum_(_mm_set1_pd(preset.clamp_limit)),
          minimum_(_mm_set1_pd(-preset.clamp_limit)),
          max_pcm_(_mm_setzero_pd())
#else
          gain_(gain * preset.drive),
          maximum_(preset.clamp_limit),
          minimum_(-preset.clamp_limit),
          max_pcm_(0.0)
#endif
    {}

    uint32_t bit(Frame input) {
#if defined(__aarch64__)
        const float64x2_t zero = vdupq_n_f64(0.0);
        const float64x2_t pcm = vld1q_f64(&input.l);
        const float64x2_t absolute = vabsq_f64(pcm);
        const uint64x2_t finite = vceqq_f64(vsubq_f64(pcm, pcm), zero);
        max_pcm_ = vmaxq_f64(max_pcm_, vbslq_f64(finite, absolute, zero));
        const float64x2_t x = vmulq_f64(vbslq_f64(finite, pcm, zero), gain_);
        const uint64x2_t ov = vorrq_u64(vcgtq_f64(x, maximum_), vcltq_f64(x, minimum_));
        if (vgetq_lane_u64(ov, 0)) ++overloads;
        if (vgetq_lane_u64(ov, 1)) ++overloads;

        float64x2_t feedback = vaddq_f64(states_[0], states_[2]);
        feedback = vaddq_f64(feedback, transfer_.pairs >= 3 ? vaddq_f64(states_[4], states_[6]) : states_[4]);
        if (transfer_.pairs == 4) feedback = vaddq_f64(feedback, states_[8]);
        const float64x2_t t = vaddq_f64(vminq_f64(maximum_, vmaxq_f64(minimum_, x)), feedback);
        const uint64x2_t safe = vandq_u64(vcgeq_f64(t, vdupq_n_f64(-8.0)), vcleq_f64(t, vdupq_n_f64(8.0)));
        if ((vgetq_lane_u64(safe, 0) & vgetq_lane_u64(safe, 1)) == 0) {
            for (auto& state : states_) state = zero;
            ++resets;
            return (sequence_++ & 1) ? 3u : 0u;
        }
        float64x2_t u = t;
        if (dither_ != 0.0) {
            const double nv[2] = {noise(0), noise(1)};
            u = vaddq_f64(t, vld1q_f64(nv));
        }
        const uint64x2_t positive = vcgeq_f64(u, zero);
        const float64x2_t quantized = vbslq_f64(positive, vdupq_n_f64(1.0), vdupq_n_f64(-1.0));
        float64x2_t e = vsubq_f64(quantized, t);
        for (unsigned i = 0; i < transfer_.pairs; ++i) {
            const float64x2_t v = vaddq_f64(e, states_[2 * i]);
            const float64x2_t tmp = vfmaq_f64(states_[2 * i + 1], vdupq_n_f64(transfer_.b1[i]), e);
            states_[2 * i] = vfmsq_f64(tmp, vdupq_n_f64(transfer_.a1[i]), v);
            states_[2 * i + 1] = vfmsq_f64(e, vdupq_n_f64(transfer_.a2[i]), v);
            e = v;
        }
        auto& last = states_[2 * transfer_.pairs];
        last = vfmaq_f64(vnegq_f64(e), vdupq_n_f64(transfer_.last), vaddq_f64(e, last));
        const uint32_t b0 = vgetq_lane_u64(positive, 0) ? 1u : 0u;
        const uint32_t b1 = vgetq_lane_u64(positive, 1) ? 2u : 0u;
        return b0 | b1;
#elif defined(__x86_64__) || defined(_M_X64)
        const auto pcm = _mm_loadu_pd(&input.l);
        const auto absolute = _mm_andnot_pd(_mm_set1_pd(-0.), pcm);
        const auto finite = _mm_cmpord_pd(_mm_sub_pd(pcm, pcm), _mm_setzero_pd());
        max_pcm_ = _mm_max_pd(max_pcm_, _mm_and_pd(absolute, finite));
        const auto x = _mm_mul_pd(_mm_and_pd(pcm, finite), gain_);
        overloads += std::popcount(static_cast<unsigned>(_mm_movemask_pd(
            _mm_or_pd(_mm_cmpgt_pd(x, maximum_), _mm_cmplt_pd(x, minimum_)))));
        auto feedback = _mm_add_pd(states_[0], states_[2]);
        feedback = _mm_add_pd(feedback, transfer_.pairs >= 3 ? _mm_add_pd(states_[4], states_[6]) : states_[4]);
        if (transfer_.pairs == 4) feedback = _mm_add_pd(feedback, states_[8]);
        const auto t = _mm_add_pd(_mm_min_pd(maximum_, _mm_max_pd(minimum_, x)), feedback);
        if (_mm_movemask_pd(_mm_and_pd(_mm_cmpge_pd(t, _mm_set1_pd(-8.)),
                                       _mm_cmple_pd(t, _mm_set1_pd(8.)))) != 3) {
            for (auto& state : states_) state = _mm_setzero_pd();
            ++resets;
            return (sequence_++ & 1) ? 3u : 0u;
        }
        const auto u = dither_ == 0 ? t : _mm_add_pd(t, _mm_setr_pd(noise(0), noise(1)));
        const auto positive = _mm_cmpge_pd(u, _mm_setzero_pd());
        const auto quantized = _mm_blendv_pd(_mm_set1_pd(-1), _mm_set1_pd(1), positive);
        auto e = _mm_sub_pd(quantized, t);
        for (unsigned i = 0; i < transfer_.pairs; ++i) {
            const auto v = _mm_add_pd(e, states_[2 * i]);
            states_[2 * i] = _mm_fnmadd_pd(_mm_set1_pd(transfer_.a1[i]), v,
                _mm_fmadd_pd(_mm_set1_pd(transfer_.b1[i]), e, states_[2 * i + 1]));
            states_[2 * i + 1] = _mm_fnmadd_pd(_mm_set1_pd(transfer_.a2[i]), v, e);
            e = v;
        }
        auto& last = states_[2 * transfer_.pairs];
        last = _mm_fmsub_pd(_mm_set1_pd(transfer_.last), _mm_add_pd(e, last), e);
        return static_cast<uint32_t>(_mm_movemask_pd(positive));
#else
        const double pl = std::isfinite(input.l) ? input.l : 0.0;
        const double pr = std::isfinite(input.r) ? input.r : 0.0;
        max_pcm_ = std::max({max_pcm_, std::abs(pl), std::abs(pr)});
        const double xl = pl * gain_, xr = pr * gain_;
        if (xl > maximum_ || xl < minimum_) ++overloads;
        if (xr > maximum_ || xr < minimum_) ++overloads;
        double fbl = (states_[0].l + states_[2].l) + (transfer_.pairs >= 3 ? (states_[4].l + states_[6].l) : states_[4].l) + (transfer_.pairs == 4 ? states_[8].l : 0.0);
        double fbr = (states_[0].r + states_[2].r) + (transfer_.pairs >= 3 ? (states_[4].r + states_[6].r) : states_[4].r) + (transfer_.pairs == 4 ? states_[8].r : 0.0);
        const double tl = std::clamp(xl, minimum_, maximum_) + fbl;
        const double tr = std::clamp(xr, minimum_, maximum_) + fbr;
        if (!(tl >= -8.0 && tl <= 8.0 && tr >= -8.0 && tr <= 8.0)) {
            for (auto& state : states_) state = {0.0, 0.0};
            ++resets;
            return (sequence_++ & 1) ? 3u : 0u;
        }
        const double ul = dither_ == 0.0 ? tl : tl + noise(0);
        const double ur = dither_ == 0.0 ? tr : tr + noise(1);
        const bool pos_l = ul >= 0.0, pos_r = ur >= 0.0;
        double el = (pos_l ? 1.0 : -1.0) - tl;
        double er = (pos_r ? 1.0 : -1.0) - tr;
        for (unsigned i = 0; i < transfer_.pairs; ++i) {
            const double vl = el + states_[2 * i].l;
            const double vr = er + states_[2 * i].r;
            states_[2 * i].l = std::fma(transfer_.b1[i], el, states_[2 * i + 1].l) - transfer_.a1[i] * vl;
            states_[2 * i].r = std::fma(transfer_.b1[i], er, states_[2 * i + 1].r) - transfer_.a1[i] * vr;
            states_[2 * i + 1].l = el - transfer_.a2[i] * vl;
            states_[2 * i + 1].r = er - transfer_.a2[i] * vr;
            el = vl; er = vr;
        }
        auto& last = states_[2 * transfer_.pairs];
        last.l = transfer_.last * (el + last.l) - el;
        last.r = transfer_.last * (er + last.r) - er;
        return (pos_l ? 1u : 0u) | (pos_r ? 2u : 0u);
#endif
    }

    double peak() const {
#if defined(__aarch64__)
        return std::max(vgetq_lane_f64(max_pcm_, 0), vgetq_lane_f64(max_pcm_, 1));
#elif defined(__x86_64__) || defined(_M_X64)
        return _mm_cvtsd_f64(_mm_max_sd(max_pcm_, _mm_unpackhi_pd(max_pcm_, max_pcm_)));
#else
        return max_pcm_;
#endif
    }

    uint64_t overloads = 0, resets = 0;

private:
    NoiseTransfer transfer_;
    double dither_ = 0;
#if defined(__aarch64__)
    float64x2_t gain_, maximum_, minimum_, max_pcm_;
    alignas(16) float64x2_t states_[9]{};
#elif defined(__x86_64__) || defined(_M_X64)
    __m128d gain_, maximum_, minimum_, max_pcm_;
    alignas(16) __m128d states_[9]{};
#else
    double gain_, maximum_, minimum_, max_pcm_;
    Frame states_[9]{};
#endif
    uint64_t seed_[2] = {0x89b62a4bef0c5915ull, 0xac872e47e3c42ca9ull};
    unsigned sequence_ = 0;

    uint64_t random(unsigned ch) {
        constexpr uint64_t step[] = {0x9e3779b97f4a7c15ull, 0xd1342543de82ef95ull};
        uint64_t z = (seed_[ch] += step[ch]);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double noise(unsigned ch) {
        const auto first = random(ch) >> 11;
        const auto second = random(ch) >> 11;
        return (double(first) + double(second) - 0x1p53) * (dither_ * 0x1p-53);
    }
};

class BlockWorker {
public:
    explicit BlockWorker(std::function<void()> work)
        : work_(std::move(work)), thread_([this] { run(); }) {}
    ~BlockWorker() {
        {
            const std::lock_guard guard(lock_);
            stopping_ = true;
        }
        changed_.notify_one();
        thread_.join();
    }
    void start() {
        {
            const std::lock_guard guard(lock_);
            busy_ = true;
        }
        changed_.notify_one();
    }
    void wait() {
        std::unique_lock guard(lock_);
        changed_.wait(guard, [this] { return !busy_; });
        if (error_) std::rethrow_exception(error_);
    }

    int32_t tid() const { return tid_.load(std::memory_order_acquire); }

private:
    std::function<void()> work_;
    std::mutex lock_;
    std::condition_variable changed_;
    std::exception_ptr error_;
    bool busy_ = false, stopping_ = false;
    std::atomic<int32_t> tid_{0};
    std::thread thread_;

    void run() {
        const RealtimeDspThread realtime_qos("AurallisMod", false);
        tid_.store(current_thread_tid(), std::memory_order_release);
        std::unique_lock guard(lock_);
        for (;;) {
            changed_.wait(guard, [this] { return busy_ || stopping_; });
            if (!busy_) return;
            guard.unlock();
            try { work_(); }
            catch (...) { error_ = std::current_exception(); }
            guard.lock();
            busy_ = false;
            changed_.notify_all();
            if (stopping_) return;
        }
    }
};

#if AURALLIS_ENABLE_TRELLIS
// Segment-parallel trellis worker pool (100% bit-pure raw Aurallis7 output, opt-in via segment_threads >= 2).
class SegmentParallelEngine {
public:
    SegmentParallelEngine(NoiseShaper preset,unsigned rate,double gain,unsigned skip,
                          unsigned threads,unsigned segment_ms,unsigned warmup_ms,bool force_ecores)
        :preset_(preset),rate_(rate),gain_(gain),
         eff_gain_(gain*preset.drive),ceiling_(preset.clamp_limit),discard_(skip),
         seg_samples_(std::max<size_t>(8,(static_cast<size_t>(rate)*std::max(10u,segment_ms)/1000)&~size_t(7))),
         warm_samples_((static_cast<size_t>(rate)*warmup_ms/1000)&~size_t(7)),
         overlap_bytes_(4096),
         overlap_samples_(overlap_bytes_*8),
         tail_lookahead_((static_cast<size_t>(preset.traceback)+1)&~size_t(1)),
         max_in_flight_(std::clamp<size_t>(threads/2+1,2,4)),
         worker_count_(std::max(2u,threads)),
         force_ecores_(force_ecores) {
        workers_.reserve(worker_count_);
        for (unsigned i=0;i<worker_count_;++i) {
            workers_.emplace_back([this]{worker_loop();});
        }
    }

    ~SegmentParallelEngine() {
        {
            std::lock_guard guard(mutex_);
            stopping_=true;
        }
        task_cv_.notify_all();
        for (auto& w:workers_) {
            if (w.joinable()) w.join();
        }
    }

    void submit(std::vector<Frame>& frames) {
        size_t offset=0;
        if (discard_>0) {
            const size_t drop=std::min<size_t>(discard_,frames.size());
            discard_-=static_cast<unsigned>(drop);
            offset=drop;
        }
        if (offset<frames.size()) {
            pending_.insert(pending_.end(),frames.begin()+static_cast<std::ptrdiff_t>(offset),frames.end());
        }
        frames.clear();
        while (pending_.size()>=seg_samples_+overlap_samples_+tail_lookahead_) {
            dispatch_segment(seg_samples_,false);
        }
        update_buffered_samples();
    }

    void collect(std::vector<BytePair>& out,bool drain_all=false) {
        for (;;) {
            std::shared_ptr<SegmentJob> front;
            {
                std::unique_lock guard(mutex_);
                if (in_flight_.empty()) break;
                front=in_flight_.front();
                if (drain_all || in_flight_.size()>=max_in_flight_) {
                    done_cv_.wait(guard,[&]{return front->done_count==2 || front->error!=nullptr;});
                } else if (front->done_count<2 && !front->error) {
                    break;
                }
                in_flight_.pop_front();
            }
            if (front->error) std::rethrow_exception(front->error);
            const auto& left=front->mono[0];
            const auto& right=front->mono[1];
            if (left.size()!=right.size())
                throw std::logic_error("Segment-parallel trellis stereo channels lost alignment");
            const size_t main_bytes=front->main_bytes;
            const size_t main_samples=main_bytes*8;
            in_flight_samples_=in_flight_samples_>=main_samples?(in_flight_samples_-main_samples):0;
            const size_t ov_bytes=front->has_overlap?overlap_bytes_:0;
            if (left.size()<main_bytes+ov_bytes)
                throw std::logic_error("Segment-parallel trellis output truncated");
            const size_t base=out.size();
            out.resize(base+main_bytes);
            if (!has_prev_overlap_) {
                for (size_t i=0;i<main_bytes;++i) out[base+i]={left[i],right[i]};
            } else {
                const size_t ov=std::min(prev_overlap_[0].size(),main_bytes);
                const size_t total_bits=ov*8;
                auto find_splice_bit=[&](const std::vector<uint8_t>& pa,const std::vector<uint8_t>& pb) -> size_t {
                    if (total_bits<64) return total_bits/2;
                    std::vector<int64_t> dsum(total_bits);
                    int64_t acc=0;
                    long double sum_acc=0.0L;
                    for (size_t i=0;i<ov;++i) {
                        const uint8_t a=pa[i], b=pb[i];
                        for (unsigned bit=0;bit<8;++bit) {
                            const int64_t da=((a>>bit)&1)?1:-1;
                            const int64_t db=((b>>bit)&1)?1:-1;
                            acc+=(db-da);
                            const size_t idx=i*8+bit;
                            dsum[idx]=acc;
                            sum_acc+=static_cast<long double>(acc);
                        }
                    }
                    const long double mean_d=sum_acc/static_cast<long double>(total_bits);
                    const int64_t offset_even=2ll*static_cast<int64_t>(std::llround(mean_d*0.5L));
                    std::vector<int64_t> s2(total_bits);
                    int64_t acc2=0;
                    long double sum_s2=0.0L;
                    for (size_t n=0;n<total_bits;++n) {
                        acc2+=(dsum[n]-offset_even);
                        s2[n]=acc2;
                        sum_s2+=static_cast<long double>(acc2);
                    }
                    const long double mean_s2=sum_s2/static_cast<long double>(total_bits);
                    const int64_t off2_even=2ll*static_cast<int64_t>(std::llround(mean_s2*0.5L));
                    std::vector<double> d3(total_bits);
                    double acc3=0.0, sum_s3=0.0;
                    const double mean_s2_d=static_cast<double>(mean_s2);
                    for (size_t n=0;n<total_bits;++n) {
                        acc3+=static_cast<double>(s2[n])-mean_s2_d;
                        d3[n]=acc3;
                        sum_s3+=acc3;
                    }
                    const double mean_s3=sum_s3/static_cast<double>(total_bits);
                    std::vector<double> d4(total_bits);
                    double acc4=0.0, sum_s4=0.0;
                    for (size_t n=0;n<total_bits;++n) {
                        d3[n]-=mean_s3;
                        acc4+=d3[n];
                        d4[n]=acc4;
                        sum_s4+=acc4;
                    }
                    const double mean_s4=sum_s4/static_cast<double>(total_bits);
                    const size_t lo=total_bits/8;
                    const size_t hi=total_bits-lo;
                    size_t best_n=total_bits/2;
                    double best_cost=1e300;
                    const double inv512=1.0/512.0;
                    const double inv512_2=inv512*inv512;
                    const double inv512_3=inv512_2*inv512;
                    for (size_t n=lo;n<hi;++n) {
                        const int64_t d1=dsum[n]-offset_even;
                        if (d1!=0) continue;
                        const int64_t d2=s2[n]-off2_even;
                        const double v2=static_cast<double>(d2)*inv512;
                        const double v3=d3[n]*inv512_2;
                        const double v4=(d4[n]-mean_s4)*inv512_3;
                        const double cost=v2*v2+v3*v3+v4*v4;
                        if (cost<best_cost) {
                            best_cost=cost;
                            best_n=n;
                        }
                    }
                    if (best_cost>1e299) {
                        int64_t best_abs=1ll<<60;
                        for (size_t n=lo;n<hi;++n) {
                            const int64_t ad=std::abs(dsum[n]-offset_even);
                            if (ad<best_abs) { best_abs=ad; best_n=n; }
                        }
                    }
                    return best_n;
                };
                const size_t cut0=find_splice_bit(prev_overlap_[0],left);
                const size_t cut1=find_splice_bit(prev_overlap_[1],right);
                auto splice_byte=[&](size_t byte_i,size_t cut_bit,uint8_t a,uint8_t b) -> uint8_t {
                    const size_t bit0=byte_i*8;
                    if (bit0+7<=cut_bit) return a;
                    if (bit0>cut_bit) return b;
                    const unsigned keep_a=static_cast<unsigned>(cut_bit-bit0+1);
                    const uint8_t mask=static_cast<uint8_t>((1u<<keep_a)-1u);
                    return static_cast<uint8_t>((a&mask)|(b&~mask));
                };
                for (size_t i=0;i<ov;++i) {
                    out[base+i]={
                        splice_byte(i,cut0,prev_overlap_[0][i],left[i]),
                        splice_byte(i,cut1,prev_overlap_[1][i],right[i])
                    };
                }
                for (size_t i=ov;i<main_bytes;++i) out[base+i]={left[i],right[i]};
            }
            if (front->has_overlap) {
                prev_overlap_[0].assign(left.begin()+static_cast<std::ptrdiff_t>(main_bytes),
                                        left.begin()+static_cast<std::ptrdiff_t>(main_bytes+ov_bytes));
                prev_overlap_[1].assign(right.begin()+static_cast<std::ptrdiff_t>(main_bytes),
                                        right.begin()+static_cast<std::ptrdiff_t>(main_bytes+ov_bytes));
                has_prev_overlap_=true;
            } else {
                has_prev_overlap_=false;
            }
            for (unsigned ch=0;ch<2;++ch) {
                published_.overloads+=front->stats[ch].overloads;
                published_.resets+=front->stats[ch].resets;
                published_.peak=std::max(published_.peak,front->stats[ch].peak);
            }
            update_buffered_samples();
        }
    }

    void flush(std::vector<BytePair>& out) {
        const size_t rem=pending_.size()&~size_t(7);
        if (rem>=8) dispatch_segment(rem,true);
        pending_.clear();
        collect(out,true);
        update_buffered_samples();
    }

    const ModulationStats& stats() const { return published_; }
    double buffered_seconds() const {
        return rate_?static_cast<double>(buffered_samples_.load(std::memory_order_relaxed))/double(rate_):0.;
    }
    double trellis_seconds(unsigned ch) const {
        return static_cast<double>(trellis_ns_[ch].load(std::memory_order_relaxed))*1e-9;
    }
    double busy_seconds() const {
        const double sum=trellis_seconds(0)+trellis_seconds(1);
        return sum/double(worker_count_);
    }

private:
    struct SegmentJob {
        std::vector<Frame> input;
        unsigned skip=0;
        size_t main_bytes=0;
        bool has_overlap=false;
        std::array<std::vector<uint8_t>,2> mono;
        std::array<ModulationStats,2> stats{};
        unsigned done_count=0;
        std::exception_ptr error;
    };
    struct Task {
        std::shared_ptr<SegmentJob> job;
        unsigned channel=0;
    };

    double driven_sample(double v) const {
        if (!std::isfinite(v)) return 0.;
        return std::clamp(v*eff_gain_,-ceiling_,ceiling_);
    }

    void dispatch_segment(size_t count,bool pad_tail) {
        auto job=std::make_shared<SegmentJob>();
        job->skip=static_cast<unsigned>(tail_warmup_.size());
        job->main_bytes=count/8;
        const size_t extra_ov=(!pad_tail && pending_.size()>=count+overlap_samples_)?overlap_samples_:0;
        job->has_overlap=(extra_ov==overlap_samples_);
        const size_t avail_tail=std::min(tail_lookahead_,pending_.size()-(count+extra_ov));
        const size_t zero_tail=pad_tail?(tail_lookahead_-avail_tail):0;
        job->input.reserve(tail_warmup_.size()+count+extra_ov+tail_lookahead_);
        job->input.insert(job->input.end(),tail_warmup_.begin(),tail_warmup_.end());
        job->input.insert(job->input.end(),pending_.begin(),pending_.begin()+static_cast<std::ptrdiff_t>(count+extra_ov+avail_tail));
        if (zero_tail>0) job->input.insert(job->input.end(),zero_tail,Frame{0.,0.});

        if (!tail_warmup_.empty() && eff_gain_>0.) {
            const size_t W=tail_warmup_.size();
            long double warm1_l=0.0L, warm1_r=0.0L;
            long double warm2_l=0.0L, warm2_r=0.0L;
            for (size_t j=0;j<W;++j) {
                const long double xl=driven_sample(tail_warmup_[j].l);
                const long double xr=driven_sample(tail_warmup_[j].r);
                const long double dist=static_cast<long double>(W-j);
                warm1_l+=xl; warm1_r+=xr;
                warm2_l+=dist*xl; warm2_r+=dist*xr;
            }
            const long double d1_l=std::remainder(cum1_l_-warm1_l,2.0L);
            const long double d1_r=std::remainder(cum1_r_-warm1_r,2.0L);
            const long double d2_l=std::remainder(cum2_l_-warm2_l,2.0L);
            const long double d2_r=std::remainder(cum2_r_-warm2_r,2.0L);
            const size_t P=std::min<size_t>(W/12,8192u);
            if (P>=64 && 3*P<W) {
                const double add1_l=static_cast<double>(d1_l)/(eff_gain_*static_cast<double>(P));
                const double add1_r=static_cast<double>(d1_r)/(eff_gain_*static_cast<double>(P));
                const long double w_center=static_cast<long double>(W)-0.5L*static_cast<long double>(P-1);
                const long double rem2_l=std::remainder(d2_l-w_center*d1_l,2.0L);
                const long double rem2_r=std::remainder(d2_r-w_center*d1_r,2.0L);
                const double inv_p2=1.0/(eff_gain_*static_cast<double>(P)*static_cast<double>(P));
                const double add2_l=static_cast<double>(rem2_l)*inv_p2;
                const double add2_r=static_cast<double>(rem2_r)*inv_p2;
                for (size_t i=0;i<P;++i) {
                    job->input[i].l+=add1_l;
                    job->input[i].r+=add1_r;
                    job->input[P+i].l+=add2_l;
                    job->input[P+i].r+=add2_r;
                    job->input[2*P+i].l-=add2_l;
                    job->input[2*P+i].r-=add2_r;
                }
            }
        }

        long double seg1_l=0.0L, seg1_r=0.0L;
        long double seg2_l=0.0L, seg2_r=0.0L;
        for (size_t i=0;i<count;++i) {
            const long double xl=driven_sample(pending_[i].l);
            const long double xr=driven_sample(pending_[i].r);
            const long double dist=static_cast<long double>(count-i);
            seg1_l+=xl; seg1_r+=xr;
            seg2_l+=dist*xl; seg2_r+=dist*xr;
        }
        const long double cnt_ld=static_cast<long double>(count);
        cum2_l_=std::remainder(cum2_l_+cnt_ld*cum1_l_+seg2_l,2.0L);
        cum2_r_=std::remainder(cum2_r_+cnt_ld*cum1_r_+seg2_r,2.0L);
        cum1_l_=std::remainder(cum1_l_+seg1_l,2.0L);
        cum1_r_=std::remainder(cum1_r_+seg1_r,2.0L);

        if (warm_samples_>0) {
            if (count>=warm_samples_) {
                tail_warmup_.assign(pending_.begin()+static_cast<std::ptrdiff_t>(count-warm_samples_),
                                    pending_.begin()+static_cast<std::ptrdiff_t>(count));
            } else {
                const size_t total=tail_warmup_.size()+count;
                if (total>warm_samples_) {
                    tail_warmup_.erase(tail_warmup_.begin(),
                                       tail_warmup_.begin()+static_cast<std::ptrdiff_t>(total-warm_samples_));
                }
                tail_warmup_.insert(tail_warmup_.end(),pending_.begin(),
                                    pending_.begin()+static_cast<std::ptrdiff_t>(count));
            }
        }
        pending_.erase(pending_.begin(),pending_.begin()+static_cast<std::ptrdiff_t>(count));
        in_flight_samples_+=job->main_bytes*8;

        {
            std::lock_guard guard(mutex_);
            in_flight_.push_back(job);
            tasks_.push_back({job,0});
            tasks_.push_back({job,1});
        }
        update_buffered_samples();
        task_cv_.notify_all();
    }

    void update_buffered_samples() {
        const size_t total=pending_.size()+in_flight_samples_+(has_prev_overlap_?overlap_samples_:0);
        buffered_samples_.store(total,std::memory_order_relaxed);
    }

    void worker_loop() {
        const RealtimeComputeWorker qos(!force_ecores_,force_ecores_);
        for (;;) {
            Task task;
            {
                std::unique_lock guard(mutex_);
                task_cv_.wait(guard,[this]{return !tasks_.empty() || stopping_;});
                if (tasks_.empty()) return;
                task=std::move(tasks_.front());
                tasks_.pop_front();
            }
            try {
                const auto t0=std::chrono::steady_clock::now();
                auto ch=make_trellis(preset_,rate_,gain_,task.job->skip,task.channel);
                ch->render(task.job->input,task.job->mono[task.channel]);
                task.job->stats[task.channel]=ch->stats();
                const auto dt=std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now()-t0).count();
                trellis_ns_[task.channel].fetch_add(static_cast<uint64_t>(dt),std::memory_order_relaxed);
            } catch (...) {
                std::lock_guard guard(mutex_);
                if (!task.job->error) task.job->error=std::current_exception();
            }
            {
                std::lock_guard guard(mutex_);
                if (++task.job->done_count==2 || task.job->error) done_cv_.notify_all();
            }
        }
    }

    NoiseShaper preset_;
    unsigned rate_;
    double gain_;
    double eff_gain_;
    double ceiling_;
    unsigned discard_;
    size_t seg_samples_;
    size_t warm_samples_;
    size_t overlap_bytes_;
    size_t overlap_samples_;
    size_t tail_lookahead_;
    size_t max_in_flight_;
    unsigned worker_count_;
    bool force_ecores_;
    bool has_prev_overlap_=false;
    std::array<std::vector<uint8_t>,2> prev_overlap_;
    long double cum1_l_=0.0L, cum1_r_=0.0L;
    long double cum2_l_=0.0L, cum2_r_=0.0L;
    std::vector<Frame> pending_;
    std::vector<Frame> tail_warmup_;
    ModulationStats published_{};
    size_t in_flight_samples_=0;
    std::atomic<size_t> buffered_samples_{0};
    std::array<std::atomic<uint64_t>,2> trellis_ns_{};

    std::mutex mutex_;
    std::condition_variable task_cv_;
    std::condition_variable done_cv_;
    std::deque<std::shared_ptr<SegmentJob>> in_flight_;
    std::deque<Task> tasks_;
    bool stopping_=false;
    std::vector<std::thread> workers_;
};
#endif // AURALLIS_ENABLE_TRELLIS

} // namespace

struct ModulationPipeline::Impl {
    Impl(NoiseShaper preset,unsigned rate,double gain,unsigned skip,bool parallel,
         unsigned segment_threads,unsigned segment_ms,unsigned warmup_ms,bool force_ecores)
        :stereo(preset,rate,gain),discard(skip) {
#if AURALLIS_ENABLE_TRELLIS
        if (preset.beam && segment_threads>=2) {
            seg_engine=std::make_unique<SegmentParallelEngine>(
                preset,rate,gain,skip,segment_threads,segment_ms,warmup_ms,force_ecores);
        } else if (preset.beam) {
            for (unsigned channel=0;channel<2;++channel)
                trellis[channel]=make_trellis(preset,rate,gain,skip,channel);
            if (parallel) {
                worker=std::make_unique<BlockWorker>([this]{render_channel<0>();});
                right_worker=std::make_unique<BlockWorker>([this]{render_channel<1>();});
            }
        } else
#else
        (void)segment_threads; (void)segment_ms; (void)warmup_ms; (void)force_ecores;
        if (preset.beam) {
            throw std::invalid_argument("Trellis modulator is only supported on x86_64 desktop builds.");
        }
#endif
        if (parallel) {
            worker=std::make_unique<BlockWorker>([this]{render();});
        }
    }

    ~Impl() {
        // Always stop and join worker threads BEFORE destroying input/output buffers!
#if AURALLIS_ENABLE_TRELLIS
        seg_engine.reset();
        right_worker.reset();
#endif
        worker.reset();
    }

    Modulator stereo;
    unsigned discard,used=0;
    BytePair partial{};
    std::vector<Frame> input;
    std::vector<BytePair> output;
#if AURALLIS_ENABLE_TRELLIS
    std::array<std::unique_ptr<TrellisChannel>,2> trellis;
    std::array<std::vector<uint8_t>,2> mono_output;
#endif
    ModulationStats published{};
    bool in_flight=false;
    std::array<double,2> last_sec_{0.,0.};
    std::array<double,2> total_ch_sec_{0.,0.};
    double total_mod_sec_=0.;
    std::unique_ptr<BlockWorker> worker;
#if AURALLIS_ENABLE_TRELLIS
    std::unique_ptr<BlockWorker> right_worker;
    std::unique_ptr<SegmentParallelEngine> seg_engine;

    template<unsigned Channel> void render_channel() {
        const auto t0=std::chrono::steady_clock::now();
        trellis[Channel]->render(input,mono_output[Channel]);
        const double dt=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
        last_sec_[Channel]=dt;
        total_ch_sec_[Channel]+=dt;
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
#endif

    void render() {
        const auto t0=std::chrono::steady_clock::now();
        const auto skip=std::min<size_t>(discard,input.size());
        for (size_t i=0;i<skip;++i) stereo.bit(input[i]);
        discard-=static_cast<unsigned>(skip);
        size_t at=skip;
        if (used) {
            while (at<input.size() && used<8) {
                const auto bits=stereo.bit(input[at++]);
                partial.l|=(bits&1u)<<used;
                partial.r|=(bits>>1u)<<used++;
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
                left|=(bits&1u)<<bit;
                right|=(bits>>1u)<<bit;
            }
            output[first+i]={static_cast<uint8_t>(left),static_cast<uint8_t>(right)};
        }
        for (;at<input.size();++at) {
            const auto bits=stereo.bit(input[at]);
            partial.l|=(bits&1u)<<used;
            partial.r|=(bits>>1u)<<used++;
        }
        last_sec_[0]=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    }
};

ModulationPipeline::ModulationPipeline(NoiseShaper preset,unsigned rate,double gain,unsigned discard,bool parallel,
                                       unsigned segment_threads,unsigned segment_ms,unsigned warmup_ms,bool force_ecores)
    :impl_(std::make_unique<Impl>(preset,rate,gain,discard,parallel,segment_threads,segment_ms,warmup_ms,force_ecores)) {}
ModulationPipeline::~ModulationPipeline()=default;

void ModulationPipeline::submit(std::vector<Frame>& frames) {
    auto& s=*impl_;
#if AURALLIS_ENABLE_TRELLIS
    if (s.seg_engine) {
        s.seg_engine->submit(frames);
        return;
    }
#endif
    if (s.in_flight) throw std::logic_error("Modulation block still in flight");
    if (frames.empty()) return;
    frames.swap(s.input);
    frames.clear();
    s.output.clear();
    s.in_flight=true;
    if (s.worker) s.worker->start();
#if AURALLIS_ENABLE_TRELLIS
    if (s.right_worker) s.right_worker->start();
#endif
    if (s.worker) return;
#if AURALLIS_ENABLE_TRELLIS
    if (s.trellis[0]) {
        s.render_channel<0>();
        s.render_channel<1>();
        return;
    }
#endif
    s.render();
}

void ModulationPipeline::collect(std::vector<BytePair>& out) {
    auto& s=*impl_;
#if AURALLIS_ENABLE_TRELLIS
    if (s.seg_engine) {
        s.seg_engine->collect(out,false);
        return;
    }
#endif
    if (!s.in_flight) return;
    if (s.worker) s.worker->wait();
#if AURALLIS_ENABLE_TRELLIS
    if (s.right_worker) s.right_worker->wait();
    if (s.trellis[0]) {
        s.total_mod_sec_+=s.right_worker?std::max(s.last_sec_[0],s.last_sec_[1]):(s.last_sec_[0]+s.last_sec_[1]);
        s.publish_trellis(out);
        s.in_flight=false;
        return;
    }
#endif
    s.total_mod_sec_+=s.last_sec_[0];
    out.swap(s.output);
    s.published={s.stereo.overloads,s.stereo.resets,s.stereo.peak()};
    s.in_flight=false;
}

void ModulationPipeline::flush(std::vector<BytePair>& out) {
#if AURALLIS_ENABLE_TRELLIS
    auto& s=*impl_;
    if (s.seg_engine) {
        s.seg_engine->flush(out);
        return;
    }
#endif
    collect(out);
}

const ModulationStats& ModulationPipeline::stats() const {
#if AURALLIS_ENABLE_TRELLIS
    if (impl_->seg_engine) return impl_->seg_engine->stats();
#endif
    return impl_->published;
}

bool ModulationPipeline::parallel() const {
#if AURALLIS_ENABLE_TRELLIS
    if (impl_->seg_engine) return true;
#endif
    return impl_->worker!=nullptr;
}

bool ModulationPipeline::segment_parallel() const {
#if AURALLIS_ENABLE_TRELLIS
    return impl_->seg_engine!=nullptr;
#else
    return false;
#endif
}

double ModulationPipeline::buffered_seconds() const {
#if AURALLIS_ENABLE_TRELLIS
    if (impl_->seg_engine) return impl_->seg_engine->buffered_seconds();
#endif
    return 0.;
}

double ModulationPipeline::busy_seconds() const {
#if AURALLIS_ENABLE_TRELLIS
    if (impl_->seg_engine) return impl_->seg_engine->busy_seconds();
#endif
    return impl_->total_mod_sec_;
}

double ModulationPipeline::trellis_seconds(unsigned ch) const {
    if (ch>1) return 0.;
#if AURALLIS_ENABLE_TRELLIS
    if (impl_->seg_engine) return impl_->seg_engine->trellis_seconds(ch);
#endif
    return impl_->total_ch_sec_[ch];
}

int32_t ModulationPipeline::worker_tid() const {
    return impl_->worker?impl_->worker->tid():0;
}

} // namespace dsd
