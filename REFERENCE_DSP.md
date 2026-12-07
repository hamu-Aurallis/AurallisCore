# Aurallis Core 1.1.0 参照 DSP・Aurallis7 トレリス変調器 技術仕様

## 1. Aurallis7 トレリス変調器（ストリーミング M-Algorithm）

従来の 1 ステップ ΔΣ 変調器と異なり、毎ビット $M = 4$ または $8$ 本の候補パスを保持しながら 48〜64 ビット先まで先読み評価し、最適な 1 ビット列を確定させる変調器です。

- **高速化アーキテクチャ**：負側の枝のみ帰還・帯域外フィルターを更新し、正側は量子化差 `2` に対する定数デルタで計算。固定長 SIMD ビトニック選抜で生き残った親状態のみを並べ替え、AVX2 / AVX-512 を実行時に自動選択します。
- **DSD256 最適化モデル（`Aurallis7-256-optimized`）**：
  - 遷移率目標 `isi_target = 0.60` に加え、過負荷時の復帰を妨げない **過負荷 ISI テーパー**（`|x| <= 0.50` は 100% 動作、`|x| > 0.50` で滑らかに 0 へ減衰）を導入。
  - パラメータ：`{order=7, peak=1.52, dither=0.035, drive=0.47, zero_band=22000, clamp=0.68, beam=8, traceback=64, oob_weight=0.65, isi_weight=3.0, state_weight=0.10, isi_target=0.60}`。
- **パイプライン並列化**：補間・先読みピーク保護と変調ワーカーを並列化し、トレリス変調器は L/R 独立ワーカーで実行します（直列モードとビット完全一致を自動テストで検証済み）。

### Aurallis7 デジタル監査実測値（44.1 kHz 系・9800X3D AVX-512）

| モジュレーター | 出力 | DR20 / DR50 | 可聴域 / 帯域外 NFM | 遷移率変動 ΔTr | 過負荷リセット | 実時間速度 |
|---|---|---:|---:|---:|---:|---:|
| **`aurallis7-256-optimized`** | **DSD256** | **229.3 / 150.2 dB** | **0.73 / 0.76 dB** | **−2.20 pp** | **0 回** | **1.84x**（AVX-512） |
| **`aurallis7-256-avx2`** | **DSD256** | **227.9 / 148.2 dB** | **1.68 / 0.15 dB** | **−3.03 pp** | **0 回** | **2.91x**（純 AVX2） |
| `aurallis7-256-super` | DSD256 | 232.9 / 153.5 dB | 1.18 / 2.49 dB | −9.88 pp | 0 回 | 1.88x |
| `aurallis7-256-fast` | DSD256 | 229.7 / 150.8 dB | 1.47 / 4.09 dB | −8.66 pp | 0〜1 回 | 2.72x |
| **`aurallis7-512-avx2`** | **DSD512** | **204.2 / 200.7 dB** | **0.46 / 0.94 dB** | −12.7 pp | **0 回**（0.68） | **1.39x**（純 AVX2） |
| **`aurallis7-512-fast`** | **DSD512** | **204.3 / 200.7 dB** | **1.02 / 0.61 dB** | −10.9 pp | **0 回**（0.60） | **1.33x**（AVX-512） |
| `aurallis7-512-super` | DSD512 | 205.2 / 201.3 dB | 0.32 / 0.17 dB | −12.5 pp | 0 回 | 0.96x（ベンチ） |
| `aurallis7-512-isi` | DSD512 | 203.6 / 199.9 dB | 0.23 / 0.23 dB | −1.66 pp | 0 回 | 0.94x（ベンチ） |

---

## 2. Aurallis 独自フィルター群（`aura-*`）

### 2.1 リファレンス・デジタルフィルター群

| フィルター ID | 設計 | 全段実測（通過域リップル / 阻止域ピーク） |
|---|---|---|
| `aura-apod-minimax-Linear` / `Inter` / `Min` | 重み付き Remez＋$10H^3-15H^4+6H^5$ シャープニング（位相係数 0 / 0.5 / 1） | `< 3.8e-9 dB` / **−221.5 dB 以下**（21.8 kHz〜） |
| `aura-dpss-gauss-medium` / `long` / `xl` | 0 次 DPSS（Slepian 窓・$NW=12, 16, 20$）線形位相 | `< 3.4e-10 dB` / **−220.6 dB 以下**（22.05 kHz〜） |
| `aura-hires-clean-Inter` / `Min` | ハイレゾ専用 Remez＋シャープニング（0–38 kHz 通過、176.4/192 kHz 阻止域 50 kHz〜） | `< 4.1e-9 dB` / **−218.8〜−221.5 dB** |
| `aura-sinc-4m-nupols` | 4,194,305 タップ Kaiser β=27 非均一分割 FFT（CUDA / OpenCL FP64 FDL 対応） | `2.6e-12 dB` / **−252.1 dB**（22.05 kHz〜） |

### 2.2 アナログ聴感主義フィルター群（阻止域 ≤ −135 dB 保証）

専用短タップ・アナログハーフバンドカスケード（24/16/12/10/8 ペア、Kaiser β=16.0、イメージ抑圧 −152.9〜−166.3 dB）と組み合わせた 3 設計です。

