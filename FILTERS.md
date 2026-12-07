# Aurallis Core 汎用フィルターと 1 ループ変調器の仕様

Aurallis Core 独自の `aura-*` フィルターと `Aurallis7-*` トレリス変調器の技術仕様は [REFERENCE_DSP.md](REFERENCE_DSP.md)、全機能の分かりやすいガイドは [FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md) を参照してください。

---

## PCM 補間フィルター（`casc-sinc-*` / `sinc-*`）

係数生成・位相処理・多相カスケード・FFT 分割畳み込みはすべて Aurallis Core の独自 FP64 設計です。

| 系列 | 実装 |
|---|---|
| `casc-sinc-Linear` / `Min`、`short`、`long` | ガウスまたは Kaiser 窓。`Linear` は対称線形位相、`Inter` と `Min` は実ケプストラムから位相を生成します。 |
| `casc-sinc-sharp` / `short` / `medium` / `long` | Kaiser 窓、16 倍中間段。ナイキストに達する前に遷移を終えるようカットオフを配置（片側長 640 / 192 / 448 / 1024 入力サンプル）。 |
| `casc-sinc-sharp-xl` / `xl-apod` | 262,145 タップの FFT 分割畳み込み。`xl-apod` は低めのカットオフで帯域端を早めに抑えるアポダイジング設計。 |
| `casc-sinc-sharp-hires-Linear` / `Inter` / `Min` | 片側 448 入力サンプルの Kaiser 窓。88.2 kHz 以上の入力では元ナイキスト手前に遷移帯域を置きます。 |
| `casc-sinc-gauss-short` / `medium` / `long` / `xl` / `xl-apod` | ガウス窓（片側長 160 / 320 / 640 / 2304 入力サンプル）。 |
| `casc-sinc-gauss-hires-Linear` / `Inter` / `Min` | 片側 320 入力サンプルのガウス窓。ハイレゾ向け帯域制限＋位相選択。 |
| `casc-sinc-hb-*`、`gauss-halfband*`、`steep-*`、`*-2s` | ハーフバンド型はナイキスト付近で −6 dB の緩やかな遷移、`steep` は強い阻止帯域減衰、`-2s` は独立 2 段カスケード構成です。 |
| `sinc-64k` / `256k` / `256k-deep` / `1m` / `2m` / `4m` | 対称 Kaiser 窓の長大 Sinc を分割 FFT（FP64）で実行。実係数は 65,537 / 262,145 / 1,048,577 / 2,097,121 / 4,194,305 タップ。`256k-deep` は強い減衰（β=21）を選択。 |

### 長大 FFT Sinc の実装と遅延

内部の整数倍グリッドは入力に応じて 512〜768 kHz です。Kaiser 窓付き理想 Sinc に DC ゲイン補正を適用し、65,536 サンプル単位・131,072 点 FFT のオーバーラップ加算で全係数を畳み込みます。`sinc-4m`（4,194,305 タップ）の先読みは 44.1 kHz 入力で **2.972 秒**、48 kHz 入力で **2.731 秒** です。

### 初段デジタル FIR 測定結果（FP64 FFT）

| プリセット・入力 | 通過帯域の最大偏差 | 阻止帯域の最大値 | −6 dB 点 |
|---|---:|---:|---:|
| `casc-sinc-sharp`、44.1 kHz | 0.000001 dB 未満（0–20 kHz） | −181 dB（22.05 kHz〜） | 21,819 Hz |
| `casc-sinc-sharp-long`、44.1 kHz | 0.000001 dB 未満（0–20 kHz） | −199 dB（22.05 kHz〜） | 21,891 Hz |
| `casc-sinc-sharp-hires-Linear`、192 kHz | 0.000001 dB 未満（0–75 kHz） | −215 dB（96 kHz〜） | 86,716 Hz |
| `casc-sinc-sharp-hires-Inter`、192 kHz | 0.00012 dB（0–75 kHz） | −184 dB（96 kHz〜） | 86,716 Hz |
| `casc-sinc-sharp-hires-Min`、192 kHz | 0.00048 dB（0–75 kHz） | −214 dB（96 kHz〜） | 86,716 Hz |
| `sinc-2m`、44.1 kHz | 0.000001 dB 未満（0–20 kHz） | −152 dB（22.05 kHz〜） | 22,047.0 Hz |
| **`sinc-4m`、44.1 kHz** | **0.000001 dB 未満（0–20 kHz）** | **−203 dB（22.05 kHz〜）** | **22,047.9 Hz** |

---

## 1 ループ ΔΣ 変調器（`sdm7-*` / `sdm5-*`）

| 設定 | 実装 |
|---|---|
| `SDM7 Classic (Low Load)` (`sdm7-classic`) | 軽量・互換用の標準 7 次 NTF。 |
| `SDM7` 系列 (`sdm7-*`) | 独自の 7 次誤差帰還型（Standard / Wide-16k / Wide-20k / Ultra-Light / Light / Balanced / High Precision）。 |
| `SDM5` 系列 (`sdm5-*`) | 独自の 5 次誤差帰還型。同じ設計指針から選択可能。 |
| `512x` 系列 (`*-512`) | DSD512 専用。34 / 42 / 56 / 70 kHz の設計帯域に零点を分散し、高レート帯域外特性を最適化。 |

全方式が 2 値量子化器とモニック誤差帰還＋L/R 独立 SplitMix64 TPDF ディザーを使用します。

| DSD256 実測 | 無音 vs −3 dBFS（200 Hz〜20 kHz 変動） | 無音 vs DC 10⁻⁴（50〜500 kHz 変動） | 20 Hz〜20 kHz 最小 DR |
|---|---:|---:|---:|
| `SDM7 Balanced` (`sdm7-balanced`) | 1.57 dB | 1.96 dB | 216.5 dB |
| `SDM7 High Precision` (`sdm7-precision`) | 1.54 dB | 1.43 dB | 223.9 dB |

### 参考学術資料

- Richard Schreier, *An empirical study of high-order single-bit delta-sigma modulators* (IEEE TCAS-I)
- Lipshitz & Vanderkooy, *Why 1-Bit Sigma-Delta Conversion is Unsuitable for High-Quality Applications* (AES)
- NVIDIA CUDA Driver API Documentation
- Khronos OpenCL 1.2 Specification (`cl_khr_fp64`)
