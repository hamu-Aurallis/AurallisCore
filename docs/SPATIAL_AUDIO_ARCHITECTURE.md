# Aurallis Spatial Engine — アーキテクチャ設計書（PC 版 ＆ モバイル移植対応）

- **対象バージョン**：Aurallis Core `v1.3.1` 以降
- **対象モジュール**：`src/spatial_engine.hpp`, `src/spatial_engine.cpp`（純粋 C++20・OS 非依存コア）
- **ライセンス**：GNU GPLv3
- **目的**：現行クロスフィード（BS2B / ITD）を大幅に強化し、演算力を活かした **全段 64-bit FP64 ピュアオーディオ品質の空間オーディオエンジン** を実装する。同時に、将来の機能改修（ヘッドトラッキング・個人化 SOFA 等）および **スマホ版（Android / iOS）への移植** を最小コストで行えるよう、プラットフォーム非依存なコア設計を定義する。

---

## 1. 設計理念とゴール

1. **原音忠実・無着色（Zero Coloration / Zero Comb Veil）**
   - 一般的な空間オーディオの弱点である「2スピーカー間クロストークによる `1.6 kHz` / `5.2 kHz` 帯のコムフィルタ陥没（-10 dB 級の風呂場こもり）」「ランダム位相拡散による粒状感・もや」「過大な箱型初期反射」を徹底排除する。
   - **L / C / R＋360° 仮想音場分離**（同相センター成分を `0°` 仮想センターへ独立配置）および **定電力 HRTF（全帯域で $|H_L(f)|^2 + |H_R(f)|^2 = 1.000$）** により、モノラル・センター周波数特性を `50 Hz〜18 kHz` で **`±0.25 dB` 以内（標準ルームで総変動 `0.48 dB`）** の極めてフラットな原音特性へ固定する。
2. **ビット完全バイパス（OFF 時完全無干渉）**
   - `spatial_enabled == false` またはプリセット `off` の場合、空間エンジンは完全にバイパスされ、既存パイプラインと 1 ビットも違わない出力を保証する。
   - ON/OFF およびプリセット・ノブ変更時は `PreDspProcessor` の **12 ms コサインクロスフェード** でクリックノイズを完全防止する。
3. **一般ユーザー向けの分かりやすさ＋オーディオファイル向けの深い調整**
   - 迷わず選べる **6 種の明快なプリセット**（＋OFF／カスタム）を標準搭載。
   - 同時に、スピーカー角度・部屋の響き・耳介フィット（個人化）・360° 空間展開・奥行・ミックス量・HRTF プロファイル・外部 4ch BRIR WAV 読み込みを自在に制御可能。
4. **モバイル移植性（Write Once, Run Everywhere）**
   - `spatial_engine.{hpp,cpp}` は **Windows API・ASIO・WASAPI・WinForms に一切依存しない純粋 C++20** として独立させる。
   - x86_64（AVX-512 / AVX2）と ARM64（NEON / スカラー）を同一コードベースで切り替えられる演算抽象層を持つ。

---

## 2. 信号経路と PEQ 順序最適化

ヘッドホン再生で自然な頭外定位と原音忠実性を両立させるには、**「空間オーディオ（理想の耳元特性前提）」の後に「ヘッドホン補正 PEQ（AutoEQ 等でヘッドホンの癖を打ち消す）」を配置する** のが音響工学的に正しい順序である。

```mermaid
flowchart LR
    IN["入力 PCM (44.1..192 kHz FP64)"] --> ORD{"PEQ順序設定"}
    ORD -->|"空間 → PEQ (推奨・既定)"| SP1["Aurallis Spatial Engine<br/>(Stage 1 + Stage 2)"]
    SP1 --> PEQ1["12-Band PEQ + ISO 226 Loudness"]
    PEQ1 --> CONV["WAV Convolution (任意)"]
    ORD -->|"PEQ → 空間 (互換)"| PEQ2["12-Band PEQ + ISO 226 Loudness"]
    PEQ2 --> CONV2["WAV Convolution (任意)"]
    CONV2 --> SP2["Aurallis Spatial Engine<br/>(Stage 1 + Stage 2)"]
    CONV --> POST["NOS補償 / バランス / 極性"]
    SP2 --> POST
    POST --> UP["アップサンプラー (aura-*)<br/>→ Organic Engine → Aurallis7 / PCM"]
```

- **既存クロスフィード（BS2B / ITD）との関係**：
  - `Spatial Engine` が ON の間は、二重クロストーク着色を防ぐため従来の `Crossfeed64` は自動的にバイパスされる（OFF に戻せば即座に元のクロスフィード設定へ復帰）。
  - 既存の `Crossfeed64` の設定・互換性・単体テストは 100% 維持される。

