# Changelog

All notable changes to **Aurallis Core** are documented here.

## [1.1.0] — Live Controls, ADI-2-Style 64-Bit PEQ/DSP, Real-Time Speed Meter, Aurallis7-AVX2 & Self-Updater

### English
- **Real-Time Live Volume & Mute**: Adjust the FP64 rotary volume dial (`0.1 dB` steps) and toggle Mute (button, middle-click, or `M` key) smoothly during playback via a 15 ms half-cosine ramp without FIR look-ahead delay penalty while preserving `SafeHeadroom` protection.
- **Seamless Filter / Modulator Hot-Swap**: Switch `1x Filter`, `Nx Filter`, `DSD Modulator`, and `PCM Noise Shaper` live while playing with pop-free fade transitions and without closing your hardware ASIO DAC.
- **Real-Time Conversion Speed Readout**: Displays live real-time throughput (e.g., `SPEED 2.91x`) in a compact OLED pill on the right side of the `SIGNAL PATH` header while playing, with color-coded headroom status (`Emerald` / `Gold` / `Amber`).
- **Integrated 3-View Navigation Tab Bar (`Settings` · `PEQ / DSP` · `HOME`)**:
  - Smartphone-style bottom navigation bar with custom vector icons switches the full main window between **HOME**, **PEQ / DSP**, and **Settings** (with **Settings** / **About** sub-tabs and instant auto-save — no modal dialog or OK/Cancel buttons required).
- **ADI-2-Style 64-Bit FP64 Pre-DSP Workspace (`PEQ / DSP`)**:
  - **Interactive 12-Band Parametric EQ (10 Preset Slots)**: Live frequency response curve (`20 Hz–20 kHz`, `±10 dB` grid) with rotary Gain/Freq/Q dials, per-band filter type toggles, Auto-Preamp, renameable presets, and Equalizer APO / AutoEQ (`.txt`) & XML import/export with 12 ms live crossfade.
  - **64-Bit Partitioned FFT Convolution**: Load mono/stereo `.wav` room or headphone impulse responses (16/24/32-bit PCM & 32/64-bit IEEE float) with automatic FP64 sample-rate matching.
  - **10-Step Headphone Crossfeed (`0..10`, `5 = BS2B Standard`, default `0`), L/R Balance & Polarity Invert**: Exact complementary 64-bit Bauer/BS2B crossfeed (zero mono coloration) spanning subtle (`9.5 dB` ILD) through BS2B standard (`5`: `700 Hz / 4.5 dB`) up to strong speaker-like crossfeed (`10`: `1300 Hz / 1.0 dB`), plus `-6.0..+6.0 dB` attenuation-only balance and `180°` absolute phase inversion.
- **`Aurallis7-256-AVX2` & `Aurallis7-512-AVX2` Hybrid Modulators**: Combines FP64 7th-order integrators + FP32 8-wide AVX2 cost/selection, adaptive beam width (`M = 4 ↔ 8`), and Radix-4 2-bit look-ahead to deliver **2.91x real-time DSD256** (`227.9 dB` DR20, `0.15 dB` OOB NFM) and **1.39x real-time DSD512** (`204.2 dB` DR20, `0.46 dB` audible NFM) using pure AVX2 instructions with 0 overload resets.
- **System Tray & Windows Startup**: Optional minimize/close to system tray with quick context menu (`Show/Hide`, `Start/Stop`, `Mute`, `Exit`), single-instance window restore, and Windows startup toggle (`--minimized`).
- **Automatic DAC Reconnection & Sleep/Resume Recovery**: Gracefully releases ASIO before Windows sleep, enters `Reconnecting` on USB DAC power-off/reset, and automatically resumes when the DAC returns.
- **Serverless GitHub Releases Auto-Updater**: Check for updates, verify SHA-256 checksums, download, and self-update directly from **Settings → About** with zero external servers.

