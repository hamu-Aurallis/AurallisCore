#pragma once
#include "modulation.hpp"

namespace dsd {
class TrellisChannel {
public:
    virtual ~TrellisChannel()=default;
    virtual void render(std::span<const Frame>,std::vector<uint8_t>&)=0;
    virtual const ModulationStats& stats() const=0;
};

std::unique_ptr<TrellisChannel> make_trellis(NoiseShaper,unsigned rate,double gain,unsigned skip,unsigned channel);
std::unique_ptr<TrellisChannel> make_trellis_avx512(NoiseShaper,unsigned rate,double gain,unsigned skip,unsigned channel);
bool trellis_avx512_available();
void check_trellis_selection();
void check_trellis_selection_avx512();
}
