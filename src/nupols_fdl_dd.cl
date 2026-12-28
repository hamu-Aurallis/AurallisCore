// 106-bit Double-Double (fp64x2) Complex Frequency-Domain Delay-Line (FDL) CUDA PTX Kernel.
// Compiled via clang++ -x cl --target=nvptx64-nvidia-cuda -march=sm_70 -Xclang -target-feature -Xclang +ptx70 -ffp-contract=off -O3 -S
// Layout of double4: x = re.hi, y = re.lo, z = im.hi, w = im.lo (32 bytes = DdComplex).

static inline double2 dd_two_sum(double a, double b) {
    double s = a + b;
    double v = s - a;
    double e = (a - (s - v)) + (b - v);
    return (double2)(s, e);
}

static inline double2 dd_add(double2 a, double2 b) {
    double2 s = dd_two_sum(a.x, b.x);
    double t = (a.y + b.y) + s.y;
    double sh = s.x + t;
    double sl = t - (sh - s.x);
    return (double2)(sh, sl);
}

static inline double2 dd_sub(double2 a, double2 b) {
    return dd_add(a, (double2)(-b.x, -b.y));
}

static inline double2 dd_mul(double2 a, double2 b) {
    double p = a.x * b.x;
    double e = __builtin_fma(a.x, b.y, __builtin_fma(a.y, b.x, __builtin_fma(a.x, b.x, -p)));
    double ph = p + e;
    double pl = e - (ph - p);
    return (double2)(ph, pl);
}

__kernel void nupols_fdl_dd(__global const double4* restrict weights,
                            __global const double4* restrict history,
                            __global double4* restrict output,
                            unsigned bins,
                            unsigned period,
                            unsigned newest,
                            unsigned count,
                            unsigned active) {
    unsigned bin = __nvvm_read_ptx_sreg_ctaid_x() * __nvvm_read_ptx_sreg_ntid_x() + __nvvm_read_ptx_sreg_tid_x();
    if (bin >= bins) return;
    unsigned input_bin = bin & (period - 1u);
    double2 sum_re = (double2)(0.0, 0.0);
    double2 sum_im = (double2)(0.0, 0.0);
    unsigned slot = newest;
    for (unsigned p = 0u; p < active; ++p) {
        double4 h = weights[(unsigned long)p * bins + bin];
        double4 x = history[(unsigned long)slot * period + input_bin];
        double2 hr = (double2)(h.x, h.y);
        double2 hi = (double2)(h.z, h.w);
        double2 xr = (double2)(x.x, x.y);
        double2 xi = (double2)(x.z, x.w);
        double2 pr = dd_sub(dd_mul(hr, xr), dd_mul(hi, xi));
        double2 pi = dd_add(dd_mul(hr, xi), dd_mul(hi, xr));
        sum_re = dd_add(sum_re, pr);
        sum_im = dd_add(sum_im, pi);
        slot = (slot == 0u) ? (count - 1u) : (slot - 1u);
    }
    output[bin] = (double4)(sum_re.x, sum_re.y, sum_im.x, sum_im.y);
}
