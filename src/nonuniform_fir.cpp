#include "nonuniform_fir.hpp"
#include "cuda_fir.hpp"
#include "dd_math.hpp"
#include "fft_fir.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>

namespace dsd {
namespace {
using Complex=FftPlan::Complex;

struct PreparedTier {
    PreparedTier(std::span<const double> kernel,size_t block,size_t delay,unsigned stride)
        : block(block),delay(delay),count((kernel.size()+block-1)/block),
          input_length(2*block/stride),input_plan(input_length),plan(2*block),filters(2*block*count) {
        const size_t len=2*block;
        const unsigned hw=std::thread::hardware_concurrency();
        const unsigned n_threads=(count>=8 && hw>1)?std::min<unsigned>(std::min(hw,8u),static_cast<unsigned>(count)):1u;
        const auto work=[&](unsigned tid) {
            std::vector<Complex> scratch(len);
            const size_t p_lo=(count*tid)/n_threads;
            const size_t p_hi=(count*(tid+1))/n_threads;
            for (size_t partition=p_lo;partition<p_hi;++partition) {
                std::fill(scratch.begin(),scratch.end(),Complex{});
                const auto section=kernel.subspan(partition*block,std::min(block,kernel.size()-partition*block));
                std::copy(section.begin(),section.end(),scratch.begin());
                plan.apply(scratch);
                std::copy(scratch.begin(),scratch.end(),filters.begin()+partition*len);
            }
        };
        if (n_threads<=1) {
            work(0);
        } else {
            std::vector<std::thread> workers;
            workers.reserve(n_threads-1);
            for (unsigned t=1;t<n_threads;++t) workers.emplace_back(work,t);
            work(0);
            for (auto& w:workers) w.join();
        }
    }
    size_t block,delay,count;
    size_t input_length;
    FftPlan input_plan,plan;
    std::vector<Complex> filters;
};

struct PreparedTiers {
    PreparedTiers(std::span<const double> kernel,unsigned head,unsigned stride) {
        size_t block=head,offset=0;
        while (offset<kernel.size()) {
            // Align to the next tier so contributions arrive before playback.
            const auto next=block*4;
            const auto alignment=next-(offset%next);
            const auto count=std::min(kernel.size()-offset,block>=65536?kernel.size()-offset:alignment);
            tiers.emplace_back(kernel.subspan(offset,count),block,offset,stride);
            horizon=std::max(horizon,offset+block);
            offset+=count;
            block=next;
        }
    }
    std::vector<PreparedTier> tiers;
    size_t horizon=0;
};

std::shared_ptr<const PreparedTiers> long_coefficients(unsigned taps,unsigned stride,double beta,
                                                      Band band,unsigned head,bool& cache_hit) {
    using Key=std::tuple<unsigned,unsigned,double,Band,unsigned,unsigned>;
    struct Entry { Key key{}; std::shared_ptr<const PreparedTiers> data; };
    static std::array<Entry,2> cache;
    static std::mutex lock;
    const Key key{taps,stride,beta,band,taps/2,head};
    const std::lock_guard guard(lock);
    if (cache[1].data && cache[1].key==key) std::swap(cache[0],cache[1]);
    cache_hit=cache[0].data && cache[0].key==key;
    if (!cache_hit) {
        const auto kernel=long_kernel(taps,stride,beta,band);
        auto data=std::make_shared<PreparedTiers>(kernel,head,stride);
        cache[1]=std::move(cache[0]);
        cache[0]={key,std::move(data)};
    }
    return cache[0].data;
}

class Tier {
public:
    explicit Tier(const PreparedTier& prepared,const std::filesystem::path& module,const wchar_t* selector)
        :prepared_(prepared),
         history_(std::make_unique_for_overwrite<Frame[]>(prepared.input_length*prepared.count)),
         input_(prepared.input_length),scratch_(2*prepared.block),overlap_(prepared.block) {
        if (prepared.block==65536 && !module.empty())
            gpu_=std::make_unique<CudaFdl>(module,prepared.filters,static_cast<unsigned>(2*prepared.block),
                                           static_cast<unsigned>(prepared.input_length),selector);
    }
    bool gpu_active() const { return gpu_ && gpu_->active(); }
    std::string gpu_backend() const { return gpu_active()?gpu_->backend_name():std::string{}; }
    uint64_t gpu_blocks() const { return gpu_blocks_; }
    void use_cpu() { gpu_.reset(); }

