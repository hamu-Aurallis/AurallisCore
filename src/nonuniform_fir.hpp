#pragma once
#include "dd_math.hpp"
#include "dsp.hpp"
#include <filesystem>
#include <string>

namespace dsd {
// Nonuniform partitioned overlap-add. A tier's output is written ahead of the
// head block as its input arrives, using the known delay to that tier's taps.
class NonuniformFir {
public:
    NonuniformFir(std::span<const double> kernel,unsigned stride,unsigned anchor,unsigned head);
    NonuniformFir(unsigned taps,unsigned stride,double beta,Band band,unsigned head,
                  const std::filesystem::path& fdl_module={},const wchar_t* gpu_selector=nullptr);
    ~NonuniformFir();
    const std::vector<Frame>& run(std::span<const Frame> input);
    bool cached_coefficients() const;
    bool gpu_active() const;
    std::string gpu_backend() const;
    uint64_t gpu_blocks() const;
    void use_cpu();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// End-to-End 106-bit Double-Double (fp64x2) Nonuniform Partitioned FIR Engine.
// Generates 106-bit WTA/Kaiser coefficients, performs 106-bit AVX-512/AVX2 SoA FFT/IFFT,
// 106-bit GPU (CUDA PTX / OpenCL) or CPU FDL accumulation, and 106-bit overlap-add ring.
class NonuniformFirDd {
public:
    NonuniformFirDd(unsigned taps,unsigned stride,double beta,Band band,unsigned head,
                    const std::filesystem::path& fdl_dd_module={},const wchar_t* gpu_selector=nullptr);
    ~NonuniformFirDd();
    const std::vector<DdFrame>& run_dd(std::span<const Frame> input);
    const std::vector<DdFrame>& run_dd(std::span<const DdFrame> input);
    bool cached_coefficients() const;
    bool gpu_active() const;
    std::string gpu_backend() const;
    uint64_t gpu_blocks() const;
    void use_cpu();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
