# Changelog

All notable changes to **Aurallis Core** are documented here.

## [1.0.1] — About & Support Tab, GitHub Funding

### English
- Added a dedicated **About & Support** tab inside **Settings…** displaying version (`v1.0.1`), GPLv3 license & trademark details, and direct links to GitHub and optional developer support on **BOOTH** (`https://hamu-aurallis.booth.pm/`).
- Added `.github/FUNDING.yml` and Support Development sections to `README.md` and `README.ja.md`.

### 日本語
- **「詳細設定…」** 内に **「About（バージョン・開発者支援）」** タブを追加し、バージョン表示（`v1.0.1`）・ライセンス／商標表記・GitHub および **BOOTH** 開発者支援ページ（`https://hamu-aurallis.booth.pm/`）へのリンクを掲載しました。
- GitHub の Sponsor ボタン用 `.github/FUNDING.yml` と、`README.md` / `README.ja.md` の開発者支援セクションを追加しました。

---

## [1.0.0] — Initial Public Release

### English

**Highlights**
- **Full 64-bit FP64 Audio Engine**: Bit-perfect virtual ASIO driver (`Aurallis Core`) and WASAPI loopback capture, with real-time DSD64–DSD512 (Native ASIO / DoP) and up to 705.6 / 768 kHz PCM (Native ASIO / WASAPI Exclusive) output.
- **Custom `aura-*` Filter Suite**:
  - `aura-apod-minimax-Linear/Inter/Min` (`-221.5 dB` stopband apodizing filters)
  - `aura-dpss-gauss-medium/long/xl` (0th-order Slepian DPSS linear-phase filters)
  - `aura-hires-clean-Inter/Min` (dedicated 88.2–192 kHz ultrasonic cleanup filters)
  - `aura-analog-asym-transient`, `aura-analog-nonring-gauss`, and non-LTI `aura-analog-adaptive-transient` hybrid filter
  - `aura-sinc-4m-nupols` (4.19M-tap non-uniform partitioned FFT convolution, `-252.1 dB` stopband)
- **`Aurallis7` Look-Ahead Trellis DSD Modulators**: Streaming M-algorithm (`Aurallis7-256-optimized/super/fast`, `Aurallis7-512-fast/super/isi`) with runtime AVX-512 / AVX2 dispatch, plus ultra-fast `SDM7` / `SDM5` modulators and 15th/9th/5th-order PCM multi-bit noise shapers (`shaper-15/9/5`).
- **Multi-Vendor FP64 GPU Acceleration**: Supports NVIDIA CUDA (`nvcuda.dll` + PTX) and OpenCL FP64 (`cl_khr_fp64` for AMD Radeon RDNA2+, Intel Arc B, and legacy GeForce) for NUPOLS, uniform `PartitionedFir`, and polyphase FIR, with automatic CPU fallback.
- **Windows 11 Hybrid CPU Real-Time QoS**: HighQoS process throttling override, dynamic `EfficiencyClass` P-core CPU Set selection (hybrid CPUs only), MMCSS `"Pro Audio"` thread priority, and 1.0 ms high-resolution waitable timer.
- **Luxury Dark Audiophile UI (English & Japanese)**:
  - High-DPI-safe front-panel OLED `SIGNAL PATH` display & latency-synchronized **32-band real-time FFT spectrum analyzer** with L/R peak meters
  - `0.1 dB`-step rotary FP64 digital volume dial (scroll wheel / vertical drag / double-click reset)
  - Dedicated Settings dialog with `Cancel` / `Apply` / `OK` and live **English / Japanese** language switching
  - Multi-resolution embedded app icon, pop-free cosine fade-out stop drain, and one-click diagnostic report export
- **DAC Compatibility**: Default `Lock to 44.1 kHz Family` for DSD (prevents silent DSD512 on 48 kHz-family-incompatible ESS/XMOS DACs) and thread-owned `HWND_MESSAGE` ASIO initialization.

---

### 日本語

**主な特長（v1.0.0 初回正式リリース）**
- **全段 64-bit FP64 リアルタイム DSP エンジン**：ビットパーフェクト仮想 ASIO ドライバ（`Aurallis Core`）＆WASAPI ループバック入力、DSD64〜DSD512（Native ASIO / DoP）および最大 705.6 / 768 kHz PCM（Native ASIO / WASAPI 排他）出力に対応。
- **独自 `aura-*` フィルター群**：`-221.5 dB` アポダイジング（`aura-apod-minimax-*`）、Slepian DPSS（`aura-dpss-gauss-*`）、ハイレゾ専用（`aura-hires-clean-*`）、アナログ時間軸極限 3 種（`aura-analog-asym-transient` / `nonring-gauss` / 非 LTI 過渡適応 `adaptive-transient`）、419 万タップ NUPOLS（`aura-sinc-4m-nupols`）。
- **`Aurallis7` 先読みトレリス DSD 変調器**：最大 8 パス・64 ビット先読み探索（AVX-512 / AVX2 自動切替）により可聴帯域 DR 229 dB 超を実現。軽量 `SDM7` / `SDM5` 変調器および 15 次 PCM マルチビット・ノイズシェーパー（`shaper-15`）も搭載。
- **マルチベンダー GPU FP64**：NVIDIA CUDA に加え AMD Radeon RDNA2+ / Intel Arc B 等向け OpenCL FP64（`cl_khr_fp64`）両対応（自動 CPU フォールバック付き）。
- **Windows 11 ハイブリッド CPU リアルタイム最適化**：HighQoS・P コア優先 CPU Set・MMCSS `"Pro Audio"`・1.0 ms 高精度タイマー。
- **高級ダーク UI（日本語／English 即時切替対応）**：High-DPI 完全対応 OLED `SIGNAL PATH`、実遅延同期 32 バンド FFT スペクトラムアナライザー、0.1 dB 刻みロータリー音量ダイヤル、`キャンセル / 適用 / 決定` 対応の詳細設定、停止時ポップノイズ防止フェードアウト、ワンクリック診断レポート出力を搭載。