### 日本語
- **再生中リアルタイム音量調整 ＆ ミュート**：再生を止めずに `0.1 dB` 刻みの FP64 ボリューム操作とミュート切替（ボタン／中クリック／`M` キー）に対応。FIR 後段での 15 ms コサイン補間により 4.19M タップ使用時も低遅延で反応し、`SafeHeadroom` 保護を維持します。
- **フィルター／モジュレーターのライブ・ホットスワップ**：ハードウェア ASIO を閉じずに再生中のまま `1x フィルター` / `Nx フィルター` / `DSDモジュレーター` / `PCMシェーパー` をポップノイズなしで即時切替できます。
- **変換速度のリアルタイム表示**：再生中のみ `SIGNAL PATH` ヘッダー右側へ現在の実時間変換速度（例：`変換速度 2.91x`）をスッキリ表示。余裕度に応じてエメラルド／ゴールド／アンバーで視認性を確保します。
- **3 画面統合ナビゲーション・タブバー（`詳細設定`・`PEQ / DSP`・`HOME`）**：
  - 下部タブバーからメインウィンドウ全体をシームレスに切替可能。詳細設定もメイン画面へ統合し、上部の「設定／About」サブタブと即時自動保存により決定・キャンセルボタン不要の軽快な操作性を実現しました。
- **ADI-2 スタイル 64-bit FP64 Pre-DSP 画面（`PEQ / DSP`）**：
  - **12 バンド パラメトリック EQ（10 プリセット枠）**：リアルタイム周波数特性グラフ（`20 Hz〜20 kHz`・`±10 dB` 表示）、ロータリーダイヤル操作（Gain / Freq / Q）、バンド別フィルター種別選択、自動プリアンプ計算、名称変更、Equalizer APO / AutoEQ（`.txt`）＆ XML の読込／書出に対応（12 ms ライブクロスフェード）。
  - **64-bit 分割 FFT コンボリューション**：モノラル／ステレオ `.wav` インパルス応答（16/24/32-bit PCM・32/64-bit Float）を読み込み、入力サンプルレートへ自動 FP64 リサンプリングして畳み込みます。
  - **10 段階クロスフィード（`0〜10`、`5 = BS2B 標準`、初期値 `0`）・L/R バランス・極性反転（180°）**：モノラル無着色の相補型 64-bit BS2B クロスフィードを微細（`1`: `9.5 dB`）→ BS2B 標準（`5`: `700 Hz / 4.5 dB`）→ 濃厚なスピーカー的融合（`10`: `1300 Hz / 1.0 dB`）まで 10 段階で細かく調整可能。`-6.0〜+6.0 dB` 減衰型バランス、絶対位相 180° 反転も搭載。
- **純 AVX2 ハイブリッド変調器 `Aurallis7-256-AVX2` / `Aurallis7-512-AVX2`**：7 次 FP64 積分器＋FP32 8 レーン AVX2 コスト選抜、動的ビーム幅（`M = 4 ↔ 8`）、Radix-4（2 ビット同時評価）を統合し、AVX-512 非搭載 CPU でも **DSD256 2.91x**（DR20 `227.9 dB`・OOB NFM `0.15 dB`）・**DSD512 1.39x**（DR20 `204.2 dB`・可聴域 NFM `0.46 dB`）・過負荷リセット 0 回を実現。
- **システムトレイ常駐 ＆ Windows 自動起動**：最小化／閉じるでタスクトレイ格納、右クリックメニューからの開始／停止／ミュート操作、二重起動時のウィンドウ復帰、Windows スタートアップ登録に対応。
- **USB DAC 切断・スリープ復帰時の自動再接続**：Windows スリープ前に ASIO ハンドルを安全解放し、DAC 電源断・リセット時は `再接続待機` 状態で自動復帰します。
- **GitHub Releases 自動アップデート機能**：自前サーバー不要で「詳細設定 → About」から最新版確認・SHA-256 検証・自動更新＆再起動まで完結できます。

---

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
