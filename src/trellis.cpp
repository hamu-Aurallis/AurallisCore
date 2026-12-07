#include "trellis_avx2_hybrid.hpp"
#include "trellis_impl.hpp"
#include "trellis_selection_test.hpp"

namespace dsd {
bool trellis_avx512_available() {
    return __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512dq") &&
           __builtin_cpu_supports("avx512vl");
}
std::unique_ptr<TrellisChannel> make_trellis(NoiseShaper p,unsigned rate,double gain,unsigned skip,unsigned ch) {
    using namespace trellis_detail;
    if (p.avx2_hybrid) return make_avx2_hybrid(p,rate,gain,skip,ch);
    if (trellis_avx512_available()) return make_trellis_avx512(p,rate,gain,skip,ch);
    if (p.beam==4) return channel<Four>(p,rate,gain,skip,ch);
    return channel<DoubleFour>(p,rate,gain,skip,ch);
}
void check_trellis_selection() {
    using namespace trellis_detail;
    verify_selection<Four>();
    verify_selection<DoubleFour>();
    verify_avx2_u32_selection();
    if (trellis_avx512_available()) check_trellis_selection_avx512();
}
}
