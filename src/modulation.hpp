#pragma once
#include "dsp.hpp"

namespace dsd {
struct ModulationStats {
    uint64_t overloads=0,resets=0;
    double peak=0.;
};

// At most one block is in flight. The next FIR block can run concurrently
// while the quantizer owns the previous block and its continuous state.
class ModulationPipeline {
public:
    ModulationPipeline(NoiseShaper,unsigned bit_rate,double gain,unsigned discard,bool parallel);
    ~ModulationPipeline();
    void submit(std::vector<Frame>&);
    void collect(std::vector<BytePair>&);
    const ModulationStats& stats() const;
    bool parallel() const;
    double busy_seconds() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