    void place(uint64_t time,unsigned stride,Frame input,std::span<Frame> ring) {
        const auto& [block,delay,count,input_length,input_plan,plan,filters]=prepared_;
        const size_t position=time&(block-1);
        input_[position/stride]={input.l,input.r};
        if (position+stride<block) return;

        // Zero insertion repeats the short spectrum exactly. Store each FFT bin
        // once in the delay line and reuse it for each copy on the output grid.
        input_plan.apply(input_);
        const size_t length=2*block;
        auto* newest=history_.get()+cursor_*input_length;
        for (size_t i=0;i<input_length;++i) newest[i]={input_[i].real(),input_[i].imag()};
        active_=std::min(active_+1,count);
        if (gpu_active() && gpu_->run(input_,static_cast<unsigned>(cursor_),static_cast<unsigned>(active_),scratch_)) {
            ++gpu_blocks_;
        } else {
            // Keep the host history current even with GPU enabled, so a
            // transfer or launch failure cannot drop a partition.
            use_cpu();
            std::fill(scratch_.begin(),scratch_.end(),Complex{});
            auto* sum=reinterpret_cast<double*>(scratch_.data());
            for (size_t p=0, index=cursor_;p<active_;++p,index=index==0?count-1:index-1) {
                const auto* h=filters.data()+p*length;
                const auto* x=history_.get()+index*input_length;
                const auto* coefficients=reinterpret_cast<const double*>(h);
                for (size_t start=0;start<length;start+=input_length) {
                    accumulate_complex(sum+2*start,coefficients+2*start,&x[0].l,input_length);
                }
            }
        }
        std::fill(input_.begin()+input_length/2,input_.end(),Complex{});
        plan.apply(scratch_,true);
        const uint64_t start=time+stride-block+delay;
        const auto mask=ring.size()-1;
        for (size_t i=0;i<block;++i) {
            const auto y=scratch_[i]+overlap_[i];
            auto& slot=ring[(start+i)&mask];
            slot.l+=y.real();
            slot.r+=y.imag();
        }
        std::copy(scratch_.begin()+block,scratch_.end(),overlap_.begin());
        cursor_=(cursor_+1)%count;
    }

private:
    const PreparedTier& prepared_;
    size_t cursor_=0,active_=0;
    std::unique_ptr<Frame[]> history_;
    std::vector<Complex> input_,scratch_,overlap_;
    std::unique_ptr<CudaFdl> gpu_;
    uint64_t gpu_blocks_=0;
};

// ============================================================================
// End-to-End 106-bit Double-Double (fp64x2) Nonuniform Partitioned FIR
// ============================================================================
struct PreparedTierDd {
    PreparedTierDd(std::span<const Dd> kernel,size_t block,size_t delay,unsigned stride)
        : block(block),delay(delay),count((kernel.size()+block-1)/block),
          input_length(2*block/stride),input_plan(input_length),plan(2*block),
          filters(2*block*count) {
        const size_t len=2*block;
        const bool build_gpu=(block==65536);
        if (build_gpu) gpu_weights.resize(len*count);

        const unsigned hw=std::thread::hardware_concurrency();
        const unsigned n_threads=(count>=4 && hw>1)?std::min<unsigned>(std::min(hw,8u),static_cast<unsigned>(count)):1u;
        const auto work=[&](unsigned tid) {
            DdComplexSoA scratch(len);
            const size_t p_lo=(count*tid)/n_threads;
            const size_t p_hi=(count*(tid+1))/n_threads;
            for (size_t partition=p_lo;partition<p_hi;++partition) {
                scratch.clear_zero();
                const size_t seg_off=partition*block;
                const size_t seg_n=std::min(block,kernel.size()-seg_off);
                for (size_t i=0;i<seg_n;++i) {
                    scratch.rh[i]=kernel[seg_off+i].hi;
                    scratch.rl[i]=kernel[seg_off+i].lo;
                }
                plan.apply(scratch,false);
                const size_t dst_off=partition*len;
                std::copy_n(scratch.rh.data(),len,filters.rh.data()+dst_off);
                std::copy_n(scratch.rl.data(),len,filters.rl.data()+dst_off);
                std::copy_n(scratch.ih.data(),len,filters.ih.data()+dst_off);
                std::copy_n(scratch.il.data(),len,filters.il.data()+dst_off);
                if (build_gpu) {
                    DdComplex* gw=gpu_weights.data()+dst_off;
                    for (size_t i=0;i<len;++i) {
                        gw[i]={scratch.rh[i],scratch.rl[i],scratch.ih[i],scratch.il[i]};
                    }
                }
            }
        };
        if (n_threads<=1) {
            work(0);
        } else {
            std::vector<std::thread> workers;
            workers.reserve(n_threads-1);
            for (unsigned t=1;t<n_threads;++t) workers.emplace_back(work,t);
            work(0);
            for (auto& w:workers) w.join();
        }
    }
    size_t block,delay,count;
    size_t input_length;
    DdFftPlan input_plan,plan;
    DdComplexSoA filters;
    std::vector<DdComplex> gpu_weights;
};

struct PreparedTiersDd {
    PreparedTiersDd(std::span<const Dd> kernel,unsigned head,unsigned stride) {
        size_t block=head,offset=0;
        while (offset<kernel.size()) {
            const auto next=block*4;
            const auto alignment=next-(offset%next);
            const auto count=std::min(kernel.size()-offset,block>=65536?kernel.size()-offset:alignment);
            tiers.emplace_back(kernel.subspan(offset,count),block,offset,stride);
            horizon=std::max(horizon,offset+block);
            offset+=count;
            block=next;
        }
    }
    std::vector<PreparedTierDd> tiers;
    size_t horizon=0;
};

std::shared_ptr<const PreparedTiersDd> long_coefficients_dd(unsigned taps,unsigned stride,double beta,
                                                            Band band,unsigned head,bool& cache_hit) {
    using Key=std::tuple<unsigned,unsigned,double,Band,unsigned,unsigned>;
    struct Entry { Key key{}; std::shared_ptr<const PreparedTiersDd> data; };
    static std::array<Entry,2> cache;
    static std::mutex lock;
    const Key key{taps,stride,beta,band,taps/2,head};
    const std::lock_guard guard(lock);
    if (cache[1].data && cache[1].key==key) std::swap(cache[0],cache[1]);
    cache_hit=cache[0].data && cache[0].key==key;
    if (!cache_hit) {
        if (taps>8388609u) {
            cache[0]={};
            cache[1]={};
        }
        const auto kernel=long_kernel_dd(taps,stride,beta,band);
        auto data=std::make_shared<PreparedTiersDd>(kernel,head,stride);
        if (taps>8388609u || (cache[0].data && std::get<0>(cache[0].key)>8388609u)) {
            cache[1]={};
        } else {
            cache[1]=std::move(cache[0]);
        }
        cache[0]={key,std::move(data)};
    }
    return cache[0].data;
}

class TierDd {
public:
    explicit TierDd(const PreparedTierDd& prepared,const std::filesystem::path& module,const wchar_t* selector)
        : prepared_(prepared),
          history_(prepared.input_length*prepared.count),
          input_(prepared.input_length),
          scratch_(2*prepared.block),
          overlap_(prepared.block) {
        if (prepared.block==65536 && !module.empty() && !prepared.gpu_weights.empty()) {
            gpu_=std::make_unique<CudaFdlDd>(module,prepared.gpu_weights,
                                             static_cast<unsigned>(2*prepared.block),
                                             static_cast<unsigned>(prepared.input_length),selector);
            if (gpu_->active()) {
                gpu_in_.resize(prepared.input_length);
                gpu_out_.resize(2*prepared.block);
            }
        }
    }
    bool gpu_active() const { return gpu_ && gpu_->active(); }
    std::string gpu_backend() const { return gpu_active()?gpu_->backend_name():std::string{}; }
    uint64_t gpu_blocks() const { return gpu_blocks_; }
    void use_cpu() { gpu_.reset(); }

