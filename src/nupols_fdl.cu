extern "C" __global__ void nupols_fdl(const double2* weights,const double2* history,double2* output,
                                      unsigned bins,unsigned period,unsigned newest,unsigned count,
                                      unsigned active) {
    const unsigned bin=blockIdx.x*blockDim.x+threadIdx.x;
    if (bin>=bins) return;
    const unsigned input_bin=bin&(period-1);
    double re=0.,im=0.;
    for (unsigned p=0,slot=newest;p<active;++p,slot=slot==0?count-1:slot-1) {
        const auto h=weights[p*bins+bin];
        const auto x=history[slot*period+input_bin];
        // Match the CPU's fused complex product and separate running sum.
        re=__dadd_rn(re,__fma_rn(h.x,x.x,-__dmul_rn(h.y,x.y)));
        im=__dadd_rn(im,__fma_rn(h.x,x.y, __dmul_rn(h.y,x.x)));
    }
    output[bin]=make_double2(re,im);
}
