# Aurallis Core 1.1.0 — Complete Guide to Filters, Modulators & PCM Shapers

**English** | **[日本語 (FILTER_AND_MODULATOR_GUIDE.md)](FILTER_AND_MODULATOR_GUIDE.md)**

This guide explains every **interpolation filter**, **DSD modulator**, and **PCM multi-bit noise shaper** included in Aurallis Core 1.1.0 — how each works, its design philosophy, measured objective performance, and sonic character.

> **Why upsample and modulate on your PC in 64-bit FP64?**
> Dedicated DAC chips are forced to squeeze digital filters into a few hundred fixed-point taps. Aurallis Core moves that processing onto modern x64 CPUs (AVX2 / AVX-512) and FP64 GPUs — running 1,000- to **4.19-million-tap** double-precision filters and **64-bit look-ahead Trellis DSD modulation (`Aurallis7`)** in real time so your DAC can act as a pure, unburdened D/A converter.

---

## 0. Quick Presets — Recommended Starting Combinations

### DSD256 Output (Daily Flagship Balance)

| Sonic Goal | 1x Filter (44.1 / 48 kHz) | Nx Filter (88.2 kHz+) | DSD Modulator |
|---|---|---|---|
| **Reference Precision & Imaging (All-Rounder)** | `aura-apod-minimax-Min` (or `-Inter`) | `aura-hires-clean-Inter` | **`Aurallis7-256-optimized`** |
| **Natural, Organic, Zero Fatigue** | `aura-dpss-gauss-long` | `aura-hires-clean-Inter` | **`Aurallis7-256-optimized`** |
| **Steady Clarity + Crisp Transient Punch (Hybrid)** | **`aura-analog-adaptive-transient`** | `aura-hires-clean-Inter` | **`Aurallis7-256-optimized`** |
| **Analog / NOS Feel Without Ultrasonic Noise** | **`aura-analog-nonring-gauss`** | `aura-hires-clean-Inter` | **`Aurallis7-256-optimized`** |
| **Fast Attack, Zero Pre-Echo, Flat 18 kHz** | **`aura-analog-asym-transient`** | `aura-hires-clean-Min` | **`Aurallis7-256-optimized`** |
| **Extreme Brickwall Separation (GPU Recommended, ~3s delay)** | `aura-sinc-4m-nupols` (GPU ON) | `aura-hires-clean-Inter` | **`Aurallis7-256-optimized`** |
| **AVX2 CPU / Low-Load Laptop Mode** | `aura-apod-minimax-Min` | `aura-hires-clean-Inter` | **`Aurallis7-256-AVX2`** (or `SDM7 High Precision` for ultra-low load) |

### DSD512 Output
- **Clock Family**: Keep **`Lock to 44.1 kHz Family`** (default) — most USB DACs support 22.5792 MHz (44.1k × 512) but silently mute on 24.576 MHz (48k × 512).
- **Modulator**: **`Aurallis7-512-AVX2`** (pure AVX2 hybrid — real-time DSD512 on AVX2 CPUs without AVX-512) or **`Aurallis7-512-fast`** (AVX-512 CPUs); **`SDM7 High Precision 512x`** / **`SDM7 Balanced 512x`** for ultra-low CPU load.

### PCM Upsampling Output (Up to 705.6 / 768 kHz)
- Set **Max PCM Rate** to your DAC's maximum (e.g., `768 kHz`) and keep **Preserve Integer Multiple of Base Rate** **ON**.
- Choose **`32 bit`** (or **`24 bit`** for 24-bit DACs) with **`15th-Order Ultra Shaper (352.8k+)`** (`shaper-15`; use `shaper-9` for 176.4/192 kHz max or `shaper-5` for 88.2/96 kHz max).

---

## 1. Filter Families (`aura-*`, `sinc-*`, `casc-sinc-*`)

### 1.1 `aura-analog-*` — Time-Domain & Analog-Realism Filters (`-135` to `-144 dB` Stopband)

Designed to keep ultrasonic imaging strictly below the analog floor of flagship DACs while minimizing step overshoot, impulse duration, and pre-ringing:

