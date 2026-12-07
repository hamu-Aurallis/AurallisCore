// Each warp evaluates one stereo output frame with FP64 accumulation.
struct Frame { double l,r; };
struct FirJob { unsigned input,phase; };

extern "C" __global__ void polyphase(const Frame* input,const double* coefficients,
    const FirJob* jobs,Frame* output,unsigned taps,unsigned count) {
    const auto index=blockIdx.x*8+threadIdx.x/32;
    const auto lane=threadIdx.x%32;
    if (index>=count) return;
    const FirJob job=jobs[index];
    const auto* x=input+job.input;
    const auto* w=coefficients+job.phase*taps;
    double l=0,r=0;
    for (unsigned t=lane;t<taps;t+=32) {
        l=__fma_rn(x[t].l,w[t],l);
        r=__fma_rn(x[t].r,w[t],r);
    }
    for (int stride=16;stride;stride/=2) {
        l+=__shfl_down_sync(0xffffffff,l,stride);
        r+=__shfl_down_sync(0xffffffff,r,stride);
    }
    if (!lane) output[index]={l,r};
}