    void place(uint64_t time,unsigned stride,Frame input,std::span<DdFrame> ring) {
        place_dd(time,stride,{{input.l,0.0},{input.r,0.0}},ring);
    }

    void place_dd(uint64_t time,unsigned stride,DdFrame input,std::span<DdFrame> ring) {
        const size_t block=prepared_.block;
        const size_t delay=prepared_.delay;
        const size_t count=prepared_.count;
        const size_t input_length=prepared_.input_length;
        const size_t position=time&(block-1);
        const size_t idx=position/stride;
        input_.rh[idx]=input.l.hi; input_.rl[idx]=input.l.lo;
        input_.ih[idx]=input.r.hi; input_.il[idx]=input.r.lo;
        if (position+stride<block) return;

        prepared_.input_plan.apply(input_,false);
        const size_t length=2*block;
        const size_t h_off=cursor_*input_length;
        std::copy_n(input_.rh.data(),input_length,history_.rh.data()+h_off);
        std::copy_n(input_.rl.data(),input_length,history_.rl.data()+h_off);
        std::copy_n(input_.ih.data(),input_length,history_.ih.data()+h_off);
        std::copy_n(input_.il.data(),input_length,history_.il.data()+h_off);
        active_=std::min(active_+1,count);

        bool gpu_done=false;
        if (gpu_active()) {
            for (size_t i=0;i<input_length;++i) {
                gpu_in_[i]={input_.rh[i],input_.rl[i],input_.ih[i],input_.il[i]};
            }
            if (gpu_->run(gpu_in_,static_cast<unsigned>(cursor_),static_cast<unsigned>(active_),gpu_out_)) {
                ++gpu_blocks_;
                for (size_t i=0;i<length;++i) {
                    scratch_.rh[i]=gpu_out_[i].rh;
                    scratch_.rl[i]=gpu_out_[i].rl;
                    scratch_.ih[i]=gpu_out_[i].ih;
                    scratch_.il[i]=gpu_out_[i].il;
                }
                gpu_done=true;
            } else {
                use_cpu();
            }
        }
        if (!gpu_done) {
            scratch_.clear_zero();
            const auto& f=prepared_.filters;
            for (size_t p=0, index=cursor_;p<active_;++p,index=index==0?count-1:index-1) {
                const size_t f_base=p*length;
                const size_t x_base=index*input_length;
                for (size_t start=0;start<length;start+=input_length) {
                    accumulate_dd_complex_soa(
                        scratch_.rh.data()+start,scratch_.rl.data()+start,
                        scratch_.ih.data()+start,scratch_.il.data()+start,
                        f.rh.data()+f_base+start,f.rl.data()+f_base+start,
                        f.ih.data()+f_base+start,f.il.data()+f_base+start,
                        history_.rh.data()+x_base,history_.rl.data()+x_base,
                        history_.ih.data()+x_base,history_.il.data()+x_base,
                        input_length);
                }
            }
        }

        // Clear zero-padded upper half of input buffer for next block
        const size_t half_in=input_length/2;
        std::fill_n(input_.rh.data()+half_in,half_in,0.0);
        std::fill_n(input_.rl.data()+half_in,half_in,0.0);
        std::fill_n(input_.ih.data()+half_in,half_in,0.0);
        std::fill_n(input_.il.data()+half_in,half_in,0.0);

        prepared_.plan.apply(scratch_,true);
        const uint64_t start=time+stride-block+delay;
        const size_t mask=ring.size()-1;
        for (size_t i=0;i<block;++i) {
            const Dd yl=dd_ops::add({scratch_.rh[i],scratch_.rl[i]},overlap_[i].l);
            const Dd yr=dd_ops::add({scratch_.ih[i],scratch_.il[i]},overlap_[i].r);
            auto& slot=ring[(start+i)&mask];
            slot.l=dd_ops::add(slot.l,yl);
            slot.r=dd_ops::add(slot.r,yr);
        }
        for (size_t i=0;i<block;++i) {
            overlap_[i]={{scratch_.rh[block+i],scratch_.rl[block+i]},
                         {scratch_.ih[block+i],scratch_.il[block+i]}};
        }
        cursor_=(cursor_+1)%count;
    }

private:
    const PreparedTierDd& prepared_;
    size_t cursor_=0,active_=0;
    DdComplexSoA history_,input_,scratch_;
    std::vector<DdFrame> overlap_;
    std::vector<DdComplex> gpu_in_,gpu_out_;
    std::unique_ptr<CudaFdlDd> gpu_;
    uint64_t gpu_blocks_=0;
};
} // namespace

struct NonuniformFir::Impl {
    Impl(unsigned taps,unsigned stride,unsigned anchor,unsigned head)
        :stride(stride),anchor(anchor),head(head) {
        if (!taps || !std::has_single_bit(head) || !std::has_single_bit(stride) || stride>head)
            throw std::invalid_argument("Invalid partitioned FIR geometry");
    }
    void use(std::shared_ptr<const PreparedTiers> coefficients,const std::filesystem::path& module={},
             const wchar_t* selector=nullptr) {
        prepared=std::move(coefficients);
        tiers.reserve(prepared->tiers.size());
        for (const auto& tier:prepared->tiers) tiers.emplace_back(tier,module,selector);
        ring.resize(std::bit_ceil(prepared->horizon+head));
    }
    unsigned stride,anchor,head;
    uint64_t cursor=0;
    bool cache_hit=false;
    std::shared_ptr<const PreparedTiers> prepared;
    std::vector<Tier> tiers;
    std::vector<Frame> ring,output;
};

std::shared_ptr<const PreparedTiers> reference_coefficients(std::span<const double> kernel,
                                                            unsigned stride,unsigned anchor,unsigned head) {
    using Key=std::tuple<const double*,size_t,unsigned,unsigned,unsigned>;
    struct Entry { Key key{}; std::shared_ptr<const PreparedTiers> data; };
    static std::array<Entry,4> cache;
    static std::mutex lock;
    const Key key{kernel.data(),kernel.size(),stride,anchor,head};
    const std::lock_guard guard(lock);
    for (size_t i=0;i<cache.size();++i) {
        if (cache[i].data && cache[i].key==key) {
            if (i>0) std::swap(cache[0],cache[i]);
            return cache[0].data;
        }
    }
    auto data=std::make_shared<PreparedTiers>(kernel,head,stride);
    for (size_t i=cache.size()-1;i>0;--i) cache[i]=std::move(cache[i-1]);
    cache[0]={key,std::move(data)};
    return cache[0].data;
}

NonuniformFir::NonuniformFir(std::span<const double> kernel,unsigned stride,unsigned anchor,unsigned head)
    :impl_(std::make_unique<Impl>(static_cast<unsigned>(kernel.size()),stride,anchor,head)) {
    impl_->use(reference_coefficients(kernel,stride,anchor,head));
}
NonuniformFir::NonuniformFir(unsigned taps,unsigned stride,double beta,Band band,unsigned head,
                            const std::filesystem::path& module,const wchar_t* selector)
    :impl_(std::make_unique<Impl>(taps,stride,taps/2,head)) {
    impl_->use(long_coefficients(taps,stride,beta,band,head,impl_->cache_hit),module,selector);
}
NonuniformFir::~NonuniformFir()=default;
bool NonuniformFir::cached_coefficients() const { return impl_->cache_hit; }
bool NonuniformFir::gpu_active() const {
    return std::any_of(impl_->tiers.begin(),impl_->tiers.end(),[](const auto& tier){return tier.gpu_active();});
}
std::string NonuniformFir::gpu_backend() const {
    for (const auto& tier:impl_->tiers) {
        auto name=tier.gpu_backend();
        if (!name.empty()) return name;
    }
    return {};
}
uint64_t NonuniformFir::gpu_blocks() const {
    uint64_t total=0;
    for (const auto& tier:impl_->tiers) total+=tier.gpu_blocks();
    return total;
}
void NonuniformFir::use_cpu() {
    for (auto& tier:impl_->tiers) tier.use_cpu();
}

const std::vector<Frame>& NonuniformFir::run(std::span<const Frame> input) {
    auto& f=*impl_;
    f.output.clear();
    for (const auto& frame:input) {
        for (auto& tier:f.tiers) tier.place(f.cursor,f.stride,frame,f.ring);
        f.cursor+=f.stride;
        if (f.cursor%f.head) continue;
        for (uint64_t t=f.cursor-f.head;t<f.cursor;++t) {
            auto& slot=f.ring[t&(f.ring.size()-1)];
            if (t>=f.anchor) f.output.push_back(slot);
            slot={};
        }
    }
    return f.output;
}

// ============================================================================
// NonuniformFirDd public implementation
// ============================================================================
struct NonuniformFirDd::Impl {
    Impl(unsigned taps,unsigned stride,unsigned anchor,unsigned head)
        :stride(stride),anchor(anchor),head(head) {
        if (!taps || !std::has_single_bit(head) || !std::has_single_bit(stride) || stride>head)
            throw std::invalid_argument("Invalid 106-bit partitioned FIR geometry");
    }
    void use(std::shared_ptr<const PreparedTiersDd> coefficients,const std::filesystem::path& module={},
             const wchar_t* selector=nullptr) {
        prepared=std::move(coefficients);
        tiers.reserve(prepared->tiers.size());
        for (const auto& tier:prepared->tiers) tiers.emplace_back(tier,module,selector);
        ring.resize(std::bit_ceil(prepared->horizon+head));
    }
    unsigned stride,anchor,head;
    uint64_t cursor=0;
    bool cache_hit=false;
    std::shared_ptr<const PreparedTiersDd> prepared;
    std::vector<TierDd> tiers;
    std::vector<DdFrame> ring,output;
};

NonuniformFirDd::NonuniformFirDd(unsigned taps,unsigned stride,double beta,Band band,unsigned head,
                                 const std::filesystem::path& fdl_dd_module,const wchar_t* selector)
    :impl_(std::make_unique<Impl>(taps,stride,taps/2,head)) {
    impl_->use(long_coefficients_dd(taps,stride,beta,band,head,impl_->cache_hit),fdl_dd_module,selector);
}
NonuniformFirDd::~NonuniformFirDd()=default;
bool NonuniformFirDd::cached_coefficients() const { return impl_->cache_hit; }
bool NonuniformFirDd::gpu_active() const {
    return std::any_of(impl_->tiers.begin(),impl_->tiers.end(),[](const auto& tier){return tier.gpu_active();});
}
std::string NonuniformFirDd::gpu_backend() const {
    for (const auto& tier:impl_->tiers) {
        auto name=tier.gpu_backend();
        if (!name.empty()) return name;
    }
    return {};
}
uint64_t NonuniformFirDd::gpu_blocks() const {
    uint64_t total=0;
    for (const auto& tier:impl_->tiers) total+=tier.gpu_blocks();
    return total;
}
void NonuniformFirDd::use_cpu() {
    for (auto& tier:impl_->tiers) tier.use_cpu();
}

const std::vector<DdFrame>& NonuniformFirDd::run_dd(std::span<const Frame> input) {
    auto& f=*impl_;
    f.output.clear();
    for (const auto& frame:input) {
        for (auto& tier:f.tiers) tier.place(f.cursor,f.stride,frame,f.ring);
        f.cursor+=f.stride;
        if (f.cursor%f.head) continue;
        for (uint64_t t=f.cursor-f.head;t<f.cursor;++t) {
            auto& slot=f.ring[t&(f.ring.size()-1)];
            if (t>=f.anchor) f.output.push_back(slot);
            slot={};
        }
    }
    return f.output;
}

const std::vector<DdFrame>& NonuniformFirDd::run_dd(std::span<const DdFrame> input) {
    auto& f=*impl_;
    f.output.clear();
    for (const auto& frame:input) {
        for (auto& tier:f.tiers) tier.place_dd(f.cursor,f.stride,frame,f.ring);
        f.cursor+=f.stride;
        if (f.cursor%f.head) continue;
        for (uint64_t t=f.cursor-f.head;t<f.cursor;++t) {
            auto& slot=f.ring[t&(f.ring.size()-1)];
            if (t>=f.anchor) f.output.push_back(slot);
            slot={};
        }
    }
    return f.output;
}
}