---

## 3. 2 段階ハイブリッド DSP パイプライン（L / C / R ＋ 360° 無着色アーキテクチャ）

`SpatialEngine64` は、AirPods Pro 空間オーディオ（Spatialize Stereo）やプロ用マスタリング空間プロセッサと同様に、**2 スピーカー仮想化で致命的な `1.6 kHz` コムフィルタ陥没を原理的に起こさない L / C / R ＋ 360° 分離構造** を全段 64-bit FP64 で実装する。

```mermaid
flowchart TD
    X["ステレオ入力 (L, R)"] --> DRY["群遅延整合ディレイ (Dry)"]
    X --> DEC["位相保存 LCR + Ambience 分解<br/>(単一 75%重畳 SQRT-Hann COLA STFT・クロスオーバー位相回転ゼロ・3ビン平滑・トランジェント保護)"]
    DEC -->|"Center (同相ボーカル・低音)"| CCEN["2×2 FP64 分割FFT<br/>0° 仮想センター (ITD=0・コム陥没ゼロ)"]
    DEC -->|"Front L/R (左右パン楽器)"| CFRT["2×2 FP64 分割FFT<br/>±Angle 定電力HRTF + 素数間隔スタジオ初期反射"]
    DEC -->|"Ambience (無相関空間残響)"| CSUR["2×2 FP64 分割FFT<br/>360° サラウンド (±102° 側方 + ±138°/+22° 後方上方・ランダム位相なし)"]
    CCEN --> SUM["空間加算 (Center + Front L/R + 360° Ambience)"]
    CFRT --> SUM
    CSUR --> SUM
    SUM --> MIX["Dry / Wet ブレンド (Mix 0..100%)"]
    DRY --> MIX
    MIX --> OUT["ステレオ出力 (L, R)"]
```

### 3.1 Stage 1：定電力 HRTF ＋ 素数間隔スタジオ音響（`ConstantPowerHrtfModel`）

#### A. 厳密剛体球波面回折 ＋ 定電力スペクトル固定（Zero Veil）
- Duda & Martens (1998) の剛体球波面散乱解（球ベッセル下方漸化式＋球ノイマン上方漸化式）から物理的な両耳間レベル差比 $R(f)$ と Woodworth-Schlosberg サブサンプル ITD を算出。
- すべての方向で **厳密な定電力条件** $|H_L(f)|^2 + |H_R(f)|^2 = 1.000$（`0.000 dB`）を課し、実ケプストラム最小位相 FIR＋因果 ITD として合成する。ヘッドホン装着時の実耳介との二重ノッチ着色を防止し、直接音の高域解像度を 100% 維持する。
- 3 種の参照プロファイル（`ku100` / `kemar` / `warm`）と、`Pinna Fit`（`-50..+50`、最大 `±1.0 dB` の穏やかな前方プレゼンス個人化微調整）を備える。

#### B. 素数間隔スタジオ初期反射 ＆ 高域開放エアリーテール（脱・風呂場音質）
- 矩形箱部屋の定在波コムフィルタを避けるため、非調和（素数比）配置の 8 本のスタジオ初期反射タップ（高域通過 `185 Hz` で低中域の籠もりを除去し、高域は `6.2〜11.5 kHz` と開放的に維持）を使用。
- 直接音比率（DRR）をスタジオ `~35 dB`・リスニングルーム `~25 dB`・ホール `~18 dB` に厳密管理し、解像度とアタック鮮度を犠牲にせず自然な頭外定位を形成。後期拡散テールは `Room > 35%` のみ開放的に付与（`Studio` / `Vocal` は完全リバーブレス）。
- 外部 4ch True Stereo（`LL/LR/RL/RR`）および 2ch 対称 BRIR `.wav` 読み込み＋FP64 自動リサンプリング対応。

### 3.2 Stage 2：ゼロ・クロスオーバー LCR ＋ 360° クリーン展開（`LcrAmbienceDecomposer64`）