| Filter ID | Architecture | Passband | Full-Cascade Stopband | Step Over / Undershoot | Sonic Character |
|---|---|---|---:|---:|---|
| **`aura-analog-asym-transient`** | Gaussian apodizing + fractional cepstrum (`α=0.75`) quasi-minimum phase | 0–18 kHz `±0.000003 dB`, 20 kHz `-0.54 dB` | **-137.7 to -144.3 dB** (24 kHz+) | 27.1% / **0.046%** (pre-echo `-60.4 dB`) | Crisp, vivid transient snap with zero pre-echo smear and flat 18 kHz extension. |
| **`aura-analog-nonring-gauss`** | Convex IRLS min-overshoot Gaussian (linear phase, `0.0 μs` group delay) | 10 kHz `-1.1 dB`, 20 kHz `-5.0 dB` | **-135.5 to -140.2 dB** (27 kHz+) | **5.47% / 5.47%** (`1.41 ms` settle) | Warm, dense NOS/R2R-like realism without ultrasonic imaging artifacts. |
| **`aura-analog-adaptive-transient`** | **Non-LTI 2-path zero-phase stereo-linked hybrid**: steady = `aura-dpss-gauss-long` (-220 dB) / transient = `aura-analog-nonring-gauss` | Steady: `1.3e-13 dB` flat (0 CCIF distortion) | Steady **-220 dB** / Transient **-135 dB** | Transient **5.47%** | Best of both worlds: `-220 dB` clarity on sustained harmonics and decay, instant non-ringing punch on attacks. |

### 1.2 `aura-*` Digital Reference Filters (`-218` to `-252 dB` Stopband)

| Filter ID | Design | Target | Passband Ripple | Stopband Peak | Notes |
|---|---|---|---:|---:|---|
| **`aura-apod-minimax-Linear`** | Remez + polynomial sharpening (Linear phase) | 1x | `1.4e-9 dB` | **-221.6 dB** (21.8k+) | Precision apodizing; cleans up recording ADC ringing with exact linear phase. |
| **`aura-apod-minimax-Inter`** | Remez + sharpening (50% Intermediate phase) | 1x | `1.3e-9 dB` | **-221.5 dB** (21.8k+) | Balanced imaging and fast transient response. |
| **`aura-apod-minimax-Min`** | Remez + sharpening (Minimum phase, zero pre-ringing) | 1x | `1.6e-9 dB` | **-221.5 dB** (21.8k+) | Flagship daily 1x digital reference; immediate, tangible attack. |
| **`aura-dpss-gauss-medium` / `long` / `xl`** | 0th-order Slepian DPSS window (`NW=12/16/20`, Linear) | 1x | `3.3e-10 dB` | **-220.6 dB** (22.05k+) | Optimal time-frequency concentration; smooth, spacious, non-fatiguing. |
| **`aura-hires-clean-Inter` / `Min`** | Dedicated Hi-Res Remez + sharpening (`0–38 kHz` pass) | **Nx** | `2.8e-10 dB` | **-218.8 to -221.5 dB** | Essential for 88.2–192 kHz sources: preserves 0–38 kHz music while removing 45–90 kHz ADC noise humps. |
| **`aura-sinc-4m-nupols`** | **4,194,305-tap** Non-Uniform Partitioned FFT (CUDA / OpenCL FP64) | 1x | `2.6e-12 dB` | **-252.1 dB** (22.05k+) | Theoretical brickwall extreme (~3 s look-ahead delay; GPU ON recommended). |

### 1.3 General-Purpose `sinc-*` & `casc-sinc-*` Filters
- **`sinc-64k` / `256k` / `256k-deep` / `1m` / `2m` / `4m`**: Uniform partitioned FP64 FFT Sinc filters labeled by tap length (65k to 4.19M taps; GPU FP64 FDL supported).
- **`casc-sinc-gauss-*`**, **`casc-sinc-sharp-*`**, **`casc-sinc-steep-*`**, **`casc-sinc-hb-*`**: Cascaded polyphase Sinc variations with `Linear` / `Inter` / `Min` phase options (see [FILTERS.md](FILTERS.md)).

---

## 2. DSD Modulators (`Aurallis7-*`, `SDM7`, `SDM5`)

### 2.1 `Aurallis7` Streaming Trellis Modulators (M-Algorithm Look-Ahead)

