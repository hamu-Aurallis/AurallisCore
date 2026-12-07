#pragma once

namespace dsd {
// Portable OpenCL C 1.2 FP64 kernels matching the exact IEEE-754 rounding
// sequence of the CPU AVX2/AVX-512 reference and CUDA PTX kernels.
// Works natively on AMD Radeon (RDNA2+), Intel Arc B-series (Battlemage / Xe2),
// and NVIDIA GPUs with cl_khr_fp64 support.
inline constexpr const char opencl_fir_source[] = R"opencl(
#pragma OPENCL EXTENSION cl_khr_fp64 : enable
#pragma OPENCL FP_CONTRACT OFF

__kernel __attribute__((reqd_work_group_size(256, 1, 1)))
void polyphase(__global const double2* restrict input,
               __global const double* restrict coefficients,
               __global const uint2* restrict jobs,
               __global double2* restrict output,
               const uint taps,
               const uint count) {
    __local double shared_l[256];
    __local double shared_r[256];

    const uint lid = get_local_id(0);
    const uint group = lid >> 5;
    const uint lane = lid & 31u;
    const uint index = get_group_id(0) * 8u + group;

    double l = 0.0;
    double r = 0.0;
    if (index < count) {
        const uint2 job = jobs[index];
        __global const double2* x = input + job.x;
        __global const double* w = coefficients + (ulong)job.y * taps;
        for (uint t = lane; t < taps; t += 32u) {
            const double2 s = x[t];
            const double c = w[t];
            l = fma(s.x, c, l);
            r = fma(s.y, c, r);
        }
    }

    shared_l[lid] = l;
    shared_r[lid] = r;
    barrier(CLK_LOCAL_MEM_FENCE);

    for (uint stride = 16u; stride > 0u; stride >>= 1u) {
        if (lane < stride) {
            shared_l[lid] = shared_l[lid] + shared_l[lid + stride];
            shared_r[lid] = shared_r[lid] + shared_r[lid + stride];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    if (lane == 0u && index < count) {
        output[index] = (double2)(shared_l[lid], shared_r[lid]);
    }
}

__kernel __attribute__((reqd_work_group_size(128, 1, 1)))
void nupols_fdl(__global const double2* restrict weights,
                __global const double2* restrict history,
                __global double2* restrict output,
                const uint bins,
                const uint period,
                const uint newest,
                const uint count,
                const uint active) {
    const uint bin = get_global_id(0);
    if (bin >= bins) return;
    const uint input_bin = bin & (period - 1u);
    double re = 0.0;
    double im = 0.0;
    uint slot = newest;
    for (uint p = 0u; p < active; ++p) {
        const double2 h = weights[(ulong)p * bins + bin];
        const double2 x = history[(ulong)slot * period + input_bin];
        // Match the CPU's _mm256_fmaddsub_pd product and separate running sum.
        const double prod_yy = h.y * x.y;
        const double prod_yx = h.y * x.x;
        re = re + fma(h.x, x.x, -prod_yy);
        im = im + fma(h.x, x.y, prod_yx);
        slot = (slot == 0u) ? (count - 1u) : (slot - 1u);
    }
    output[bin] = (double2)(re, im);
}
)opencl";
}