- IIR クロスオーバーによる中域位相回転を排除するため、単一の **75% 重畳 SQRT-Hann COLA STFT**（`48 kHz` 時 `N = 512` / `hop = 128 = 2.67 ms`、ハイレゾ自動スケーリング）を採用。
- 時間平滑（18 ms）＋3 ビン三角周波数平滑＋トランジェント検出保護により、ミュージカルノイズやアタック滲みを完全排除しつつ以下の 3 成分へ分解：
  1. **同相 Center（`C = w_c · M`）**：`0°` 仮想センター（`ITD = 0`）へ送出し、ボーカル・ベース・スネアの `1.6 kHz` コム陥没を根絶。
  2. **Front L/R（`Res_L, Res_R`）**：左右にパンされた楽器を `±Angle` 定電力仮想スピーカーへ送出し、鮮明な物理 ITD/ILD 頭外定位を実現。
  3. **360° Ambience（`A_L, A_R`）**：無相関な録音空間成分を、ランダム位相ノイズバーストを一切使わない純粋な広角定電力 HRTF（`±102°` 側方＋`±138°/+22°` 後方上方・クリーンな Haas 奥行遅延）へ展開。

---

## 4. プリセット仕様・設定スキーマ

### 4.1 標準プリセット一覧

| Preset Key | 日本語名 | English Name | Angle | Room | Pinna | Ambience | Depth | Mix | HRTF | 用途・狙い |
|---|---|---|---:|---:|---:|---:|---:|---:|---|---|
| `off` | OFF（バイパス） | OFF (Bypass) | 30° | 0% | 0 | 0% | 35% | 0% | `ku100` | 完全バイパス（最上段固定） |
| `room` | リスニングルーム（標準） | Listening Room | 32° | 48% | 0 | 48% | 55% | 100% | `kemar` | 自然な頭外定位の王道リスニング |
| `immersive` | 360° イマーシブ | 360° Immersive | 38° | 38% | +6 | 88% | 58% | 100% | `kemar` | 広大な360°音場展開（AirPods Pro 空間オーディオ系チューニング） |
| `studio` | ニアフィールド・スタジオ | Nearfield Studio | 28° | 24% | 0 | 24% | 35% | 100% | `ku100` | 原音重視・無着色モニター |
| `vocal` | ボーカル・インティメイト | Intimate Vocal | 24° | 28% | +10 | 30% | 32% | 95% | `warm` | ボーカルの実在感と芯を最優先 |
| `hall` | コンサートホール | Concert Hall | 38° | 76% | 0 | 72% | 78% | 100% | `kemar` | クラシック・ジャズの豊かな響き |
| `custom` | カスタム / 外部BRIR | Custom / BRIR | 任意 | 任意 | 任意 | 任意 | 任意 | 任意 | 任意 | 手動微調整・外部 4ch BRIR WAV |

### 4.2 設定パラメータスキーマ（`predsp.cfg` / `dsp_presets.xml` 共通）

| キー (`predsp.cfg`) | XML プロパティ (`PreDspSettings`) | 型・範囲 | 既定値 | 説明 |
|---|---|---|---|---|
| `spatial_enabled` | `SpatialEnabled` | `bool` | `false` | 空間エンジン有効化（OFF 時は完全バイパス） |
| `spatial_preset` | `SpatialPreset` | `string` | `"room"` | `off`, `studio`, `room`, `vocal`, `hall`, `immersive`, `custom` |
| `spatial_hrtf` | `SpatialHrtf` | `string` | `"kemar"` | `ku100`, `kemar`, `warm`, `external` |
| `spatial_brir_path` | `SpatialBrirPath` | `string` (UTF-8) | `""` | 外部 4ch / 2ch BRIR `.wav` パス |
| `spatial_angle_deg` | `SpatialAngleDeg` | `double` (`15..55`) | `30.0` | 仮想スピーカー方位角（片側 ±deg） |
| `spatial_room` | `SpatialRoom` | `double` (`0..100`) | `42.0` | 部屋の初期反射・響きの量 (%) |
| `spatial_pinna_fit` | `SpatialPinnaFit` | `double` (`-50..+50`) | `0.0` | 耳介ノッチ個人化シフト |
| `spatial_ambience` | `SpatialAmbience` | `double` (`0..100`) | `32.0` | Stage 2 Direct/Ambience 360° 展開量 (%) |
| `spatial_depth` | `SpatialDepth` | `double` (`0..100`) | `50.0` | 仮想スピーカー距離・前方押出し (%) |
| `spatial_mix` | `SpatialMix` | `double` (`0..100`) | `100.0` | Dry/Wet 空間ブレンド (%) |
| `spatial_before_peq` | `SpatialBeforePeq` | `bool` | `true` | `true`: 空間→PEQ（推奨）、`false`: PEQ→空間 |

---

## 5. モバイル版（Android / iOS）移植・将来改修ガイド

### 5.1 移植しやすいファイル境界
スマホ版へ移植する際は、以下の **2 ファイルのみ** をそのまま CMake / Xcode プロジェクトへ持ち込めば DSP コアが動作する設計とする：
- `src/spatial_engine.hpp`（依存：C++20 標準ライブラリのみ）
- `src/spatial_engine.cpp`（依存：`spatial_engine.hpp`＋標準ライブラリのみ。FFT および複素積和を内蔵・SIMD 抽象化）

