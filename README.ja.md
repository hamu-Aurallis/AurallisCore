# Aurallis Core

**[English (README.md)](README.md)** | **日本語**

[![Version](https://img.shields.io/badge/release-v2.1.1-d4b06c?style=flat-square)](CHANGELOG.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1b2434?style=flat-square)](#動作要件)
[![UI](https://img.shields.io/badge/UI-Native%20C%2B%2B20%20GPU-60a5fa?style=flat-square)](#aurallis-core-が追求した技術とこだわり)
[![Precision](https://img.shields.io/badge/DSP-64--bit%20FP64%20%2F%20106--bit%20DD-7ab2f5?style=flat-square)](#aurallis-core-が追求した技術とこだわり)
[![License](https://img.shields.io/badge/license-GPLv3-34d399?style=flat-square)](LICENSE)
[![BOOTHで支援](https://img.shields.io/badge/support-BOOTH-fc4d50?style=flat-square)](https://hamu-aurallis.booth.pm/)

**完全ネイティブ C++20 GPU UI × 全段 106-bit Double-Double / 64-bit FP64 演算 × 最大 1,677 万タップ FIR × 同期歌詞＆0 サンプルギャップレス内蔵プレーヤー。PC の圧倒的な演算力で、DAC の限界を引き出すリアルタイム DSP エンジン。**

**Aurallis Core** は、内蔵のダイレクト音楽プレーヤー（**`Aurallis Core Player` / `PLAYER` タブ**）でローカル音源を直接再生したり、Qobuz・foobar2000・Roon などの外部プレーヤーから仮想 ASIO ドライバ／WASAPI ループバック・録音入力経由でステレオ PCM をビットパーフェクトに受け取り、全段 **64-bit FP64 / 106-bit Double-Double** の **Pre-DSP（デクランプ 12 バンド PEQ・Aurallis Spatial Engine v2 360° 空間オーディオ・Aurallis Organic Engine 出力段アナログモデリング・ISO 226 ラウドネス・ITU-R BS.1770-4 ラウドネス正規化・WAV コンボリューション・BS2B / ITD クロスフィード・NOS 補償）**、**最高品位 1 ビット DSD 変換（最大 DSD512）** または **最大 705.6 / 768 kHz 高精細 PCM アップサンプリング** を行って USB DAC へ送り出す、Windows 向けオープンソース（GPLv3）のリアルタイム・オーディオ処理ソフトです。

---

## スクリーンショット（v2.1.0 ネイティブ C++20 GPU UI）

### HOME —「かんたん」モード ＆「高度」モード（106-bit FULL・GPU 演算・32 バンドスペアナ・Organic Engine）
![Aurallis Core — HOME（かんたんモード：負荷×音の傾向プリセット・簡易 Organic Engine・32バンドスペアナ）](docs/images/aurallis-home-easy.jpg)

![Aurallis Core — HOME（高度モード：1x/Nxフィルター・モジュレーター・Organic Engine フルデッキ・106-bitデジタルボリューム）](docs/images/aurallis-home-advanced.jpg)

### PEQ / DSP — 360° 空間オーディオ（HRTF / 外部 BRIR）・12 バンド PEQ・クロスフィード・ISO 226・64-bit コンボリューション
![Aurallis Core — PEQ / DSP（空間オーディオ 360°・12バンドPEQ・ITDクロスフィード・ISO 226ラウドネス・64-bitコンボリューション）](docs/images/aurallis-peq-dsp.jpg)

### Aurallis Core Player — ライブラリ・全画面 Now Playing（同期歌詞・OLED スペアナ・ドラッグ並び替えキュー）
![Aurallis Core — PLAYER（内蔵ダイレクト 106-bit / FP64 音楽プレーヤー・32バンドスペアナ）](docs/images/aurallis-player.jpg)

![Aurallis Core — 全画面 Now Playing（50:50 中央分割・ジャケットブラー背景・LRCLIB 同期歌詞）](docs/images/aurallis-now-playing-lyrics.jpg)

![Aurallis Core — 全画面 Now Playing（32バンド OLED スペアナ展開・ドラッグ並び替え対応再生リスト）](docs/images/aurallis-now-playing-queue.jpg)

### ライトモード（Airy Sky）＆ 詳細設定（List-Detail 構成・v2.1.0）
![Aurallis Core — HOME（Airy Sky ライトモード・ライブ32バンドスペアナ）](docs/images/aurallis-home-light.jpg)

![Aurallis Core — 詳細設定（カテゴリレール＋グループ行構成）](docs/images/aurallis-settings.jpg)

---

## Aurallis Core が追求した技術とこだわり

市販 DAC のチップ内部に実装できるデジタルフィルターや ΔΣ 変調器は、電力・発熱・回路面積という厳しい物理制約の中にあります。Aurallis Core は、その処理を現代のマルチコア CPU（AVX2 / AVX-512）と FP64 対応 GPU へ解放し、DAC に **「純粋な D/A 変換だけに専念してもらう」** ために設計されました。

- **依存ゼロの完全ネイティブ C++20 GPU 支援 UI（`Direct3D 11` + `Direct2D 1.1` + `DirectWrite` + `DirectComposition`）**：
  - 従来の WinForms（.NET）を完全に廃止し、領域別 GPU オフスクリーンキャッシュ＋部分ダーティ矩形更新（`Present1`）を備えた純ネイティブ C++20 UI へ全面刷新。4K・150% DPI でも定常描画 **0.3〜0.5 ms** の滑らかさを実現しています。
  - **ダークモード ＆ Airy Sky ライトモード** の即時切替、**60 / 75 / 90 / 120 / 144 fps** VSync 同期フレームレート切替、日英即時切替、最大 23.8 秒の超長尺フィルター遅延にも完全追従する **DAC ハードウェア消費クロック直結 32 バンド FFT スペアナ（標準 20 kHz / 広帯域 50 kHz 切替対応・50 kHz 時は 20 kHz を左から 2/3 に配置して超高帯域を広々表示）**、サイドバー上部へ統合した **Player / 外部入力（ASIO 入力）切替＆ステータスカード**（再生中ロック・外部入力時は Player 系 UI をグレーアウト）、CNG SHA-256 検証付き GitHub Releases 自動アップデートを搭載。
- **全段 106-bit Double-Double（`DD106`）＆ 64-bit FP64 パイプライン**：
  - 詳細設定から **`64-bit FP64` / `106-bit Double-Double`** Pre-DSP を再生中も 12 ms クロスフェードでライブ切替可能。**`aura-wta-4m-106bit` / `aura-wta-8m-106bit` / `aura-wta-16m-106bit`**（最大 **1,677 万タップ**・イメージ抑圧 **`-260 dB`**・CUDA PTX / OpenCL 106-bit FDL GPU オフロード・後段 `DoubleRate::run_dd` まで 53-bit 丸めゼロ）と組み合わせることで、入力から変調器直前まで切れ目のない **`106-bit FULL`** 直結処理を実現します。
  - **8M / 16M タップ NUPOLS Sinc**（`aura-sinc-8m-nupols` / `aura-sinc-16m-nupols`）、通過域リップル `10⁻⁹ dB` 未満・阻止域 **`-220 dB`** 級の独自 `aura-*` フィルター群、ゼロ位相 HPSS 調波保護で過渡時の高域ポンピングを `0.00157 dB` まで抑えた非 LTI ハイブリッド **`aura-analog-adaptive-transient`** も収録。
- **初心者にも分かりやすい「かんたん / 高度」切替 ＆ アプリ内ガイド**：
  - `サウンドコントロール` 上部で **「かんたん」／「高度」** をワンクリック切替。「かんたん」時は出力フォーマット＋**システム負荷（低・中・高）× 音の傾向プリセット（4 種）** を選ぶだけで最適なフィルター＆モジュレーターが自動適用され、Organic Engine もアンプタイプ（`300B 真空管アンプ風` / `KT88 パワー真空管アンプ風` / `純A級半導体アンプ風`）と強度のみの簡潔な操作になります。
  - HOME 各所・選択中フィルター／モジュレーターに **`ⓘ` インフォボタン**、選択ドロップダウン右側に **ひとこと説明**、詳細設定上部に 4 タブ構成の **「使い方ガイド」**（使い方ガイド／用語説明／フィルター説明／モジュレーター説明）を内蔵しています。
- **内蔵ダイレクト音楽プレーヤー（`Aurallis Core Player` / `PLAYER` タブ）大幅強化**：
  - 仮想ドライバを経由せず **FLAC**（独自ネイティブ `dr_flac` によるビット完全 FP64 展開）、**DSF ＆ DFF（DSDIFF）**（`-220 dB` 級 Byte-LUT SIMD `DsdDecimator64`・緑色 `DSD` バッジ）、**WAV**（PCM・32/64-bit float）、**AIFF/AIFC**、**MP3**、**M4A (ALAC/AAC)**、**WMA**、**OGG** をそのまま 106-bit / FP64 パイプラインへ直結再生。
  - **真の 0 サンプル・ギャップレス再生**、**永続メタデータキャッシュ**（`library_cache.bin` による起動時・フォルダ切替時の即時復元＋差分高速スキャン）、**展開式ライブラリ検索バー**（`Ctrl+F`・クリックで下方展開し曲名／アーティスト／アルバム／フォルダ絞り込み＋全フォルダ横断検索＋日本語 IME 対応）、外部 `.cue` ＆ FLAC 埋め込み `CUESHEET` 区間再生（分割 FLAC 誤展開防止ガード付き）、**全画面 Now Playing**（50:50 中央分割・ジャケットブラー背景・**32 バンド OLED スペアナ** ＆ **デュアル・アナログ VU メーター** 切替搭載［IEC 300ms 減衰バリスティクス・テーマ連動／オブシディアン黒／温白色クラシック文字盤を詳細設定から選択可］・ドラッグ＆ドロップ再生リスト編集）、**同期歌詞エンジン**（`.lrc` → 埋め込み → LRCLIB 自動取得・TV サイズ除外・曲終わりの最終行までジャケット中央へ完全整列・詳細設定から文字サイズ変更可・行クリックシーク）、**お気に入り（`♥`）**・プレイリスト（M3U/M3U8）・ジャケット拡大縮小・`????` 破損タグ自動修復を搭載。
- **次世代 DSD モジュレーター ＆ PCM マルチビット・ノイズシェーパー**：
  - **先読みビーム探索トレリス変調器 `Aurallis7`**：最大 8 候補を並列追跡し 48〜64 ビット先を見通して最適化（DR20 **229 dB 超**・NFM 1 dB 未満・過負荷リセット 0 回）。純 AVX2 ハイブリッド版 **`Aurallis7-256/512-AVX2`**、2 次 Volterra ISI ＆ SCF OOB 最適化を施した **`Aurallis7-256/512-AKM*`**、100% パリティ整合マルチコア高速化（`4 / 6 / 8` スレッド）に対応。
  - **9 次 NTF 変調器 `SDM9`**（`sdm9-balanced`：DSD256 DR20 **`246.93 dB`**、`sdm9-precision-512`）および軽量 `SDM7` / `SDM5` を搭載。
  - **最大 768 kHz PCM 用シェーパー**：M=4 先読み＆高域 OOB `-6.04 dB` 低減の **`shaper-aurallis`**、NOS R-2R DAC 向けにゼロクロス遷移率を 47% 削減した **`shaper-r2r`**、24-bit / 705.6 kHz で **225.7 dB DR20** の 15 次 **`shaper-15`** を収録。
- **Aurallis Organic Engine・Spatial Engine v2・全段 64-bit / 106-bit Pre-DSP**：
  - **Aurallis Organic Engine**：4 段 $C^\infty$ 出力段アナログモデリング（`aura-tube-warm` / `aura-tube-rich` / `aura-classa-pure`）。`44.1〜96 kHz` PCM 出力時も内部 4×/8× 直線位相 OS（`> 210 dB`）で全レート動作、強度 3 段階（`標準` / `強` / `超強`）、`質感 ON / フラット` 切替、ライブ ON/OFF 時の約 70 ms クリックレス無音リレーディップを搭載。
  - **Aurallis Spatial Engine v2**：無着色 FP64 LCR＋360° 空間オーディオ（プリセット 6 種＋外部 BRIR 読込・リアルタイム音場図・6 ロータリーノブ）。
  - **Pre-DSP 一式**：`44.1 / 48 kHz` 高域クランピングを解消した **デクランプ 12 バンド PEQ**（Equalizer APO / AutoEQ `.txt` ＆ XML 対応・数値ダブルクリック直接入力）、HOME 統合 **ITU-R BS.1770-4 ラウドネス正規化**（曲ごと／常時・横向き `-23〜-10 LUFS` シークバー）、ボリューム連動 **ISO 226 ダイナミック・ラウドネス**、64-bit WAV コンボリューション、10 段階 **BS2B / ITD 付き高度クロスフィード**、**NOS 補償**、L/R バランス、180° 極性反転。
- **Windows / Android 共通 DSP コア完全統一 ＆ マルチベンダー GPU・Windows 11 QoS**：
  - Android 版（Aurallis Core for Android）と **バイト単位で完全同一の共通 DSP コア（`Aurallis Core DSP`）** を共有。
  - **NVIDIA CUDA** および **OpenCL FP64（`cl_khr_fp64`）**（AMD Radeon RDNA2+ / Intel Arc B 等）に対応し、非対応環境は自動で CPU 処理へフォールバック。Intel ハイブリッド CPU では自動で HighQoS＋P コア優先＋MMCSS `"Pro Audio"` 制御が有効になります。

### 収録ドキュメント

| ファイル | 内容 |
|---|---|
| **[FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md)** | 全フィルター・Aurallis7／SDM 変調器・PCM シェーパーの設計思想・音の傾向・おすすめ早見表（日本語） |
| **[FILTER_AND_MODULATOR_GUIDE.en.md](FILTER_AND_MODULATOR_GUIDE.en.md)** | 全フィルター・モジュレーター・PCM シェーパー完全ガイド（English） |
| **[REFERENCE_DSP.md](REFERENCE_DSP.md)** | 独自 `aura-*` フィルター・`Aurallis7` トレリス変調器・GPU／QoS 設計の技術仕様と実測監査データ |
| **[FILTERS.md](FILTERS.md)** | 汎用多相 Sinc（`casc-sinc-*`）・長大 FFT Sinc（`sinc-64k〜16m`）・1 ループ ΔΣ 変調器の仕様 |
| **[README.txt](README.txt)** | メモ帳でもすぐ読める簡易導入・操作ガイド |
| **[CHANGELOG.md](CHANGELOG.md)** | リリース履歴・v2.1.1 全変更内容 |

### ファイル構成

- `AurallisCore.exe`：ネイティブ C++20 GPU メイン操作画面（ダーク／ライト・日本語／English 切替対応）
- `bin\AurallisCoreEngine.exe`：リアルタイム 64-bit / 106-bit DSP・変調・出力エンジン本体
- `bin\AurallisCoreDriver.dll`：ビットパーフェクト取り込み用の仮想 ASIO ドライバー（`Aurallis Core`）
- `bin\polyphase.ptx` / `bin\nupols_fdl.ptx` / `bin\nupols_fdl_dd.ptx`：NVIDIA CUDA FP64 ＆ 106-bit Double-Double カーネル
- `Register-Driver.ps1`：仮想 ASIO ドライバーの手動登録／解除スクリプト
- `Build.ps1`・`src\`・`tools\`・`vendor\`：GPLv3 に準拠した完全ソースコード一式

---

## 動作要件

- **OS**：Windows 11 / 10 64-bit（**.NET Framework 不要**・完全ネイティブ C++20 / Direct3D 11 動作）
- **CPU**：AVX2 / FMA 対応の x64 CPU（Intel 第 4 世代以降 / AMD Zen 以降）
  - **AVX2 対応 CPU** では、純 AVX2 ハイブリッド版 `Aurallis7-256-AVX2` / `Aurallis7-512-AVX2` や `SDM9` / `SDM7` / `SDM5` でリアルタイム変調が可能です。
  - **AVX-512 対応 CPU**（AMD Ryzen 7000 / 9000 など）では、`Aurallis7` トレリス変調器および 106-bit FFT の超高速経路が自動で有効になります。
  - **Intel ハイブリッド CPU**（Core Ultra 200S / 第 12〜14 世代）では、自動で P コア優先＋HighQoS 制御が有効になります。
- **GPU（DSP 演算は任意）**：UI 描画は一般的な Direct3D 11 対応 GPU で動作。FP64 対応 GPU（NVIDIA CUDA 11+ / AMD Radeon RDNA2+・Intel Arc B などの OpenCL FP64）があると 4M / 8M / 16M タップの FP64・106-bit NUPOLS フィルターを高速化できます（非対応環境は CPU のみで全機能が動作）。
- **DAC**：公式 ASIO ドライバー対応の USB DAC（Native DSD / Native PCM）、または WASAPI 排他出力（DoP / PCM）対応の DAC。

---

## はじめての導入手順（4 ステップ）

### ステップ 1：ZIP を移動しないフォルダーへ展開する

1. **[Releases](https://github.com/hamu-Aurallis/AurallisCore/releases/latest)** から `AurallisCore-2.1.1-win-x64.zip` をダウンロードし、**右クリック →「プロパティ」** を開いて下部に「許可する」が出ていればチェックを入れて **「OK」** を押します。
2. `C:\Tools\AurallisCore` や `ドキュメント\AurallisCore` など、**あとから場所を移動しないフォルダー** へ展開します。
   - ※仮想ドライバーを登録すると `bin\AurallisCoreDriver.dll` の絶対パスが Windows へ記録されます。展開先をあとから移動した場合は、再登録を行ってください。

### ステップ 2：起動して DAC 出力を設定する（`詳細設定` タブ）

1. 展開したフォルダー直下の **`AurallisCore.exe`** をダブルクリックして起動します。
   - Windows SmartScreen の青い画面が出た場合は、**「詳細情報」→「実行」** をクリックしてください。
   - 表示言語は Windows の言語設定に自動で追従します（`詳細設定` タブから日本語 / English 切替、右上ボタンから **ダーク / ライト** 即時切替）。迷ったときは **`詳細設定` 上部の「使い方ガイド」** をいつでも参照できます。
2. 下部タブバーの **`詳細設定`** を開き、お使いの DAC に合わせて出力を設定します（変更はすべて即時自動保存されます）。
   - **出力方式**：通常は **`Native ASIO`**（ASIO 非対応 DAC のみ WASAPI 排他 / DoP を選択）。
   - **ASIOドライバ出力**：お使いの USB DAC の公式 ASIO ドライバーを選択（見つからないときは **「機器を再検出」**）。
   - **44.1/48kHz系統の設定**（DSD 時）：既定の **`44.1 kHz系に固定`** のままを強く推奨します（FAQ Q1 参照）。
   - **ピーク保護（先読み）**：既定の **ON** のまま（通常区間はビット完全バイパスで劣化なし）。

### ステップ 3：音質・ボリューム・Pre-DSP を選ぶ（`HOME` / `PEQ / DSP` タブ）

1. 下部タブバーの **`HOME`** を開き、**「サウンドコントロール」** で音質を設定します（再生中のライブ切替にも対応）。
   - **「かんたん」モード（はじめての方におすすめ）**：出力フォーマット（DSD / PCM）と **システム負荷（低・中・高）**、**音の傾向プリセット（バランス・標準／高精細・リファレンス／自然・アナログ志向／ハイレゾ・クリーン）** を選ぶだけで最適な設定が自動適用されます。各 **`ⓘ`** ボタンから詳しい説明も確認できます。
   - **「高度」モード**：1x / Nx フィルター（`aura-wta-4m/8m/16m-106bit` や `aura-analog-adaptive-transient` 等）・モジュレーター（`Aurallis7-*` / `SDM9` 等）・PCM シェーパー（`shaper-aurallis` / `shaper-r2r` / `shaper-15`）・Organic Engine の詳細ノブまで個別に調整できます。
2. 右側の **`FP64 / 106-bit高精度デジタルボリューム`** ダイヤル（範囲 **`-99.0 〜 0.0 dB`**、既定 **`-3.0 dB`**）と下部の **ラウドネス・ノーマライゼーション** を確認します。
   - **マウスホイール**：**`0.5 dB`** 刻み ／ **`Shift`＋ホイール** または **上下ドラッグ**：**`0.1 dB`** 刻み ／ **ダブルクリック**：`-3.0 dB` へリセット ／ **`ミュート`** ボタン・中クリック・`M` キー：ミュート切替。
3. *(任意)* 下部 **`PEQ / DSP`** タブでは、**空間オーディオ v2（360° / HRTF / 外部 BRIR）**、12 バンド PEQ（Equalizer APO / AutoEQ `.txt` 読込・数値ダブルクリック入力対応）、ボリューム連動 **ISO 226 ダイナミック・ラウドネス**、64-bit WAV コンボリューション、**BS2B 標準 / ITD 付き高度クロスフィード**、**NOS 補償**、L/R バランス、180° 極性反転を再生中のまま 12 ms クロスフェードで調整できます。

### ステップ 4：再生を開始する（内蔵プレーヤー または 外部プレーヤー）

#### 方法 A：内蔵ダイレクトプレーヤーでそのまま聴く（`PLAYER` タブ・仮想ドライバ不要）

1. 下部タブバーの **`PLAYER`** を開きます（`HOME` の外部出力が停止していることを確認）。
2. 左ペインの **`フォルダ`** からローカル音楽フォルダーを追加し、**FLAC / DSF・DFF（DSD64〜512）/ WAV / AIFF / MP3 / M4A (ALAC/AAC) / WMA / OGG**（`.cue`・埋め込み `CUESHEET`・0 サンプルギャップレス対応）をそのまま高音質再生できます。
3. 下部のミニプレーヤーをクリックすると **全画面 Now Playing** が開き、ジャケット中央整列の同期歌詞（文字サイズ変更可）・32 バンド OLED スペアナ・デュアルアナログ VU メーター・ドラッグ並び替え対応の再生リストを利用できます。

#### 方法 B：Qobuz・foobar2000・Roon などの外部プレーヤーから聴く（`HOME` タブ・仮想 ASIO ドライバ）

1. **初回のみ：仮想 ASIO ドライバー（`Aurallis Core`）を登録する**
   - **アプリ内から登録（おすすめ）**：`HOME` 右下の **`仮想ドライバ登録`** をクリックし、管理者確認（UAC）で **「はい」** を押します。状態バッジが **「登録が必要」** から **「停止中」** に変われば完了です。
   - **PowerShell から手動登録・解除**：管理者として開いた Windows PowerShell で展開先フォルダーへ移動して実行します。

~~~powershell
# 登録
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1

# 登録解除（アンインストール時）
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister
~~~

   > **ヒント**：仮想ドライバーを使わず、ブラウザ・通常アプリやライン入力の音をそのまま処理したい場合は、`詳細設定` タブの「入力」を **「WASAPI ループバック / 入力」** へ切り替え、任意の再生ループバックまたは録音デバイスを選択できます。

2. サイドバー最上部の切替を **`ASIO 入力`** にし、金色の **`外部入力を開始`** ボタンを押して状態バッジが **「入力待機」** になったことを確認します（外部入力モード中は Player 向けメニューと下部再生バーがグレーアウトされます）。
3. Qobuz・foobar2000・Roon などのプレーヤー側の出力設定で、ASIO デバイス **「Aurallis Core」** を選んで再生を開始します。
   - **初回再生時はアンプや DAC の音量を十分に絞った状態で**、DAC 本体の表示が意図した DSD / PCM レートに切り替わっていることを確認してください。

---

## よくある質問（FAQ）＆トラブルシューティング

### Q1. DSD512 を選んだのに無音になる（DAC の画面が切り替わらない・音が出ない）
**A.** 多くの USB DAC（ESS / XMOS 搭載機を含む）は、**DSD512 において 44.1 kHz 系（22.5792 MHz）のみ対応** しており、48 kHz 系（24.576 MHz）の DSD512 を送るとエラーを出さずに無音になる仕様があります。
- **`詳細設定` タブ → `44.1/48kHz系統の設定`** が **`44.1 kHz系に固定`** になっているか確認してください（既定値です）。

### Q2. 「ASIO init failed: No device」などのエラーで開始できない
**A.** 他のアプリが同じ DAC の ASIO ドライバーを占有しているか、USB 接続が一時的に認識されていません。他アプリを停止し、DAC の入力切替・電源を確認してから **`詳細設定` タブ → `機器を再検出`** を押して選び直してください。

### Q3. 状態表示が「ドライバ使用中」のまま「開始」を押せない／`PLAYER` と `HOME` に案内バナーが出る
**A.**
- **「ドライバ使用中」** の場合は、外部プレーヤー側が仮想ドライバー `Aurallis Core` を掴んだままになっています。プレーヤー側の再生を止め、必要なら出力先を一度別のデバイスへ切り替えて戻してください。
- **`Aurallis Core Player`（`PLAYER`）** と外部仮想ドライバ／ループバック（`HOME`）は混線防止のため厳密に排他分離されています。切り替える際は、画面上部の案内バナーにあるワンクリック停止ボタンをご利用ください。

### Q4. 再生を押してから音が出るまで数秒の間がある
**A.** 初期バッファ（既定 750 ms）と超長尺リニア位相フィルターの先読み遅延による正常動作です（4M タップで約 3 秒、8M/16M タップでは約 6〜12 秒）。レスポンス重視の場合は `aura-apod-minimax-Min` や `aura-analog-adaptive-transient` をお選びください。

### Q5. 音切れ・プチノイズが出る（特に DSD512 や 106-bit 8M/16M 使用時）
**A.** `Aurallis7-512-fast` は **AVX-512 対応 CPU**（Ryzen 7000/9000 等）向けです。AVX2 のみの CPU で DSD512 を使う場合は **`Aurallis7-512-AVX2`**・**`SDM9`**・**`SDM7 High Precision 512x`** を、DSD256 では **`Aurallis7-256-AVX2`** を選んでください。また `aura-wta-8m/16m-106bit` 等の超長タップ系は CUDA / OpenCL FP64 GPU 環境向けです。必要に応じて `詳細設定` の `初期バッファ（ms）` を `1000〜1500 ms` へ増やしてください。

### Q6. GPU 設定を ON にしたのに CPU 処理になる / AMD・Intel GPU でも使える？
**A.** NVIDIA CUDA および AMD Radeon（RDNA2+）・Intel Arc B・旧 GeForce の OpenCL FP64 に対応しています。GPU は超長尺 FFT FIR（`aura-wta-4m/8m/16m-106bit` / `aura-sinc-4m/8m/16m-nupols` / `sinc-256k〜4m` / `casc-sinc-sharp-xl*`）や異系列変換で動作し、標準タップ系（`aura-apod-*` / `aura-dpss-*` / `aura-analog-*`）は CPU 単体でも 55x〜86x 実時間で高速動作するため自動で CPU 実行されます。

### Q7. 不具合が起きたとき、どうやって報告すればいい？
**A.** **必ず変換を「停止」した状態** で **`診断レポート`** を押してください。環境・設定・**DAC の全対応レート診断結果**・直近エンジンログが 1 つのファイル（`logs\AurallisCore-diag-*.txt`）に保存されますので、GitHub Issue へそのまま添付してください。

### Q8. アップデート方法とアンインストール方法
- **自動アップデート（おすすめ）**：**`詳細設定` タブ → `About（アップデート・開発者支援）`** から GitHub Releases の最新版を確認し、SHA-256 検証付きでワンクリック自動更新できます。（手動更新の場合は、プレーヤーと Aurallis Core を終了して新しい ZIP を同じフォルダーへ上書きしてください。`%LOCALAPPDATA%\AurallisCore\` の設定・ライブラリは引き継がれます。）
- **アンインストール**：仮想ドライバーを登録していた場合は管理者 PowerShell で `powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister` を実行して登録を解除したあと、展開フォルダーを削除してください（設定ファイルは `%LOCALAPPDATA%\AurallisCore\` に保存されています）。

---

## 開発者支援（BOOTH）

**Aurallis Core** は GNU GPLv3 の下で全フィルター・全モジュレーター・106-bit 演算・GPU 機能を完全無料・オープンソースとして公開しています。

もし日々のリスニングで気に入っていただけた場合、**BOOTH** からの任意のご支援は今後の新フィルター研究・実機 DAC 互換性検証・機能改善の大きな励みになります。

- **BOOTH（開発者支援ページ）**：https://hamu-aurallis.booth.pm/

アプリ内の **`詳細設定` タブ → `About（アップデート・開発者支援）`** からもいつでも開くことができます。

---

## ソースからのビルドとライセンス・商標表記

**llvm-mingw（x86_64 UCRT, Clang 17+ / C++20）** のみでビルドできます（.NET SDK / Visual Studio 不要）。

~~~powershell
powershell -ExecutionPolicy Bypass -File .\Build.ps1
~~~

- 本ソフトウェアは **GNU General Public License v3.0（GPLv3）** の下で配布されます（[LICENSE](LICENSE) / [COPYING.txt](COPYING.txt)）。
- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH.
- **DSD** is a registered trademark of Sony Group Corporation.
