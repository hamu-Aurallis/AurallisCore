# Aurallis Core

**English** | **[日本語 (Japanese)](README.ja.md)**

[![Version](https://img.shields.io/badge/release-v1.3.0-d4b06c?style=flat-square)](CHANGELOG.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1b2434?style=flat-square)](#system-requirements)
[![License](https://img.shields.io/badge/license-GPLv3-34d399?style=flat-square)](LICENSE)
[![Precision](https://img.shields.io/badge/DSP-64--bit%20FP64-7ab2f5?style=flat-square)](#why-aurallis-core)
[![Support on BOOTH](https://img.shields.io/badge/support-BOOTH-fc4d50?style=flat-square)](https://hamu-aurallis.booth.pm/)

**Unleash your DAC's true analog potential with real-time 64-bit floating-point upsampling, 4.19-million-tap FIR filtering, 64-bit Pre-DSP, the Aurallis Organic Engine output-stage analog modeler, a built-in direct FP64 music player, and 64-bit look-ahead Trellis DSD modulation.**

**Aurallis Core** is an open-source (GPLv3) Windows real-time audio DSP engine, **built-in direct FP64 music player**, and bit-perfect virtual ASIO driver. Play local audio files directly through the integrated **`Aurallis Core Player` (`PLAYER` tab)** — or receive stereo PCM from external players such as Qobuz, foobar2000, or Roon via the virtual ASIO driver or WASAPI Loopback — shape your sound with a full **64-bit FP64 Pre-DSP suite** (12-band PEQ, ISO 226 Dynamic Loudness, WAV Convolution, BS2B / Advanced ITD Crossfeed, and NOS Sinc Compensation) and the optional **`Aurallis Organic Engine`** (64-bit FP64 16×-grid SET triode / Class-A power tube / discrete Class-A solid-state output-stage analog modeling), and perform studio-grade **1-bit DSD modulation (up to DSD512)** or **high-precision PCM upsampling (up to 705.6 / 768 kHz)** directly to your USB DAC via Native ASIO or WASAPI Exclusive.

![Aurallis Core — HOME (Signal Path, 32-Band Spectrum Analyzer & FP64 Digital Volume)](docs/images/aurallis-home.jpg)

![Aurallis Core — PEQ / DSP (12-Band Parametric EQ, ITD Crossfeed, ISO 226 Loudness & FP64 Convolution)](docs/images/aurallis-peq-dsp.jpg)

![Aurallis Core — PLAYER (Built-In Direct FP64 Music Player)](docs/images/aurallis-player.jpg)

---

## Why Aurallis Core?

On-chip digital filters and delta-sigma modulators inside commercial DAC silicon are constrained by tiny die area, power budgets, and fixed-point arithmetic. Aurallis Core moves that heavy mathematics to your desktop CPU (AVX2 / AVX-512) and FP64-capable GPU, letting your DAC focus purely on clean D/A conversion and analog output:

- **End-to-End 64-Bit Floating-Point (`FP64`) Pipeline**: Interpolation filters, digital volume attenuation, look-ahead peak protection, and modulators all compute in full double precision.
- **Custom `aura-*` Filter Architecture**:
  - **Digital Reference (`aura-apod-minimax-*`, `aura-dpss-gauss-*`, `aura-hires-clean-*`)**: `< 10⁻⁹ dB` passband ripple and **`-220 dB`** stopband attenuation across the full cascade.
  - **Non-LTI Adaptive Transient Hybrid (`aura-analog-adaptive-transient`)**: Combines `-220 dB` DPSS precision on steady tones with zero-phase, ultra-low-overshoot (`5.47%`) non-ringing Gaussian response on musical transients — zero CCIF distortion on steady signals, razor-sharp realism on percussion and plucked strings.
  - **4.19-Million-Tap NUPOLS (`aura-sinc-4m-nupols`)**: Non-uniform partitioned FFT convolution reaching **`-252.1 dB`** stopband rejection with optional GPU acceleration.
- **`Aurallis7` Look-Ahead Trellis DSD Modulator (AVX-512, Hybrid `Aurallis7-*-AVX2` & Opt-In Multi-Core Acceleration)**: Unlike conventional 1-step greedy delta-sigma modulators, `Aurallis7` tracks up to **8 parallel beam candidates** and looks **48–64 bits into the future** to pick the optimal 1-bit stream — achieving **> 229 dB audible-band dynamic range**, **< 1 dB noise floor modulation (NFM)**, and **zero overload resets** in real time. Pure-AVX2 hybrid variants **`Aurallis7-256-AVX2` (`2.91x`)** and **`Aurallis7-512-AVX2` (`1.39x`)** bring real-time DSD256/DSD512 trellis modulation to AVX2-only CPUs, and opt-in **100% unmodified parity-matched multi-core acceleration** (`4 / 6 / 8` threads) roughly doubles DSD512 throughput (`Aurallis7-512-super` `2.05–2.11x`, `Aurallis7-512-avx2` `2.34x`).
- **Aurallis Organic Engine (`HOME` → `Sound Control` Integrated Deck, New in v1.3.0)**: Optional 64-bit FP64 4-stage $C^\infty$ output-stage analog modeling running directly on the 16× oversampled grid (`705.6 / 768 kHz` for DSD, `>= 176.4 kHz` for PCM; bit-exact bypass when OFF or on `< 176.4 kHz` PCM, clickless 20 ms live ramps). Choose between three physical topologies — **`aura-tube-warm`** (SET triode tube warmth), **`aura-tube-rich`** (Class-A power tube + heavy iron transformer), and **`aura-classa-pure`** (discrete pure Class-A solid-state) — with 2-pole Miller HF IMD protection, monotonic `H2 > H3 > H4 > H5` iron-core saturation, unity-gain cathode/B+ breathing, and toggleable **`Voicing` / `Flat FR` (`0.00 dB`)**. Verified **`-308.08 dBFS`** 8-phase aliasing at 768 kHz MAX, **`-112 dBFS`** CCIF 19+20 kHz IMD, and virtually zero DSD512 speed overhead.
- **64-Bit FP64 Pre-DSP Suite (`PEQ / DSP` tab, ADI-2-Style Workspace)**: Live 12-band Parametric EQ (10 renameable preset slots, Auto-Preamp, Equalizer APO / AutoEQ `.txt` & XML import/export), **ISO 226 Dynamic Loudness** (coupled to the FP64 volume dial over a 20 dB ramp below `Vol-Ref`, bit-exact bypass above), 64-bit partitioned FFT WAV convolution (auto-resampled in FP64), selectable 10-step **BS2B Standard / Advanced ITD** headphone crossfeed (2-pole head-shadowing + sub-sample cubic Hermite fractional delay `180–315 µs`, mono bass unity), **NOS DAC 65-tap linear-phase inverse-sinc FIR** (`+3.22 dB @ 20 kHz / 44.1 kHz`), L/R balance (`-6..+6 dB` attenuation-only), and `180°` polarity invert — all hot-swappable with 12 ms crossfade.
- **Built-In Direct FP64 Music Player (`Aurallis Core Player`, `PLAYER` tab)**: Plays local **WAV** (8/16/24/32-bit PCM & 32/64-bit float), **AIFF/AIFC**, **DSF** (DSD64–DSD512), **FLAC**, **MP3**, **M4A (ALAC/AAC)**, **WMA**, and **OGG** directly through the end-to-end FP64 Pre-DSP → FIR → Modulator → DAC pipeline without the virtual ASIO driver — featuring cover-art album grid (`Hi-Res` badges), large-jacket album detail view (`Back` button & mouse Back `XButton1`), album-grouped track list, Qobuz-style playlist view with `⋮` menus and opt-in **`＝` drag-to-reorder editing** (plus M3U/M3U8 import/export), and automatic multi-encoding tag/artwork detection (UTF-8 / Shift-JIS / EUC-JP / UTF-16 / CP1252).
- **High-Precision PCM Upsampling (Up to 768 kHz)**: Reuse every filter with 24-bit or 32-bit output and a **15th-order multi-bit noise shaper** (`shaper-15`, **225.7 dB DR20** at 24-bit / 705.6 kHz).
- **Multi-Vendor FP64 GPU Offload**: Supports both **NVIDIA CUDA** and **OpenCL FP64 (`cl_khr_fp64`)** for AMD Radeon (RDNA2+), Intel Arc B-Series, and legacy GeForce GPUs, with seamless automatic CPU fallback.
- **Windows 11 Hybrid CPU Real-Time QoS**: Prevents EcoQoS throttling on Intel Core Ultra 200S / 12th–14th Gen hybrid CPUs using `HighQoS`, dynamic `EfficiencyClass` P-core CPU Set pinning (untouched on homogeneous Ryzen CPUs), MMCSS `"Pro Audio"` thread priority, and a 1.0 ms high-resolution waitable timer.
- **Hardware-Inspired 4-View Dark UI (English & Japanese, `1280 × 850`)**: Integrated bottom navigation (`Settings` · `PEQ / DSP` · `HOME` · `PLAYER`), front-panel OLED `SIGNAL PATH` (`PRE-DSP / SAFETY` + live conversion speed pill `SPEED x.xx`), latency-synchronized **32-band real-time FFT spectrum analyzer with ADI-2-style 2 s peak-hold L/R dB & red `OVR` clip alert**, unified **`-99.0 .. 0.0 dB` FP64 Precision Digital Volume** rotary dial on both `HOME` and `PLAYER`, live filter/modulator hot-swap, system tray & auto-reconnect, and serverless GitHub Releases auto-update (SHA-256 verified).

### Documentation

| Document | Description |
|---|---|
| **[FILTER_AND_MODULATOR_GUIDE.en.md](FILTER_AND_MODULATOR_GUIDE.en.md)** | Complete English guide to all filters, `Aurallis7` / `SDM` modulators, PCM shapers, and recommended presets |
| **[FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md)** | Full Japanese filter, modulator & PCM shaper guide (日本語) |
| **[REFERENCE_DSP.md](REFERENCE_DSP.md)** | Technical specifications & digital audit measurements (`aura-*`, `Aurallis7`, GPU FP64, QoS, FFT) |
| **[FILTERS.md](FILTERS.md)** | Specifications for cascaded polyphase Sinc (`casc-sinc-*`), long FFT Sinc (`sinc-64k..4m`), and 1-loop ΔΣ modulators |
| **[CHANGELOG.md](CHANGELOG.md)** | Release history & v1.3.0 release notes |

---

## System Requirements

- **OS**: Windows 11 / 10 64-bit (.NET Framework 4.8+, built into Windows)
- **CPU**: x64 CPU with AVX2 / FMA (Intel 4th Gen+ / AMD Zen+)
  - **AVX2 CPUs** support real-time DSD256/DSD512 trellis modulation via the pure-AVX2 hybrid modulators (`Aurallis7-256-AVX2` / `Aurallis7-512-AVX2`) as well as ultra-light `SDM7` / `SDM5`.
  - **AVX-512 CPUs** (e.g., AMD Ryzen 7000 / 9000) automatically enable the accelerated `Aurallis7` path, supporting full-precision `Aurallis7-256-optimized` and `Aurallis7-512-fast`.
  - **Hybrid CPUs** (Intel Core Ultra 200S / 12th–14th Gen) automatically activate HighQoS + P-core scheduling.
- **GPU (Optional)**: FP64-capable GPU (NVIDIA CUDA 11+ or OpenCL `cl_khr_fp64` on AMD Radeon RDNA2+ / Intel Arc B). Full functionality runs on CPU alone if no FP64 GPU is present.
- **DAC**: USB DAC with official ASIO driver (Native DSD / Native PCM), or WASAPI Exclusive (DoP / PCM).

---

## Quick Start (4 Steps)

### Step 1: Download & Extract to a Permanent Folder
1. Download `AurallisCore-1.3.0-win-x64.zip` from the **[Releases](https://github.com/hamu-Aurallis/AurallisCore/releases/latest)** page.
2. Right-click the ZIP → **Properties** → check **Unblock** (if shown) → **OK**.
3. Extract to a permanent location such as `C:\Tools\AurallisCore`.
   > *Note*: If you register the virtual ASIO driver, Windows records the absolute path to `bin\AurallisCoreDriver.dll`. If you move the folder later, simply re-run driver registration.

### Step 2: Launch & Configure Your DAC (`Settings` Tab)
1. Double-click **`AurallisCore.exe`** in the extracted folder.
   - If Windows SmartScreen appears, click **More info** → **Run anyway**.
   - The UI automatically matches your Windows display language (English or Japanese). You can switch anytime under the **`Settings`** tab → **Language**.
2. Open the **`Settings`** tab in the bottom navigation bar (all changes auto-save immediately):
   - Set **Output Mode** (`Native ASIO` recommended) and choose your DAC under **ASIO Driver Output** (click **Rescan Devices** if needed).
   - Keep **44.1 / 48 kHz Clock Family** set to **`Lock to 44.1 kHz Family`** (default) for maximum DSD512 DAC compatibility.
   - Keep **Look-Ahead Peak Protection** (`SafeHeadroom`) **ON** (bit-exact bypass below ceiling).

### Step 3: Choose Your Output Format, Filters & Volume (`HOME` Tab)
1. Open the **`HOME`** tab and configure **Sound Control** (every filter, modulator, and PCM shaper can also be hot-swapped live while playing!):
   - **Recommended DSD256 Starting Point**:
     - `1x Filter`: `aura-apod-minimax-Min` (reference precision) or `aura-analog-adaptive-transient` (hybrid clarity + transient punch)
     - `Nx Filter`: `aura-hires-clean-Inter`
     - `DSD Modulator`: `Aurallis7-256-optimized` (AVX-512) or `Aurallis7-256-AVX2` (AVX2), or `SDM7 High Precision` for ultra-low CPU load
   - **Recommended PCM Starting Point**:
     - `Output Format`: `PCM` / `Max PCM Rate`: match your DAC (e.g., `768 kHz`)
     - `Multi-Bit Noise Shaper`: `15th-Order Ultra Shaper (352.8k+)` / `Preserve Integer Multiple` (in `Settings`): **ON**
2. Check the **`FP64 Precision Digital Volume`** rotary dial on the right (`-99.0 .. 0.0 dB`, default **`-3.0 dB`** protects against inter-sample overs):
   - **Mouse wheel**: `0.5 dB` steps · **`Shift` + wheel** or **vertical drag**: `0.1 dB` fine steps · **Double-click**: reset to `-3.0 dB` · **Mute** button / middle-click / `M`: toggle mute.
3. *(Optional)* Open the **`PEQ / DSP`** tab anytime to adjust the 12-band PEQ (with Equalizer APO / AutoEQ `.txt` import), volume-coupled **ISO 226 Dynamic Loudness**, 64-bit WAV Convolution, **BS2B / Advanced ITD Crossfeed**, **NOS DAC Sinc Compensation**, L/R balance, or 180° polarity invert.

### Step 4: Start Listening — Built-In Player OR External Players

#### Option A: Built-In Direct FP64 Music Player (`PLAYER` Tab — No Driver Setup Needed)
1. Click the **`PLAYER`** tab in the bottom navigation bar (ensure external output on `HOME` is Stopped).
2. Add your local music folders in the left pane and play **WAV, AIFF, DSF (DSD64–512), FLAC, MP3, M4A (ALAC/AAC), WMA, or OGG** directly through the FP64 engine to your DAC.
3. Browse by **Albums** (cover-art tile grid → large-jacket detail view with `Back` & mouse Back `XButton1`), **Tracks**, **Artists**, or **Playlists** (`⋮ → Edit Tracks & Order` to drag-reorder with `＝` handles, plus M3U/M3U8 import/export).

#### Option B: External Players via Virtual ASIO Driver (Qobuz, foobar2000, Roon, etc.)
1. **First Time Only — Register the Virtual ASIO Driver**:
   - **In-App (Recommended)**: Click **`Register Driver`** at the bottom-right of `HOME` and approve the Administrator (UAC) prompt. The status badge switches from `Setup Required` to `Stopped`.
   - **PowerShell (Manual Register / Unregister)**: Open **Windows PowerShell as Administrator** in the `AurallisCore` folder:
     ```powershell
     # Register
     powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1

     # Unregister (for clean uninstall)
     powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister
     ```
   > *Tip*: To process browser or desktop app audio without registering the virtual driver, set **Input** to **`WASAPI Loopback`** under the **`Settings`** tab.
2. On **`HOME`**, click **`Start`** (gold button, bottom-right) — status changes to `Standby`.
3. In Qobuz, foobar2000, or Roon, select ASIO output device **`Aurallis Core`** and press Play!
   > *Safety*: Lower your amplifier / DAC volume before the first test playback and confirm your DAC displays the expected DSD / PCM rate.

---

## FAQ & Troubleshooting

### Q1. DSD512 is silent (no audio / DAC does not lock)
Many USB DACs (including common ESS/XMOS designs) only support **44.1 kHz-family DSD512 (22.5792 MHz)** and silently mute if sent 48 kHz-family DSD512 (24.576 MHz).
- Ensure **`Settings` tab → 44.1 / 48 kHz Clock Family** is set to **`Lock to 44.1 kHz Family`** (default). Both 44.1 kHz and 48 kHz PCM sources will cleanly convert to 22.5792 MHz DSD512.

### Q2. `ASIO init failed: No device` or cannot open DAC
Another application (player, DAW, or browser) is holding exclusive access to your DAC, or the USB link reset.
- Stop playback in all other audio apps, verify your DAC's USB input is active, click **`Settings` tab → Rescan Devices**, and reselect your ASIO driver.

### Q3. Status stays `Driver Busy`, or `PLAYER` / `HOME` shows a notice banner
- If status stays **`Driver Busy`**, your external music player still has the `Aurallis Core` virtual driver open. Stop playback in that player (and temporarily switch its output device if needed) before clicking **`Start`**.
- **`Aurallis Core Player` (`PLAYER`)** and external virtual driver / loopback (`HOME`) are strictly mutually exclusive to avoid audio-path confusion — click the one-click stop button on the amber banner whenever switching between them.

### Q4. Short 1–3 second delay when pressing Play
This is expected behavior: Aurallis Core fills the initial buffer (default `750 ms`) plus the linear-phase FIR look-ahead delay (`~3.0 s` for the 4.19M-tap `aura-sinc-4m-nupols` / `sinc-4m`). For snappy response, use `aura-apod-minimax-Min`, `aura-dpss-gauss-long`, or `aura-analog-adaptive-transient`.

### Q5. Audio dropouts or crackles on DSD512 / `Aurallis7`
- `Aurallis7-512-fast` is tuned for **AVX-512** CPUs (e.g., Ryzen 7000/9000). On **AVX2-only** CPUs, use **`Aurallis7-512-AVX2`**, **`SDM7 High Precision 512x`**, or **`SDM7 Balanced 512x`** for DSD512, or **`Aurallis7-256-AVX2` / `SDM7 High Precision`** for DSD256.
- Increase **Initial Buffer (ms)** in the **`Settings`** tab to `1000–1500 ms` on heavily loaded systems.

### Q6. When is GPU acceleration used?
FP64 GPU offload (CUDA / OpenCL `cl_khr_fp64`) accelerates ultra-long FFT FIR filters (`aura-sinc-4m-nupols`, `sinc-256k..4m`, `casc-sinc-sharp-xl*`) and cross-family polyphase resampling. Shorter `aura-apod-*` / `aura-dpss-*` / `aura-analog-*` filters already run at `55x–86x` real-time on CPU alone and automatically stay on CPU to avoid PCIe overhead.

### Q7. How do I report a bug?
1. Make sure conversion is **Stopped** (this allows full DAC rate probing).
2. Click **`Diagnostics`** at the bottom-right of the main window.
3. Attach the generated `logs\AurallisCore-diag-*.txt` file to a [GitHub Issue](.github/ISSUE_TEMPLATE/bug_report.md).

### Q8. How do I update or uninstall?
- **Auto-Update (Recommended)**: Open **`Settings` tab → `About, Updates & Support`** to check for new GitHub Releases, verify SHA-256 automatically, and update in place. (Manual update: exit Aurallis Core & external players, then overwrite the folder with the new ZIP; settings and library data in `%LOCALAPPDATA%\AurallisCore\` are preserved.)
- **Uninstall**: Run `powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister` in an Administrator PowerShell (if you registered the virtual driver), then delete the extracted folder.

---

## Building from Source & CLI Verification

Requires **llvm-mingw (x86_64 UCRT, Clang 17+ / C++20)** and Windows **.NET Framework 4.8** (`csc.exe`, built into Windows).

```powershell
# Build engine, virtual ASIO driver, and desktop UI (auto-detects clang++)
powershell -ExecutionPolicy Bypass -File .\Build.ps1

# Optional: specify clang++ path explicitly
powershell -ExecutionPolicy Bypass -File .\Build.ps1 -Compiler "C:\llvm-mingw\bin\clang++.exe"
```

### Engine Verification & Benchmarks
```powershell
# Full DSP, filter catalogue, modulator & DoP self-test
.\bin\AurallisCoreEngine.exe --dsp-test

# Digital audit (DR20/DR50, NFM, ISI, overload resilience)
.\bin\AurallisCoreEngine.exe --audit

# Verify CUDA & OpenCL FP64 GPU FDL exact parity against CPU (max error 0)
.\bin\AurallisCoreEngine.exe --test-gpu-fdl
.\bin\AurallisCoreEngine.exe --test-gpu-fdl --gpu-device opencl

# DSD256 benchmark (Aurallis7-256-optimized)
.\bin\AurallisCoreEngine.exe --benchmark --mode dsd --rate 256 `
  --1x aura-apod-minimax-Min --modulator aurallis7-256-optimized --seconds 5
```

---

## Support Development

**Aurallis Core** is 100% free and open-source software under the GNU GPLv3 license — every filter, modulator, and GPU feature is unlocked for everyone.

If Aurallis Core enhances your music listening and you would like to support ongoing DSP filter research, DAC hardware compatibility testing, and future development, optional donations are gratefully accepted on **BOOTH**:

- **BOOTH (Optional Developer Support)**: https://hamu-aurallis.booth.pm/

You can also open the support page anytime from **`Settings` tab → `About, Updates & Support`** inside the app.

---

## License & Trademarks

- Distributed under the **GNU General Public License v3.0 (GPLv3)**. See [LICENSE](LICENSE) / [COPYING.txt](COPYING.txt) for the full text.
- Included Steinberg ASIO SDK headers under `vendor/asio/` are used under the GPLv3 license option.
- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH.
- **DSD** is a registered trademark of Sony Group Corporation.
