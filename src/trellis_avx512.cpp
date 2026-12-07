#include "trellis_impl.hpp"
#include "trellis_selection_test.hpp"

namespace dsd {
std::unique_ptr<TrellisChannel> make_trellis_avx512(NoiseShaper p,unsigned rate,double gain,unsigned skip,unsigned ch) {
    using namespace trellis_detail;
    if (p.beam==4) return channel<FourVL>(p,rate,gain,skip,ch);
    return channel<Eight>(p,rate,gain,skip,ch);
}
void check_trellis_selection_avx512() {
    using namespace trellis_detail;
    verify_selection<FourVL>();
    verify_selection<Eight>();
}
}
