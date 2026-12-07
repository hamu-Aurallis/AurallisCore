#pragma once
#include "trellis_lanes.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace dsd::trellis_detail {
template<class L> void verify_selection() {
    constexpr unsigned width=L::width;
    std::array<double,width> negative,positive;
    std::array<uint64_t,2*width> reference;
    uint32_t random=0x118a37cu;
    for (unsigned run=0;run<1024;++run) {
        for (unsigned i=0;i<2*width;++i) {
            random=1664525u*random+1013904223u;
            // Include equal-cost ties and arbitrary numbers of pruned paths.
            const auto score=run%17<=i?0x7ff0000000000000ull:
                std::bit_cast<uint64_t>(double(random>>25));
            reference[i]=score|i;
            (i<width?negative[i]:positive[i-width])=std::bit_cast<double>(reference[i]);
        }
        const auto a=L::bits(L::load(negative.data())), b=L::bits(L::load(positive.data()));
        const auto best=smallest<L>(L::min(a,b));
        const auto survivors=best_half<L>(a,b);
        std::array<uint64_t,width> found;
        for (unsigned i=0;i<width;++i) found[i]=L::extract(survivors,i);
        std::sort(reference.begin(),reference.end());
        std::sort(found.begin(),found.end());
        if (best!=reference[0] || !std::equal(found.begin(),found.end(),reference.begin()))
            throw std::runtime_error("Trellis vector selection disagrees with scalar sorting");
    }
}
}
