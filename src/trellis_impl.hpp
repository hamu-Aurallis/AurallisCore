#pragma once
#include "noise_transfer.hpp"
#include "trellis.hpp"
#include "trellis_lanes.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace dsd::trellis_detail {
template<class L,bool Isi> class Beam final : public TrellisChannel {
    using D=typename L::D;
    using K=typename L::K;
    static constexpr unsigned width=L::width;
    static constexpr double unavailable=std::numeric_limits<double>::infinity();
    static constexpr uint64_t inf_key=std::bit_cast<uint64_t>(unavailable);
    static constexpr double flip_alpha=1./32.;

    struct State {
        std::array<D,9> row;
        D density,pulse_density,cost;
        K history;
        uint64_t best_history;
    };

public:
    Beam(NoiseShaper preset,unsigned rate,double gain,unsigned skip,unsigned channel)
        : transfer_(preset,rate),gain_(gain*preset.drive),ceiling_(preset.clamp_limit),
          low_(-std::expm1(-2*pi*(preset.oob_low_hz>0.?preset.oob_low_hz:50000.)/rate)),
          high_(-std::expm1(-2*pi*(preset.oob_high_hz>0.?preset.oob_high_hz:500000.)/rate)),
          oob_(preset.oob_weight),weight_(preset.trellis_state_weight),isi_(preset.isi_weight),
          target_density_(preset.isi_target),
          isi_volterra_(preset.isi_volterra_weight),
          target_pulse_(preset.isi_pulse_target),
          dither_(preset.dither),seed_(channel==0?0x89b62a4bef0c5915ull:0xac872e47e3c42ca9ull),
          traceback_(preset.traceback),discard_(skip+preset.traceback-1),channel_(channel) {
        for (unsigned i=0;i<3;++i) {
            delta_[2*i]=2*(transfer_.b1[i]-transfer_.a1[i]);
            delta_[2*i+1]=2*(1-transfer_.a2[i]);
        }
        delta_[6]=2*(transfer_.last-1);
        delta_[7]=2*low_;
        delta_[8]=2*high_;
        reset(state_,0);
    }

    void render(std::span<const Frame> input,std::vector<uint8_t>& bytes) override {
        if (channel_==0) sanitize<0>(input);
        else sanitize<1>(input);
        const auto skip=std::min<size_t>(discard_,driven_.size());
        bytes.resize((driven_.size()-skip+used_)/8);
        auto* dst=bytes.data();
        auto state=state_;
        auto seed=seed_;
        auto previous_noise=previous_noise_;
        auto age=age_;
        auto resets=stats_.resets;
        auto trailing=partial_;
        auto used=used_;
        for (size_t i=0;i<driven_.size();++i) {
            const auto bits=step(state,driven_[i],seed,previous_noise,age,resets);
            if (i<skip) continue;
            trailing|=bits<<used++;
            if (used==8) {
                *dst++=static_cast<uint8_t>(trailing);
                used=trailing=0;
            }
        }
        state_=state;
        seed_=seed;
        previous_noise_=previous_noise;
        age_=age;
        stats_.resets=resets;
        partial_=trailing;
        used_=used;
        discard_-=static_cast<unsigned>(skip);
    }

    const ModulationStats& stats() const override { return stats_; }

private:
    NoiseTransfer transfer_;
    double gain_,ceiling_,low_,high_,oob_,weight_,isi_,target_density_,isi_volterra_,target_pulse_,dither_;
    uint64_t seed_;
    unsigned traceback_,discard_,channel_,age_=0,used_=0;
    unsigned partial_=0;
    double previous_noise_=0.;
    std::array<double,9> delta_{};
    State state_;
    ModulationStats stats_;
    std::vector<double> driven_;

    template<unsigned Channel> void sanitize(std::span<const Frame> input) {
        driven_.resize(input.size());
        const auto abs=[&](__m256d x){return _mm256_andnot_pd(_mm256_set1_pd(-0.),x);};
        auto peak=_mm256_setzero_pd();
        const auto upper=_mm256_set1_pd(ceiling_),lower=_mm256_set1_pd(-ceiling_);
        const auto gain=_mm256_set1_pd(gain_);
        const auto finite=_mm256_set1_pd(std::numeric_limits<double>::max());
        auto overloads=stats_.overloads;
        size_t i=0;
        for (;i+4<=input.size();i+=4) {
            const auto first=_mm256_loadu_pd(&input[i].l);
            const auto second=_mm256_loadu_pd(&input[i+2].l);
            auto x=Channel==0?_mm256_unpacklo_pd(first,second):_mm256_unpackhi_pd(first,second);
            x=_mm256_permute4x64_pd(x,_MM_SHUFFLE(3,1,2,0));
            x=_mm256_and_pd(x,_mm256_cmp_pd(abs(x),finite,_CMP_LE_OQ));
            peak=_mm256_max_pd(peak,abs(x));
            x=_mm256_mul_pd(x,gain);
            overloads+=std::popcount(static_cast<unsigned>(_mm256_movemask_pd(_mm256_cmp_pd(abs(x),upper,_CMP_GT_OQ))));
            _mm256_storeu_pd(driven_.data()+i,_mm256_min_pd(upper,_mm256_max_pd(lower,x)));
        }
        auto peak_pair=_mm_max_pd(_mm256_castpd256_pd128(peak),_mm256_extractf128_pd(peak,1));
        double largest=std::max(stats_.peak,_mm_cvtsd_f64(_mm_max_pd(peak_pair,_mm_shuffle_pd(peak_pair,peak_pair,1))));
        for (;i<input.size();++i) {
            const auto x=Channel==0?input[i].l:input[i].r;
            const auto valid=std::isfinite(x)?x:0.;
            largest=std::max(largest,std::abs(valid));
            const auto driven=valid*gain_;
            overloads+=std::abs(driven)>ceiling_;
            driven_[i]=std::clamp(driven,-ceiling_,ceiling_);
        }
        stats_.peak=largest;
        stats_.overloads=overloads;
    }

    static double tpdf(uint64_t& seed) {
        uint64_t z=(seed+=0x9e3779b97f4a7c15ull);
        z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;
        z=(z^(z>>27))*0x94d049bb133111ebull;
        z^=z>>31;
        return (double(uint32_t(z))+double(uint32_t(z>>32))-4294967296.)*0x1p-32;
    }

    static void reset(State& state,uint64_t history) {
        for (auto& row:state.row) row=L::real(0.);
        state.density=L::real(0.);
        state.pulse_density=L::real(0.);
        state.cost=L::choose(L::real(unavailable),L::real(0.),L::eq(L::indices(),L::integer(0)));
        state.history=L::integer(history);
        state.best_history=history;
    }

    unsigned step(State& state,double x,uint64_t& seed,double& previous_noise,
                  unsigned& age,uint64_t& resets) const {
        const auto t=L::real(x)+(state.row[0]+state.row[2])+(state.row[4]+state.row[6]);
        const auto error=L::real(-1.)-t;
        const auto positive_error=error+L::real(2.);
        std::array<D,9> next;
        auto e=error;
        auto neg_energy=L::real(0.);
        auto pos_energy=L::real(0.);
        for (unsigned i=0;i<3;++i) {
            const auto v=e+state.row[2*i];
            next[2*i]=L::fma(L::real(-transfer_.a1[i]),v,
                            L::fma(L::real(transfer_.b1[i]),e,state.row[2*i+1]));
            next[2*i+1]=L::fma(L::real(-transfer_.a2[i]),v,e);
            const auto positive=next[2*i]+L::real(delta_[2*i]);
            neg_energy=L::fma(next[2*i],next[2*i],neg_energy);
            pos_energy=L::fma(positive,positive,pos_energy);
            e=v;
        }
        next[6]=L::fma(L::real(transfer_.last),e+state.row[6],L::real(0.)-e);
        const auto last_pos=next[6]+L::real(delta_[6]);
        neg_energy=L::fma(next[6],next[6],neg_energy);
        pos_energy=L::fma(last_pos,last_pos,pos_energy);
        const auto raw=L::real(-1.-x);
        next[7]=L::fma(L::real(low_),raw-state.row[7],state.row[7]);
        next[8]=L::fma(L::real(high_),raw-state.row[8],state.row[8]);
        const auto band=next[8]-next[7];
        const auto band_pos=band+L::real(delta_[8]-delta_[7]);

        const auto noise=tpdf(seed);
        const auto dither=-2*dither_*(noise-previous_noise);
        previous_noise=noise;
        auto preference=L::real(dither);
        auto bias=std::abs(dither);
        auto density=state.density;
        auto density_delta=L::real(0.);
        auto pulse_density=state.pulse_density;
        auto pulse_delta=L::real(0.);
        if constexpr (Isi) {
            const auto taper=std::clamp(1.-6.*std::max(0.,std::abs(x)-.50),0.,1.);
            const auto isi_eff=isi_*taper;
            const auto previous=L::choose(L::real(-1.),L::real(1.),
                                          L::eq(L::band(state.history,L::integer(1)),L::integer(1)));
            preference=L::fma(L::real(-isi_eff)*(state.density-L::real(target_density_)),previous,preference);
            bias+=isi_eff*std::max(target_density_,1.-target_density_);
            const auto flip=L::fma(L::real(.5),previous,L::real(.5));
            density=L::fma(L::real(flip_alpha),flip-state.density,state.density);
            density_delta=L::real(-flip_alpha)*previous;
            if (isi_volterra_!=0.) {
                // 2nd-order Volterra ISI (b[n-2], b[n-1], b[n]): stabilize isolated 1-UI pulses (010/101)
                // to minimize switched-capacitor settling modulation (AKM AK4490 SCF / discrete 1-bit DACs).
                // Taper gently to 0 by |x| = 0.585 to preserve full high-modulation (+6 dBTP) stability margin.
                const auto vol_taper=std::clamp(1.-8.*std::max(0.,std::abs(x)-.46),0.,1.);
                const auto vol_eff=isi_volterra_*vol_taper;
                const auto prev2=L::choose(L::real(-1.),L::real(1.),
                                           L::eq(L::band(state.history,L::integer(2)),L::integer(2)));
                // volterra_dir = 0.5*(p2 - p1): -1 for (0,1)->010 on neg, +1 for (1,0)->101 on pos, 0 for 00/11.
                const auto volterra_dir=L::real(.5)*(prev2-previous);
                preference=L::fma(L::real(vol_eff)*(state.pulse_density-L::real(target_pulse_)),volterra_dir,preference);
                bias+=vol_eff*std::max(target_pulse_,1.-target_pulse_);
                const auto pulse_neg=L::choose(L::real(0.),L::real(1.),
                                               L::eq(L::band(state.history,L::integer(3)),L::integer(1)));
                pulse_density=L::fma(L::real(flip_alpha),pulse_neg-state.pulse_density,state.pulse_density);
                pulse_delta=L::real(flip_alpha)*volterra_dir;
            }
        }
        // A common offset keeps both branch scores nonnegative before packing.
        const auto base=state.cost+L::real(bias);
        auto neg=L::fma(L::real(weight_),neg_energy,base-preference);
        auto pos=L::fma(L::real(weight_),pos_energy,base+preference);
        neg=L::fma(error,error,L::fma(L::real(oob_),band*band,neg));
        pos=L::fma(positive_error,positive_error,L::fma(L::real(oob_),band_pos*band_pos,pos));

        const auto stable=L::le(L::doubles(L::band(L::bits(t),L::integer(0x7fffffffffffffffull))),L::real(8.));
        const auto keys=[&](D score,K id) {
            return L::bor(L::band(L::bits(L::choose(L::real(unavailable),score,stable)),L::integer(~15ull)),id);
        };
        auto n=keys(neg,L::indices()),p=keys(pos,L::bor(L::indices(),L::integer(width)));
        const auto best=smallest<L>(L::min(n,p));
        age=std::min(age+1,traceback_);
        const auto shift=L::integer(traceback_-2);
        const auto roots=L::band(L::right(state.history,shift),L::integer(1));
        if (best>=inf_key) {
            ++resets;
            const auto history=(state.best_history<<1)|(x>=0.);
            reset(state,history);
            return (history>>(traceback_-1))&1;
        }
        const auto previous=L::extract(state.history,best&(width-1));
        const auto emitted=(previous>>(traceback_-2))&1;
        state.best_history=(previous<<1)|unsigned((best&width)!=0);
        if (age==traceback_) {
            const auto matches=L::eq(roots,L::integer(emitted));
            n=L::choose(L::bor(L::integer(inf_key),L::indices()),n,matches);
            p=L::choose(L::bor(L::integer(inf_key|width),L::indices()),p,matches);
        }
        const auto live=best_half<L>(n,p);
        const auto parent=L::band(live,L::integer(width-1));
        const auto sign=L::eq(L::band(live,L::integer(width)),L::integer(width));
        const auto move=[&](D values) {return L::doubles(L::permute(L::bits(values),parent));};
        for (unsigned row=0;row<9;++row) {
            const auto value=move(next[row]);
            state.row[row]=L::add_selected(value,L::real(delta_[row]),sign);
        }
        if constexpr (Isi) {
            state.density=L::add_selected(move(density),move(density_delta),sign);
            if (isi_volterra_!=0.)
                state.pulse_density=L::add_selected(move(pulse_density),move(pulse_delta),sign);
        }
        state.history=L::bor(L::left(L::permute(state.history,parent)),L::band(sign,L::integer(1)));
        const auto cost=L::doubles(L::band(live,L::integer(~15ull)));
        const auto best_score=std::bit_cast<double>(best&~15ull);
        // The packed minimum and the retained scores use the same rounding.
        // Pruned lanes decode to +infinity and remain unavailable.
        state.cost=cost-L::real(best_score);
        return static_cast<unsigned>(emitted);
    }
};

template<class L>
std::unique_ptr<TrellisChannel> channel(NoiseShaper p,unsigned rate,double gain,unsigned skip,unsigned ch) {
    if (p.isi_weight!=0. || p.isi_volterra_weight!=0.) return std::make_unique<Beam<L,true>>(p,rate,gain,skip,ch);
    return std::make_unique<Beam<L,false>>(p,rate,gain,skip,ch);
}
}