New in v1.1.0, **`Aurallis7-256-AVX2`** and **`Aurallis7-512-AVX2`** combine three optimizations so **non-AVX-512 CPUs** (Intel Core 12th–14th Gen / Core Ultra, Ryzen 5000, etc.) can run Aurallis7 in real time—even at **DSD512**—using pure AVX2 instructions:
1. **Mixed-Precision Hybrid Core**: Keeps the 7th-order NTF loop integrators in full **FP64** while moving OOB filtering, ISI transition tracking, branch cost evaluation, and 8-wide bitonic selection to **FP32 AVX2** (all 8 lanes in one 256-bit register).
2. **Adaptive Beam Width (`M = 4 ↔ M = 8`)**: Runs `M = 4` during steady low/mid-level music and expands seamlessly to `M = 8` on high amplitude (`|x| > 0.48`), steep transients (`|dx| > 0.14`), or elevated integrator states (`max|t| > 4.2`) with hold hysteresis for 0 overload resets.
3. **Radix-4 (2-Bit Simultaneous Look-Ahead)**: In `M = 4` steady mode, evaluates 2 samples (`4 × 4 = 16` candidates) per single exact top-4 AVX2 selection and 4-wide FP64 state gather, halving sort and permutation overhead.

| Modulator | Rate | Audible DR20 | Wideband DR50 | 50–500 kHz NFM | Audible NFM | ΔTr (DAC ISI) | Overload Resets | Speed (9800X3D) |
|---|---|---:|---:|---:|---:|---:|---:|---|
| **`Aurallis7-256-optimized`** | **DSD256** | **229.3 dB** | **150.2 dB** | **0.76 dB** | **0.73 dB** | **-2.20 pp** | **0** | **1.84x** (AVX-512) |
| **`Aurallis7-256-AVX2`** | **DSD256** | **227.9 dB** | **148.2 dB** | **0.15 dB** | **1.68 dB** | **-3.03 pp** | **0** | **2.91x** (**Pure AVX2**) |
| `Aurallis7-256-super` | DSD256 | 232.9 dB | 153.5 dB | 2.49 dB | 1.18 dB | -9.88 pp | 0 | 1.88x |
| `Aurallis7-256-fast` | DSD256 | 229.7 dB | 150.8 dB | 4.09 dB | 1.47 dB | -8.66 pp | 0–1 | 2.7x |
| **`Aurallis7-512-AVX2`** | **DSD512** | **204.2 dB** | **200.7 dB** | **0.94 dB** | **0.46 dB** | -12.7 pp | **0** (0.68) | **1.39x** (**Pure AVX2**) |
| **`Aurallis7-512-fast`** | **DSD512** | **204.3 dB** | **200.7 dB** | **0.61 dB** | **1.02 dB** | -10.9 pp | **0** (0.60) | **1.33x** (AVX-512) |

### 2.2 Fast 1-Loop ΔΣ Modulators (`SDM7` / `SDM5`)
- **`SDM7 High Precision`** (`sdm7-precision`): Highest resolution & stability among ultra-fast 7th-order modulators (`222.3 dB` DR20, `~9x` real-time at DSD256).
- **`SDM7 * 512x`**: Wideband-optimized zero placement for DSD512 on AVX2 CPUs (`~3x` real-time).
- **`SDM5 *`**: Gentler ultrasonic slope for sensitive analog output stages or classic DSD64/128 DACs.

---

## 3. PCM Multi-Bit Noise Shapers

| ID | Label | Measured DR20 (24-bit @ 705.6 kHz) | Best For |
|---|---|---:|---|
| **`shaper-15`** | **15th-Order Ultra Shaper (352.8k+)** | **225.7 dB** | 352.8–768 kHz DACs (auto-falls back safely at lower rates) |
| **`shaper-9`** | **9th-Order High Shaper (176.4k+)** | **223.7 dB** | 176.4 / 192 kHz DACs |
| **`shaper-5`** | **5th-Order Audio-Band Shaper** | **207.1 dB** | 88.2 / 96 kHz & NOS DACs |
| **`shaped-tpdf` / `tpdf` / `none`** | High-Pass / Flat TPDF / Rounding | 154.2 dB (`tpdf`) | Zero-feedback dithering or pure rounding verification |

---

## 4. Recommended Safety & Headroom Settings
- **Precision Digital Volume (`-3.0 dB` default)**: Prevents `+3 dBTP` inter-sample overs from pushing DSD modulators or PCM full scale into saturation.
- **Look-Ahead Peak Protection (`SafeHeadroom`, default ON)**: 2 ms look-ahead monotonic cubic gain shaping (`-241` to `-259 dBc` AM sidebands); **bit-exact bypass** whenever signal stays below ceiling.