| フィルター ID | 設計方式 | 全段阻止域 | ステップ・オーバー / アンダーシュート |
|---|---|---:|---:|
| `aura-analog-asym-transient` | 分数次ケプストラム `α=0.75` 非対称アポダイジング | −137.7〜−144.3 dB（24 kHz〜） | 27.1% / **0.046%**（プリエコー −60.4 dB） |
| `aura-analog-nonring-gauss` | 凸 IRLS 最適化最小オーバーシュート連続時間ガウス系（完全直線位相） | −135.5〜−140.2 dB（27 kHz〜） | **5.47% / 5.47%** |
| `aura-analog-adaptive-transient` | 非 LTI ゼロ位相・ステレオ連動 2 経路（定常 `aura-dpss-gauss-long`＋過渡 `aura-analog-nonring-gauss`） | 定常 −220 dB / 過渡 −135 dB | 過渡 **5.47%**（定常 CCIF 歪み `diff = 0`） |

---

## 3. PCM マルチビット・ノイズシェーパー

32-bit / 24-bit（上位 24 bit 左詰め・下位 8 bit 厳密ゼロ）量子化、L/R 独立 SplitMix64 TPDF ディザ、SSE2 FP64 モニック誤差帰還シェーパーを実装しています。

- **24-bit @ 705.6 kHz 実測 DR20**：`tpdf` **154.18 dB** / `shaper-5` **207.09 dB** / `shaper-9` **223.68 dB** / `shaper-15` **225.71 dB**。

---

## 4. 先読みピーク保護（SafeHeadroom）

2 ms 先読み・50 ms ホールド・100 ms リリース・単調 3 次補間により、`+6 dBTP` 入力でもクリップ・リセット 0 件で回避します（AM 側帯波 `−241〜−259 dBc`）。上限未満の通常区間では OFF 時とビット完全一致（完全バイパス）です。

---

## 5. マルチベンダー GPU FP64・リアルタイム QoS・FFT スペクトラム解析

- **GPU FP64 アクセラレーション（`src/cuda_fir.cpp`, `src/opencl_kernels.hpp`）**：
  - NVIDIA CUDA Driver API（`nvcuda.dll` + PTX）および Khronos OpenCL 1.2（`OpenCL.dll` + `cl_khr_fp64`）をランタイム動的ロードで両対応。
  - NUPOLS 非均一分割 FDL・均一分割 `PartitionedFir` FDL・多相 FIR を GPU へオフロードし、CPU 参照実装と最大誤差 `0`（ビット・数値完全一致）を `--test-gpu-fdl` で自動検証します。
- **Windows 11 ハイブリッド CPU リアルタイム最適化（`src/realtime_qos.hpp`）**：
  - プロセスへ `PROCESS_POWER_THROTTLING_EXECUTION_SPEED`（HighQoS）＋`HIGH_PRIORITY_CLASS` を適用し、最小化・バックグラウンド時の EcoQoS 省電力降格を抑止。
  - `GetSystemCpuSetInformation` の `EfficiencyClass` から P コアのみを動的検出し（Intel Core Ultra 200S / 第 12〜14 世代等のハイブリッド CPU のみ；均一コアの Ryzen 等は無干渉）、`DspWorker`・`BlockWorker` へ MMCSS `"Pro Audio"` と P コア CPU Set を設定。
  - 入力ポーリングには `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` による 1.0 ms 高精度タイマーを使用。
- **ゼロアロケーション 32 バンド FFT スペクトラムアナライザー（`src/spectrum.hpp`）**：
  - `stream()` ポーリングスレッド上で 2048 点 Hann 窓 Radix-2 FFT を約 25 Hz で実行（44.1〜768 kHz 入力を自動デシメーションして 24 Hz〜20 kHz 対数 32 バンド＋ステレオ L/R ピークを算出）。ASIO コールバックや DSP ワーカーを一切ブロックしません。

---

## 6. 検証コマンド

```powershell
.\bin\AurallisCoreEngine.exe --dsp-test
.\bin\AurallisCoreEngine.exe --audit
.\bin\AurallisCoreEngine.exe --self-test
.\bin\AurallisCoreEngine.exe --test-gpu-fdl
.\bin\AurallisCoreEngine.exe --test-gpu-fdl --gpu-device opencl
.\bin\AurallisCoreEngine.exe --benchmark --mode dsd --rate 256 --1x aura-apod-minimax-Min --modulator aurallis7-256-optimized --seconds 5
.\bin\AurallisCoreEngine.exe --benchmark --mode pcm --pcm 44100 --pcm-max-rate 768000 --pcm-bits 32 --pcm-shaper shaper-15 --1x aura-analog-adaptive-transient --seconds 5
```

### 参考文献

- SciPy Remez / DPSS (`scipy.signal.remez`, `scipy.signal.windows.dpss`)
- Kaiser & Hamming, *Sharpening the Response of a Symmetric Nonrecursive Filter* (IEEE TASSP 1977)
- Wefers, *Partitioned Convolution Algorithms for Real-Time Auralization* (RWTH Aachen)
- Angus, *Tree-Based Lookahead Sigma-Delta Modulators* (AES)
