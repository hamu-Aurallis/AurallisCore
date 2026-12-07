#pragma once
#include <immintrin.h>
#include <cstdint>

namespace dsd::trellis_detail {
template<unsigned Width,unsigned Group,unsigned Distance> constexpr unsigned exchange_mask() {
    unsigned mask=0;
    for (unsigned i=0;i<Width;++i)
        if (((i&Group)==0)!=((i&Distance)==0)) mask|=1u<<i;
    return mask;
}

struct Four {
    using D=__m256d;
    using K=__m256i;
    static constexpr unsigned width=4;
    static D real(double x) { return _mm256_set1_pd(x); }
    static K integer(uint64_t x) { return _mm256_set1_epi64x(x); }
    static K indices() { return _mm256_setr_epi64x(0,1,2,3); }
    static D load(const double* p) { return _mm256_loadu_pd(p); }
    static D fma(D a,D b,D c) { return _mm256_fmadd_pd(a,b,c); }
    static K bits(D a) { return _mm256_castpd_si256(a); }
    static D doubles(K a) { return _mm256_castsi256_pd(a); }
    static K eq(K a,K b) { return _mm256_cmpeq_epi64(a,b); }
    static K gt(K a,K b) { return _mm256_cmpgt_epi64(a,b); }
    static K le(D a,D b) { return bits(_mm256_cmp_pd(a,b,_CMP_LE_OQ)); }
    static K band(K a,K b) { return _mm256_and_si256(a,b); }
    static K bor(K a,K b) { return _mm256_or_si256(a,b); }
    static K bxor(K a,K b) { return _mm256_xor_si256(a,b); }
    static K right(K a,K shift) { return _mm256_srlv_epi64(a,shift); }
    static K left(K a) { return _mm256_slli_epi64(a,1); }
    static K choose(K a,K b,K mask) { return bits(_mm256_blendv_pd(doubles(a),doubles(b),doubles(mask))); }
    static D choose(D a,D b,K mask) { return _mm256_blendv_pd(a,b,doubles(mask)); }
    static D add_selected(D a,D b,K mask) { return a+choose(real(0.),b,mask); }
    static K min(K a,K b) { return choose(a,b,gt(a,b)); }
    static uint64_t first(K a) { return _mm_cvtsi128_si64(_mm256_castsi256_si128(a)); }
    template<unsigned Mask> static K swap(K a) {
        return _mm256_permute4x64_epi64(a,_MM_SHUFFLE(3^Mask,2^Mask,1^Mask,0^Mask));
    }
    static K permute(K a,K index) {
        auto expanded=_mm256_slli_epi64(index,1);
        expanded=_mm256_shuffle_epi32(expanded,_MM_SHUFFLE(2,2,0,0));
        expanded=_mm256_add_epi32(expanded,_mm256_setr_epi32(0,1,0,1,0,1,0,1));
        return _mm256_permutevar8x32_epi32(a,expanded);
    }
    static uint64_t extract(K a,unsigned i) { return first(permute(a,integer(i))); }
};

struct DoubleFour {
    struct D {
        Four::D lo,hi;
        friend D operator+(D a,D b) { return {a.lo+b.lo,a.hi+b.hi}; }
        friend D operator-(D a,D b) { return {a.lo-b.lo,a.hi-b.hi}; }
        friend D operator*(D a,D b) { return {a.lo*b.lo,a.hi*b.hi}; }
    };
    struct K { Four::K lo,hi; };
    static constexpr unsigned width=8;
    static D real(double x) { const auto v=Four::real(x); return {v,v}; }
    static K integer(uint64_t x) { const auto v=Four::integer(x); return {v,v}; }
    static K indices() { return {Four::indices(),_mm256_setr_epi64x(4,5,6,7)}; }
    static D load(const double* p) { return {Four::load(p),Four::load(p+4)}; }
    static D fma(D a,D b,D c) { return {Four::fma(a.lo,b.lo,c.lo),Four::fma(a.hi,b.hi,c.hi)}; }
    static K bits(D a) { return {Four::bits(a.lo),Four::bits(a.hi)}; }
    static D doubles(K a) { return {Four::doubles(a.lo),Four::doubles(a.hi)}; }
    static K eq(K a,K b) { return {Four::eq(a.lo,b.lo),Four::eq(a.hi,b.hi)}; }
    static K gt(K a,K b) { return {Four::gt(a.lo,b.lo),Four::gt(a.hi,b.hi)}; }
    static K le(D a,D b) { return {Four::le(a.lo,b.lo),Four::le(a.hi,b.hi)}; }
    static K band(K a,K b) { return {Four::band(a.lo,b.lo),Four::band(a.hi,b.hi)}; }
    static K bor(K a,K b) { return {Four::bor(a.lo,b.lo),Four::bor(a.hi,b.hi)}; }
    static K bxor(K a,K b) { return {Four::bxor(a.lo,b.lo),Four::bxor(a.hi,b.hi)}; }
    static K right(K a,K b) { return {Four::right(a.lo,b.lo),Four::right(a.hi,b.hi)}; }
    static K left(K a) { return {Four::left(a.lo),Four::left(a.hi)}; }
    static K choose(K a,K b,K mask) { return {Four::choose(a.lo,b.lo,mask.lo),Four::choose(a.hi,b.hi,mask.hi)}; }
    static D choose(D a,D b,K mask) { return {Four::choose(a.lo,b.lo,mask.lo),Four::choose(a.hi,b.hi,mask.hi)}; }
    static D add_selected(D a,D b,K mask) { return {Four::add_selected(a.lo,b.lo,mask.lo),Four::add_selected(a.hi,b.hi,mask.hi)}; }
    static K min(K a,K b) { return {Four::min(a.lo,b.lo),Four::min(a.hi,b.hi)}; }
    static uint64_t first(K a) { return Four::first(a.lo); }
    template<unsigned Mask> static K swap(K a) {
        if constexpr (Mask&4) return {Four::swap<Mask&3>(a.hi),Four::swap<Mask&3>(a.lo)};
        else return {Four::swap<Mask>(a.lo),Four::swap<Mask>(a.hi)};
    }
    static K permute(K a,K index) {
        const auto half=[&](Four::K i) {
            return Four::choose(Four::permute(a.lo,i),Four::permute(a.hi,i),Four::gt(i,Four::integer(3)));
        };
        return {half(index.lo),half(index.hi)};
    }
    static uint64_t extract(K a,unsigned i) { return Four::extract(i<4?a.lo:a.hi,i&3); }
};

#if defined(__AVX512F__)
struct FourVL : Four {
    static K permute(K a,K index) { return _mm256_permutexvar_epi64(index,a); }
    static uint64_t extract(K a,unsigned i) { return first(permute(a,integer(i))); }
    static K min(K a,K b) { return _mm256_min_epi64(a,b); }
    static D add_selected(D a,D b,K mask) { return _mm256_mask_add_pd(a,_mm256_movepi64_mask(mask),a,b); }
    template<unsigned Group,unsigned Distance> static K compare_exchange(K a) {
        const auto b=swap<Distance>(a);
        const auto choose=_mm256_cmpgt_epi64_mask(a,b)^exchange_mask<width,Group,Distance>();
        return _mm256_mask_blend_epi64(static_cast<__mmask8>(choose),a,b);
    }
};

struct Eight {
    using D=__m512d;
    using K=__m512i;
    static constexpr unsigned width=8;
    static D real(double x) { return _mm512_set1_pd(x); }
    static K integer(uint64_t x) { return _mm512_set1_epi64(x); }
    static K indices() { return _mm512_setr_epi64(0,1,2,3,4,5,6,7); }
    static D load(const double* p) { return _mm512_loadu_pd(p); }
    static D fma(D a,D b,D c) { return _mm512_fmadd_pd(a,b,c); }
    static K bits(D a) { return _mm512_castpd_si512(a); }
    static D doubles(K a) { return _mm512_castsi512_pd(a); }
    static K eq(K a,K b) { return _mm512_movm_epi64(_mm512_cmpeq_epi64_mask(a,b)); }
    static K gt(K a,K b) { return _mm512_movm_epi64(_mm512_cmpgt_epi64_mask(a,b)); }
    static K le(D a,D b) { return _mm512_movm_epi64(_mm512_cmp_pd_mask(a,b,_CMP_LE_OQ)); }
    static K band(K a,K b) { return _mm512_and_si512(a,b); }
    static K bor(K a,K b) { return _mm512_or_si512(a,b); }
    static K bxor(K a,K b) { return _mm512_xor_si512(a,b); }
    static K right(K a,K shift) { return _mm512_srlv_epi64(a,shift); }
    static K left(K a) { return _mm512_slli_epi64(a,1); }
    static K choose(K a,K b,K mask) { return _mm512_mask_blend_epi64(_mm512_movepi64_mask(mask),a,b); }
    static D choose(D a,D b,K mask) { return _mm512_mask_blend_pd(_mm512_movepi64_mask(mask),a,b); }
    static D add_selected(D a,D b,K mask) { return _mm512_mask_add_pd(a,_mm512_movepi64_mask(mask),a,b); }
    static K min(K a,K b) { return _mm512_min_epi64(a,b); }
    static uint64_t first(K a) { return _mm_cvtsi128_si64(_mm512_castsi512_si128(a)); }
    template<unsigned Mask> static K swap(K a) {
        return _mm512_permutexvar_epi64(bxor(indices(),integer(Mask)),a);
    }
    static K permute(K a,K index) { return _mm512_permutexvar_epi64(index,a); }
    static uint64_t extract(K a,unsigned i) { return first(permute(a,integer(i))); }
    template<unsigned Group,unsigned Distance> static K compare_exchange(K a) {
        const auto b=swap<Distance>(a);
        const auto choose=_mm512_cmpgt_epi64_mask(a,b)^exchange_mask<width,Group,Distance>();
        return _mm512_mask_blend_epi64(static_cast<__mmask8>(choose),a,b);
    }
};
#endif

template<class L,unsigned Group,unsigned Distance> auto stage(typename L::K a) {
    if constexpr (requires { L::template compare_exchange<Group,Distance>(a); }) {
        return L::template compare_exchange<Group,Distance>(a);
    } else {
        const auto other=L::template swap<Distance>(a);
        const auto i=L::indices();
        const auto high=L::bxor(L::eq(L::band(i,L::integer(Group)),L::integer(0)),
                               L::eq(L::band(i,L::integer(Distance)),L::integer(0)));
        return L::choose(a,other,L::bxor(L::gt(a,other),high));
    }
}

template<class L> auto sorted(typename L::K a) {
    a=stage<L,2,1>(a);
    a=stage<L,4,2>(a);
    a=stage<L,4,1>(a);
    if constexpr (L::width==8) {
        a=stage<L,8,4>(a);
        a=stage<L,8,2>(a);
        a=stage<L,8,1>(a);
    }
    return a;
}

template<class L> auto best_half(typename L::K a,typename L::K b) {
    return L::min(sorted<L>(a),L::template swap<L::width-1>(sorted<L>(b)));
}

template<class L> uint64_t smallest(typename L::K a) {
    if constexpr (L::width==8) a=L::min(a,L::template swap<4>(a));
    a=L::min(a,L::template swap<2>(a));
    return L::first(L::min(a,L::template swap<1>(a)));
}
}
