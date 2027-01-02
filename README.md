# Aurallis Core

**English** | **[日本語 (Japanese)](README.ja.md)**

[![Version](https://img.shields.io/badge/release-v2.1.1-d4b06c?style=flat-square)](CHANGELOG.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1b2434?style=flat-square)](#system-requirements)
[![UI](https://img.shields.io/badge/UI-Native%20C%2B%2B20%20GPU-60a5fa?style=flat-square)](#why-aurallis-core)
[![Precision](https://img.shields.io/badge/DSP-64--bit%20FP64%20%2F%20106--bit%20DD-7ab2f5?style=flat-square)](#why-aurallis-core)
[![License](https://img.shields.io/badge/license-GPLv3-34d399?style=flat-square)](LICENSE)
[![Support on BOOTH](https://img.shields.io/badge/support-BOOTH-fc4d50?style=flat-square)](https://hamu-aurallis.booth.pm/)

**Unleash your DAC's true analog potential with a zero-dependency native C++20 GPU UI, end-to-end 106-bit Double-Double / 64-bit FP64 upsampling up to 16.77 million taps, Aurallis Organic & Spatial Audio engines, a built-in direct music player with synced lyrics & 0-sample gapless playback, and 64-bit look-ahead Trellis DSD modulation.**

**Aurallis Core** is an open-source (GPLv3) Windows real-time audio DSP engine, **built-in direct 106-bit / FP64 music player**, and bit-perfect virtual ASIO driver. Play local audio files directly through the integrated **`Aurallis Core Player` (`PLAYER` tab)** — or receive stereo PCM from external players such as Qobuz, foobar2000, or Roon via the virtual ASIO driver or WASAPI Loopback / Capture — shape your sound with a full **64-bit / 106-bit Pre-DSP suite** (de-cramped 12-band PEQ, **Aurallis Spatial Engine v2** 360° & BRIR, **Aurallis Organic Engine** output-stage analog modeling, ISO 226 Dynamic Loudness, ITU-R BS.1770-4 Loudness Normalization, 64-bit WAV Convolution, BS2B / Advanced ITD Crossfeed, and NOS Sinc Compensation), and deliver studio-grade **1-bit DSD modulation (up to DSD512)** or **high-precision PCM upsampling (up to 705.6 / 768 kHz)** directly to your USB DAC via Native ASIO or WASAPI Exclusive.

---

## Screenshots (v2.1.0 Native C++20 GPU UI)

### HOME — Easy Mode & Advanced Mode (`106-bit FULL`, CUDA/OpenCL GPU, Live 32-Band Spectrum & Organic Engine)
![Aurallis Core — HOME (Easy Mode: Load & Sound Style Presets, Simplified Organic Engine & Live Spectrum)](docs/images/aurallis-home-easy.jpg)

![Aurallis Core — HOME (Advanced Mode: 1x/Nx Filter, Modulator, Full Organic Engine Deck & 106-bit Digital Volume)](docs/images/aurallis-home-advanced.jpg)

### PEQ / DSP — Aurallis Spatial Engine v2 (360° / HRTF / BRIR), 12-Band De-Cramped PEQ, Crossfeed, ISO 226 & 64-bit Convolution
![Aurallis Core — PEQ / DSP (Spatial Audio 360°, 12-Band Parametric EQ, ITD Crossfeed, ISO 226 Loudness & Convolution)](docs/images/aurallis-peq-dsp.jpg)

### Aurallis Core Player — Library, Fullscreen Now Playing, Synced Lyrics & OLED Spectrum Queue
![Aurallis Core — PLAYER (Built-In Direct 106-bit / FP64 Music Player & 32-Band Spectrum)](docs/images/aurallis-player.jpg)

![Aurallis Core — Fullscreen Now Playing (50:50 Split, Blurred Artwork & Synced Lyrics via LRCLIB)](docs/images/aurallis-now-playing-lyrics.jpg)

![Aurallis Core — Fullscreen Now Playing (Inline 32-Band OLED Spectrum & Drag-Reorder Queue)](docs/images/aurallis-now-playing-queue.jpg)

### Airy Sky Light Mode & List-Detail Settings (`v2.1.0`)
![Aurallis Core — HOME (Airy Sky Light Mode & Live 32-Band Spectrum)](docs/images/aurallis-home-light.jpg)

![Aurallis Core — Settings (Material 3 List-Detail & Grouped Rows)](docs/images/aurallis-settings.jpg)

---

## Why Aurallis Core?

On-chip digital filters and delta-sigma modulators inside commercial DAC silicon are constrained by tiny die area, power budgets, and fixed-point arithmetic. Aurallis Core moves that heavy mathematics to your desktop CPU (AVX2 / AVX-512) and FP64-capable GPU, letting your DAC focus purely on clean D/A conversion and analog output:

- **Zero-Dependency Native C++20 GPU-Accelerated UI (`Direct3D 11` + `Direct2D 1.1` + `DirectWrite` + `DirectComposition`)**:
  - Completely rewritten in native C++20 — **no .NET runtime required**. Per-region GPU offscreen bitmap caching and partial dirty-rect presentation (`Present1`) keep steady-state redraws at **0.3–0.5 ms** even at 4K 150% DPI.
  - Supports **Dark Mode & Airy Sky Light Mode** (live toggle in the sidebar), selectable **60 / 75 / 90 / 120 / 144 fps** VSync-paced rendering, English & Japanese instant switching, hardware-clock-synchronized **32-band FFT spectrum analyzer** with selectable **`20 kHz` / `50 kHz` extended Hi-Res range** (2-zone log scale placing 20 kHz at 2/3 width for generous 20–50 kHz ultrasonic monitoring, latency-matched up to 23.8 s for 16M-tap filters), a **unified top-sidebar Player / External Input switcher & status card** (mode-locked while playing, disabling Player controls when External Input is selected), and serverless GitHub Releases auto-update with CNG SHA-256 verification.
- **End-to-End 106-Bit Double-Double (`DD106`) & 64-Bit `FP64` Pipeline**:
  - Choose between **`64-bit FP64`** and **`106-bit Double-Double`** Pre-DSP live with 12 ms crossfade. Paired with **`aura-wta-4m-106bit` / `aura-wta-8m-106bit` / `aura-wta-16m-106bit`** (up to **16.77 million taps**, `-260 dB` image rejection, CUDA PTX & OpenCL 106-bit FDL GPU offload, and 106-bit `DoubleRate::run_dd` up to the modulator input), audio flows through an unbroken **106-bit FULL** precision path (`~32` decimal digits, zero 53-bit rounding).
  - Also includes **8M / 16M-tap NUPOLS Sinc** (`aura-sinc-8m-nupols`, `aura-sinc-16m-nupols`), **`-220 dB`** Remez apodizing & DPSS filters (`aura-apod-minimax-*`, `aura-dpss-gauss-*`, `aura-hires-clean-*`), and **`aura-analog-adaptive-transient`** with zero-phase HPSS tonal protection (`0.00157 dB` attack stability, `5.47%` non-ringing overshoot).
- **Beginner-Friendly `Easy / Advanced` Mode & In-App Guide**:
  - **`Easy` Mode** lets anyone get optimal sound immediately by choosing **System Load (`Low / Mid / High`)** and a **Sound Style Preset** (`Balanced`, `High-Res Reference`, `Natural / Analog`, `Hi-Res Clean`), alongside a simplified Organic Engine (Amp Type + Strength only).
  - **`Advanced` Mode** unlocks independent 1x/Nx filters, full modulator/shaper selection, and detailed Organic Engine controls. Every section and active filter/modulator features an inline **`ⓘ` info popup**, right-side one-line dropdown hints, and a 4-tab **Usage Guide** inside `Settings`.
- **Built-In Direct Music Player (`Aurallis Core Player`, `PLAYER` Tab)**:
  - Plays **FLAC** (bit-exact native `dr_flac` → FP64 decoding), **DSF & DFF (DSDIFF)** (native `-220 dB` Byte-LUT SIMD `DsdDecimator64`, green `DSD` badge), **WAV** (PCM & 32/64-bit float), **AIFF/AIFC**, **MP3**, **M4A (ALAC/AAC)**, **WMA**, and **OGG** directly into the 106-bit / FP64 engine without the virtual ASIO driver.
  - **True 0-Sample Gapless Playback** (pre-opens next track 15 s early for seamless same-rate transitions), **Persistent Metadata Cache** (`library_cache.bin` for instant startup & folder switching with incremental delta scanning), **Expandable Library Search Bar** (`Ctrl+F`, click to expand scope filters for Title / Artist / Album / Folder + cross-folder background auto-indexing + Japanese IME support), **External `.cue` & Embedded FLAC `CUESHEET` support** (with split-track CUESHEET guard), **Fullscreen Now Playing** (50:50 centered split, blurred jacket backdrop, inline **32-band OLED Spectrum** & **Twin Analog VU Meter** toggle with IEC 300ms damped needle ballistics and selectable Theme-Linked / Obsidian Dark / Warm Ivory Classic dial faces, drag-reorder queue), **Synced Lyrics** (local `.lrc` → embedded → LRCLIB auto-fetch with TV-size rejection, active line fixed to artwork vertical center through the final line, configurable font size in Settings, click-to-seek), **Favorites (`♥`)**, Playlists (`M3U/M3U8`), cover-art zoom, and automatic **`????` corrupted-tag healing**.
- **Next-Generation DSD Modulators & PCM Noise Shapers**:
  - **`Aurallis7` Look-Ahead Trellis Modulators**: Tracks up to 8 parallel beam candidates 48–64 bits ahead (`> 229 dB` DR20, `< 1 dB` NFM, zero overload resets), including pure-AVX2 hybrids (`Aurallis7-256/512-AVX2`), Volterra ISI & SCF OOB-optimized **`Aurallis7-256/512-AKM*`**, and opt-in parity-matched multi-core acceleration (`4 / 6 / 8` threads).
  - **9th-Order `SDM9`** (`sdm9-balanced`: **`246.93 dB` DR20** at DSD256; `sdm9-precision-512` for DSD512) alongside ultra-light `SDM7` / `SDM5`.
  - **Multi-Bit PCM Upsampling (Up to 768 kHz)**: **`shaper-aurallis`** (M=4 look-ahead, `-6.04 dB` OOB reduction), **`shaper-r2r`** (47% fewer major-carry zero-crossings for NOS R-2R DACs), and 15th-order **`shaper-15`** (**225.7 dB DR20** at 24-bit / 705.6 kHz).
- **Aurallis Organic Engine, Spatial Engine v2 & Full 64-bit / 106-bit Pre-DSP**:
  - **Aurallis Organic Engine**: 4-stage $C^\infty$ output-stage analog modeling (`aura-tube-warm` 300B SET, `aura-tube-rich` KT88 Power Tube + Iron, `aura-classa-pure` Pure Class-A) with **all-rate support** (automatic internal 4×/8× `> 210 dB` oversampling for `< 176.4 kHz` PCM), **3-step Strength** (`Standard / Strong / Ultra`), toggleable `Voicing / Flat FR`, and 70 ms clickless relay dip on live ON/OFF.
  - **Aurallis Spatial Engine v2**: Uncolored FP64 LCR + 360° hybrid spatializer with presets (`Listening Room`, `360° Immersive`, `Nearfield Studio`, `Intimate Vocal`, `Concert Hall`, external BRIR), interactive stage visual, and 6 machined knobs.
  - **Complete Pre-DSP**: **De-cramped Matched Biquad64 12-band PEQ** (Orfanidis/Vicanek HF accuracy at 44.1/48 kHz, Equalizer APO / AutoEQ `.txt` & XML import/export, double-click numeric input), **ITU-R BS.1770-4 Loudness Normalization** (Per-Track / Always, `-23..-10 LUFS`), volume-coupled **ISO 226 Dynamic Loudness**, 64-bit partitioned FFT WAV Convolution, 10-step **BS2B / Advanced ITD Crossfeed**, **NOS DAC Sinc Compensation**, L/R balance, and 180° polarity invert.
- **Unified DSP Core (`Aurallis Core DSP`) & Hardware-Grade Reliability**:
  - Shares a **100% byte-for-byte identical DSP core** with Aurallis Core for Android.
  - Multi-vendor FP64 & 106-bit GPU offload (**NVIDIA CUDA** & **OpenCL `cl_khr_fp64`** for AMD Radeon RDNA2+ / Intel Arc B) with automatic CPU fallback, plus Windows 11 Hybrid CPU HighQoS + P-core CPU Set + MMCSS `"Pro Audio"` real-time scheduling.

### Documentation

| Document | Description |
|---|---|
| **[FILTER_AND_MODULATOR_GUIDE.en.md](FILTER_AND_MODULATOR_GUIDE.en.md)** | Complete English guide to all filters, `Aurallis7` / `SDM` modulators, PCM shapers, and recommended presets |
| **[FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md)** | Full Japanese filter, modulator & PCM shaper guide (日本語) |
| **[REFERENCE_DSP.md](REFERENCE_DSP.md)** | Technical specifications & digital audit measurements (`aura-*`, `Aurallis7`, GPU FP64, QoS, FFT) |
| **[FILTERS.md](FILTERS.md)** | Specifications for cascaded polyphase Sinc (`casc-sinc-*`), long FFT Sinc (`sinc-64k..16m`), and 1-loop ΔΣ modulators |
| **[CHANGELOG.md](CHANGELOG.md)** | Release history & full v2.1.1 release notes |

---

## System Requirements

- **OS**: Windows 11 / 10 64-bit (**no .NET runtime required** — standalone native C++20 Direct3D 11 / Direct2D 1.1 application)
- **CPU**: x64 CPU with AVX2 / FMA (Intel 4th Gen+ / AMD Zen+)
  - **AVX2 CPUs** support real-time DSD256/DSD512 trellis modulation via `Aurallis7-256-AVX2` / `Aurallis7-512-AVX2` as well as `SDM9` / `SDM7` / `SDM5`.
  - **AVX-512 CPUs** (e.g., AMD Ryzen 7000 / 9000) automatically enable the accelerated `Aurallis7` and 106-bit FFT paths.
  - **Hybrid CPUs** (Intel Core Ultra 200S / 12th–14th Gen) automatically activate HighQoS + P-core scheduling.
- **GPU (Optional for DSP)**: Any Direct3D 11 GPU for the UI; an FP64-capable GPU (NVIDIA CUDA 11+ or OpenCL `cl_khr_fp64` on AMD Radeon RDNA2+ / Intel Arc B) accelerates 4M/8M/16M-tap FP64 & 106-bit NUPOLS filters. Full DSP functionality runs on CPU alone if no FP64 GPU is present.
- **DAC**: USB DAC with official ASIO driver (Native DSD / Native PCM), or WASAPI Exclusive (DoP / PCM).

---

## Quick Start (4 Steps)

### Step 1: Download & Extract to a Permanent Folder
1. Download `AurallisCore-2.1.1-win-x64.zip` from the **[Releases](https://github.com/hamu-Aurallis/AurallisCore/releases/latest)** page.
2. Right-click the ZIP → **Properties** → check **Unblock** (if shown) → **OK**.
3. Extract to a permanent location such as `C:\Tools\AurallisCore`.
   > *Note*: If you register the virtual ASIO driver, Windows records the absolute path to `bin\AurallisCoreDriver.dll`. If you move the folder later, simply re-run driver registration.

### Step 2: Launch & Configure Your DAC (`Settings` Tab)
1. Double-click **`AurallisCore.exe`** in the extracted folder.
   - If Windows SmartScreen appears, click **More info** → **Run anyway**.
   - The UI automatically matches your Windows display language (English or Japanese) and supports instant **Dark / Light** theme switching in the top-right header. Open **`Usage Guide`** in the `Settings` top bar anytime for interactive explanations.
2. Open the **`Settings`** tab in the bottom navigation bar (all changes auto-save immediately):
   - Set **Output Mode** (`Native ASIO` recommended) and choose your DAC under **ASIO Driver Output** (click **Rescan Devices** if needed).
   - Keep **44.1 / 48 kHz Clock Family** set to **`Lock to 44.1 kHz Family`** (default) for maximum DSD512 DAC compatibility.
   - Keep **Look-Ahead Peak Protection** (`SafeHeadroom`) **ON** (bit-exact bypass below ceiling).

### Step 3: Choose Your Output Format, Presets & Volume (`HOME` / `PEQ / DSP` Tab)
1. Open the **`HOME`** tab and configure **Sound Control** (every filter, modulator, and PCM shaper can be hot-swapped live while playing!):
   - **`Easy` Mode (Recommended for first-time users)**: Select **Output Format** (`DSD` or `PCM`), **System Load** (`Low / Mid / High`), and a **Sound Style Preset** (`Balanced`, `High-Res Reference`, `Natural / Analog`, `Hi-Res Clean`). Click any **`ⓘ`** icon to read what each setting or active filter/modulator does.
   - **`Advanced` Mode**: Switch to `Advanced` at the top of Sound Control to pick 1x/Nx filters (including `aura-wta-4m/8m/16m-106bit` and `aura-analog-adaptive-transient`), DSD modulators (`Aurallis7-256-optimized` / `Aurallis7-256-AVX2` / `Aurallis7-256-AKM*` / `SDM9`), PCM noise shapers (`shaper-aurallis` / `shaper-r2r` / `shaper-15`), and full Organic Engine knobs independently.
2. Check the **`FP64 / 106-bit Precision Digital Volume`** rotary dial on the right (`-99.0 .. 0.0 dB`, default **`-3.0 dB`** protects against inter-sample overs), plus the optional **Loudness Normalization** bar underneath:
   - **Mouse wheel**: `0.5 dB` steps · **`Shift` + wheel** or **vertical drag**: `0.1 dB` fine steps · **Double-click**: reset to `-3.0 dB` · **Mute** button / middle-click / `M`: toggle mute.
3. *(Optional)* Open **`PEQ / DSP`** anytime for **Spatial Audio v2** (360° / HRTF / external BRIR), 12-band de-cramped PEQ (Equalizer APO / AutoEQ `.txt` import, double-click numeric entry), volume-coupled **ISO 226 Dynamic Loudness**, 64-bit WAV Convolution, **BS2B / ITD Crossfeed**, **NOS Compensation**, L/R balance, or 180° polarity invert.

### Step 4: Start Listening — Built-In Player OR External Players

#### Option A: Built-In Direct Music Player (`PLAYER` Tab — No Driver Setup Needed)
1. Click the **`PLAYER`** tab in the bottom navigation bar (ensure external output on `HOME` is Stopped).
2. Add your local music folders in the left pane and play **FLAC, DSF/DFF (DSD64–512), WAV, AIFF, MP3, M4A (ALAC/AAC), WMA, or OGG** (with `.cue` & embedded `CUESHEET` support and 0-sample gapless playback) directly through the 106-bit / FP64 engine to your DAC.
3. Click the bottom mini-player to open **Fullscreen Now Playing** with synced lyrics (centered to artwork, configurable font size), inline **32-band OLED spectrum** & **Twin Analog VU Meter**, and drag-and-drop queue reordering.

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
   > *Tip*: To process browser, desktop app, or external hardware line-in audio without registering the virtual driver, set **Input** to **`WASAPI Loopback / Input`** and choose any playback loopback or capture endpoint in the **`Settings`** tab.
2. Switch the top-left sidebar toggle to **`ASIO Input`**, then click **`Start External Input`** (gold button) — status changes to `Standby` (Player tabs & transport controls are greyed out while in External Input mode).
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

### Q4. Short delay when pressing Play (1–12 s on multi-million-tap filters)
This is expected behavior: Aurallis Core fills the initial buffer (default `750 ms`) plus the linear-phase FIR look-ahead delay (`~3 s` for 4M-tap, `~6–12 s` for 8M/16M-tap NUPOLS). For snappy response, use `aura-apod-minimax-Min`, `aura-dpss-gauss-long`, or `aura-analog-adaptive-transient`.

### Q5. Audio dropouts or crackles on DSD512 / 106-bit 8M–16M filters
- `Aurallis7-512-fast` is tuned for **AVX-512** CPUs (e.g., Ryzen 7000/9000). On **AVX2-only** CPUs, use **`Aurallis7-512-AVX2`**, **`SDM9`**, or **`SDM7 High Precision 512x`** for DSD512, or **`Aurallis7-256-AVX2`** for DSD256.
- Ultra-long **`aura-wta-8m/16m-106bit`** and **`aura-sinc-8m/16m-nupols`** benefit strongly from CUDA / OpenCL FP64 GPU offload; on CPU-only machines, prefer `4M` or standard `aura-*` filters, and increase **Initial Buffer (ms)** in `Settings` to `1000–1500 ms` if needed.

### Q6. When is GPU acceleration used?
GPU offload (CUDA / OpenCL `cl_khr_fp64`) accelerates ultra-long FFT FIR filters (`aura-wta-4m/8m/16m-106bit`, `aura-sinc-4m/8m/16m-nupols`, `sinc-256k..4m`, `casc-sinc-sharp-xl*`) and cross-family polyphase resampling. Shorter `aura-apod-*` / `aura-dpss-*` / `aura-analog-*` filters already run at `55x–86x` real-time on CPU alone and automatically stay on CPU to avoid PCIe overhead.

### Q7. How do I report a bug?
1. Make sure conversion is **Stopped** (this allows full DAC rate probing).
2. Click **`Diagnostics`** in the `Settings` tab (or bottom bar).
3. Attach the generated `logs\AurallisCore-diag-*.txt` file (which includes hardware probe results and recent engine logs) to a [GitHub Issue](.github/ISSUE_TEMPLATE/bug_report.md).

### Q8. How do I update or uninstall?
- **Auto-Update (Recommended)**: Open **`Settings` tab → `About, Updates & Support`** to check for new GitHub Releases, verify SHA-256 automatically, and update in place. (Manual update: exit Aurallis Core & external players, then overwrite the folder with the new ZIP; settings and library data in `%LOCALAPPDATA%\AurallisCore\` are preserved.)
- **Uninstall**: Run `powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister` in an Administrator PowerShell (if you registered the virtual driver), then delete the extracted folder.

---

## Building from Source & CLI Verification

Requires **llvm-mingw (x86_64 UCRT, Clang 17+ / C++20)** only — no `.NET` SDK or Visual Studio required.

```powershell
# Build engine, virtual ASIO driver, and native C++20 GPU desktop UI (auto-detects clang++)
powershell -ExecutionPolicy Bypass -File .\Build.ps1

# Rebuild UI only (~3-14 s)
powershell -ExecutionPolicy Bypass -File .\Build.ps1 -UiOnly

# Optional: specify clang++ path explicitly
powershell -ExecutionPolicy Bypass -File .\Build.ps1 -Compiler "C:\llvm-mingw\bin\clang++.exe"
```

### Engine Verification & Benchmarks
```powershell
# Full DSP, 106-bit WTA, Spatial, Organic, modulator & DoP self-test
.\bin\AurallisCoreEngine.exe --dsp-test

# Digital audit (DR20/DR50, NFM, ISI, overload resilience)
.\bin\AurallisCoreEngine.exe --audit

# Verify CUDA & OpenCL FP64 / 106-bit GPU FDL exact parity against CPU (max error 0)
.\bin\AurallisCoreEngine.exe --test-gpu-fdl
.\bin\AurallisCoreEngine.exe --test-gpu-fdl --gpu-device opencl

# DSD256 benchmark (Aurallis7-256-optimized)
.\bin\AurallisCoreEngine.exe --benchmark --mode dsd --rate 256 `
  --1x aura-apod-minimax-Min --modulator aurallis7-256-optimized --seconds 5
```

---

## Support Development

**Aurallis Core** is 100% free and open-source software under the GNU GPLv3 license — every filter, modulator, 106-bit pipeline, and GPU feature is unlocked for everyone.

If Aurallis Core enhances your music listening and you would like to support ongoing DSP filter research, DAC hardware compatibility testing, and future development, optional donations are gratefully accepted on **BOOTH**:

- **BOOTH (Optional Developer Support)**: https://hamu-aurallis.booth.pm/

You can also open the support page anytime from **`Settings` tab → `About, Updates & Support`** inside the app.

---

## License & Trademarks

- Distributed under the **GNU General Public License v3.0 (GPLv3)**. See [LICENSE](LICENSE) / [COPYING.txt](COPYING.txt) for the full text.
- Included Steinberg ASIO SDK headers under `vendor/asio/` are used under the GPLv3 license option.
- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH.
- **DSD** is a registered trademark of Sony Group Corporation.