> **重要**：`spatial_engine.{hpp,cpp}` からは `windows.h`, `dsp.hpp` の上位クラス、`fft_fir.hpp` への強制依存を切り離し、**独立コンパイル可能** に保つ（PC 版 `pre_dsp.hpp` 側で薄いラッパーとして呼び出す）。

### 5.2 言語ブリッジ用 API 設計
`SpatialEngine64` は C++ ネイティブ呼び出しに加えて、Android JNI（Kotlin/Java）および iOS Objective-C++ / Swift からゼロコピーで呼び出せるインターリーブ処理メソッドを提供する：
- `void process_interleaved(double* lr, size_t frames)`（FP64 オーディオエンジン向け）
- `void process_interleaved_f32(float* lr, size_t frames)`（Android Oboe / iOS AVAudioEngine の float32 コールバック向け。内部演算は FP64 のまま高音質を維持）

### 5.3 モバイル向け計算量・省電力プロファイル（将来拡張ポイント）
`SpatialConfig` に将来の拡張用として `quality_tier`（`reference` = PC フル仕様 / `mobile` = BRIR 長 0.25 s 制限・高効率モード）を追加しやすい構造にしている：
- **PC 版（既定）**：全段 FP64、BRIR 最大 0.65 s（外部 WAV は最大 4.0 s）、マルチ解像度 STFT 75% 重畳。
- **Android / iOS 移植時**：
  - ARM64 NEON の `vfmaq_f64`（2 レーン FP64 FMA）を `spatial_accumulate_complex` に 10 行追加するだけで、モバイル SoC でもバッテリー消費を抑えつつ完全 FP64 リアルタイム動作可能。
  - `process_interleaved_f32` はヒープ確保ゼロ（`noexcept`・事前確保済みリングバッファのみ使用）のため、Android Oboe / CoreAudio のリアルタイムスレッド制約（ロックフリー・アロケーションフリー）をそのまま満たす。

### 5.4 将来の機能拡張フック
- **ヘッドトラッキング（動的バイノーラル）**：`SpatialConfig` へ `head_yaw_deg`, `head_pitch_deg`, `head_roll_deg` を追加し、球面調和展開（SH-HRTF）または角度補間 2×2 BRIR スワップ（クロスフェード済み）へ差し替えるだけで、OSC / OpenTrack / AirPods・IMU センサー連携へ発展可能。
- **SOFA 直接読み込み**：外部 BRIR ローダー層に軽量 SOFA（HDF5 / netCDF4 サブセット）パーサーを追加すれば、個人測定 HRTF の直接インポートが可能。

---

## 6. 品質検証・自動テスト基準（`--dsp-test` 組み込み）

PC 版ビルドおよび将来の改修・モバイル移植時の回帰防止のため、以下の客観指標をすべて自動テストで検証する：

1. **ビット完全バイパス**：`spatial_enabled = false` または `preset = off` 時に `bypass() == true`、入力と 0 ビット差分。
2. **2×2 分割畳み込みの厳密性**：任意の 4 経路インパルス応答（`LL, LR, RL, RR`）に対し、直接畳み込みとの最大誤差 `< 1e-13`。
3. **DF-EQ 平坦性＆音量正規化**：ピンクノイズ／広帯域ステレオ信号を通過させた際の出力 RMS が全プリセットで基準値 `±1.5 dB` 以内、かつ NaN/Inf・過大クリップなし。
4. **物理的 ITD / ILD 方向キュー検証**：左チャンネルのみのインパルス入力に対し、左耳が先行到着し、右耳は設定スピーカー角度に応じた物理 ITD（30° で約 `200〜300 µs`）だけ遅れて到着し、高域ヘッドシャドウ減衰が存在すること。
5. **Stage 2 Direct / Ambience 分離＆エネルギー保存**：
   - 完全モノラル正弦波は Ambience 漏れが極小で、正面定位と音色透明性を維持すること。
   - 無相関ステレオ信号（アンビエンス成分）は 360° バイノーラルサラウンド側へ展開され、総エネルギーが破綻しないこと。
6. **PEQ 順序切替検証**：`spatial_before_peq = true` と `false` が正しく切り替わり、非対称処理で期待通りの差異を生むこと。
7. **リアルタイム性能**：44.1 kHz / 48 kHz 入力で `100×` 以上の高速処理（1 コア負荷 `< 2%`、DSD512 再生速度へ影響ゼロ）。
