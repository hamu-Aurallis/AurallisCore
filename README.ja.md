# Aurallis Core 1.3.0

**[English (README.md)](README.md)** | **日本語**

[![Version](https://img.shields.io/badge/release-v1.3.0-d4b06c?style=flat-square)](CHANGELOG.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1b2434?style=flat-square)](#動作要件)
[![License](https://img.shields.io/badge/license-GPLv3-34d399?style=flat-square)](LICENSE)
[![Precision](https://img.shields.io/badge/DSP-64--bit%20FP64-7ab2f5?style=flat-square)](#aurallis-core-が追求した技術とこだわり)
[![BOOTHで支援](https://img.shields.io/badge/support-BOOTH-fc4d50?style=flat-square)](https://hamu-aurallis.booth.pm/)

**PC の圧倒的な FP64 演算力で、DAC の限界を引き出すリアルタイム DSP エンジン・Aurallis Organic Engine ＆ 内蔵ダイレクト FP64 音楽プレーヤー。**

**Aurallis Core** は、内蔵のダイレクト音楽プレーヤー（**`Aurallis Core Player` / `PLAYER` タブ**）でローカル音源を直接再生したり、Qobuz・foobar2000 などの外部プレーヤーから仮想 ASIO ドライバ／WASAPI ループバック経由でステレオ PCM をビットパーフェクトに受け取り、全段 64-bit 浮動小数点（FP64）の **Pre-DSP（12 バンド PEQ・ISO 226 ラウドネス・WAV コンボリューション・BS2B / ITD クロスフィード・NOS 補償）**、16× オーバーサンプリング段で動作する出力段アナログモデリング **「Aurallis Organic Engine」**、そして **最高品位 1 ビット DSD 変換（最大 DSD512）** または **最大 705.6 / 768 kHz 高精細 PCM アップサンプリング** を行って USB DAC へ送り出す、Windows 向けオープンソース（GPLv3）のリアルタイム・オーディオ処理ソフトです。

![Aurallis Core — HOME（シグナルパス・32バンドスペアナ・FP64高精度デジタルボリューム）](docs/images/aurallis-home.jpg)

![Aurallis Core — PEQ / DSP（12バンドPEQ・ITDクロスフィード・ISO 226ラウドネス・FP64コンボリューション）](docs/images/aurallis-peq-dsp.jpg)

![Aurallis Core — PLAYER（内蔵ダイレクトFP64音楽プレーヤー）](docs/images/aurallis-player.jpg)

---

## Aurallis Core が追求した技術とこだわり

市販 DAC のチップ内部に実装できるデジタルフィルターや ΔΣ 変調器は、電力・発熱・回路面積という厳しい物理制約の中にあります。Aurallis Core は、その処理を現代のマルチコア CPU（AVX2 / AVX-512）と FP64 対応 GPU へ解放し、DAC に **「純粋な D/A 変換だけに専念してもらう」** ために設計されました。

- **全段 64-bit 浮動小数点（FP64）演算**：補間フィルター、高精度デジタルボリューム、先読みピーク保護、変調器まで全段を倍精度（FP64）で演算し、計算丸めによる劣化を理論限界まで排除しています。
- **独自設計 `aura-*` フィルター群**：
  - 通過域リップル `10⁻⁹ dB` 未満・阻止域 **`−220 dB`** 級を達成した精密 Remez アポダイジング＆DPSS フィルター。
  - 定常音は −220 dB 級の超高解像を維持したまま、ドラムや撥弦のアタック瞬間だけ無リンギング・ガウス経路へゼロ位相で切り替わる **非 LTI 過渡適応ハイブリッドフィルター**（`aura-analog-adaptive-transient`）。
  - 419 万タップの超長尺 Sinc を低遅延で畳み込む **NUPOLS 非均一分割 FFT 畳み込み**（`aura-sinc-4m-nupols`、阻止域 **`−252.1 dB`**）。
- **先読みビーム探索トレリス変調器 `Aurallis7`（AVX-512・純 AVX2 ハイブリッド・マルチコア高速化対応）**：1 サンプル先の誤差だけを見る従来の貪欲 ΔΣ 変調器とは異なり、最大 8 本の候補パスを並列追跡しながら **48〜64 ビット先の未来を見通して最適な 1 ビット列を選抜**。可聴帯域ダイナミックレンジ **229 dB 超**・ノイズフロア変調（NFM）**1 dB 未満**・過負荷リセット 0 回を実時間達成します。純 AVX2 命令のみで動作するハイブリッド版 **`Aurallis7-256-AVX2`（2.91x）**・**`Aurallis7-512-AVX2`（1.39x）** に加え、オプトイン式の **100% 無改変パリティ整合マルチコア高速化**（`4 / 6 / 8` スレッド）により DSD512 変換速度を約 2 倍（`Aurallis7-512-super` `2.05〜2.11x` / `Aurallis7-512-avx2` `2.34x`）へ引き上げられます。
- **出力段アナログモデリング「Aurallis Organic Engine」（`HOME` → `サウンドコントロール` 統合デッキ・v1.3.0 新搭載）**：DSD 時 16× グリッド（`705.6 / 768 kHz`）・PCM 時 `176.4 kHz` 以上で動作する全段 64-bit FP64 の直列 $C^\infty$ 出力段モデル（OFF 時および `176.4 kHz` 未満 PCM はビット完全バイパス、20 ms クリックレス切替）。**`aura-tube-warm`**（直熱三極管 SET 真空管風）・**`aura-tube-rich`**（A級パワー真空管＋大型鉄芯トランス風）・**`aura-classa-pure`**（ディスクリート純A級半導体アンプ風）の 3 トポロジーに加え、2 次ミラー容量高域 IMD 保護・出力トランス磁気飽和・カソード／B+ 電源呼吸・ON/OFF 可能な微細アナログ質感（`質感 ON / フラット 0.00 dB`）を搭載。8 位相エイリアシング **`−308.08 dBFS`**（768 kHz MAX）・CCIF 混変調 **`−112.17 dBFS`**・DSD512 速度低下ゼロを実測達成しています。
- **64-bit FP64 Pre-DSP（`PEQ / DSP` タブ・ADI-2 スタイル専用画面）**：12 バンド パラメトリック EQ（10 プリセット枠・自動プリアンプ・Equalizer APO / AutoEQ `.txt`＆XML 読込/書出）、ボリューム連動 **ISO 226 ダイナミック・ラウドネス補正**（基準音量 `Vol-Ref` 以下 20 dB 区間で滑らかに自動補正・基準以上は完全バイパス）、64-bit 分割 FFT WAV コンボリューション（入力レート自動 FP64 リサンプリング）、切替式 10 段階 **BS2B 標準 / ITD 付き高度クロスフィード**（2 次頭部回折＋4 点エルミート分数遅延 `180〜315 µs`・モノラル低域 0.0 dB 維持）、**NOS DAC 用 65 タップ直線位相逆 Sinc FIR（`NOS補償`）**、L/R バランス（`-6〜+6 dB` 減衰専用）、極性反転（180°）を 12 ms クロスフェードのリアルタイム切替対応で統合。
- **内蔵ダイレクト FP64 音楽プレーヤー（`Aurallis Core Player` / `PLAYER` タブ）**：仮想ドライバを経由せず **WAV**（8/16/24/32-bit PCM ＆ 32/64-bit float）/ **AIFF/AIFC** / **DSF（DSD64〜512）** / **FLAC** / **MP3** / **M4A (ALAC/AAC)** / **WMA** / **OGG** を全段 FP64 パイプラインへ直結再生。ジャケットタイル式アルバム一覧（`Hi-Res` バッジ）・大ジャケット詳細画面（`戻る` ボタン＆マウス戻る対応）・アルバム区切り曲一覧・ジャケット付きプレイリスト（`⋮` メニュー＆編集モード時 `＝` ドラッグ曲順編集・M3U/M3U8 対応）・UTF-8 / Shift-JIS / EUC-JP 等マルチ文字コード自動判別を搭載。
- **最大 705.6 / 768 kHz PCM＋15 次マルチビット・ノイズシェーパー**：DSD 非対応 DAC や PCM 派のリスナーにも、同じ全フィルターと 24-bit 出力で **225.7 dB DR** を実現する 15 次シェーパー（`shaper-15`）を提供します。
- **マルチベンダー GPU FP64 オフロード**：NVIDIA CUDA に加え、AMD Radeon（RDNA2 以降）・Intel Arc B シリーズ・旧世代 GeForce 向けの **OpenCL FP64（`cl_khr_fp64`）** に対応。非対応環境では自動で CPU 処理へ安全にフォールバックします。
- **Windows 11 ハイブリッド CPU リアルタイム最適化**：Intel Core Ultra 200S / 第 12〜14 世代などの P/E コア混載 CPU において、Windows の省電力降格（EcoQoS）を抑止し、**HighQoS＋P コア優先 CPU Set＋MMCSS `"Pro Audio"`＋1.0 ms 高精度タイマー** で安定したリアルタイム再生を実現します。
- **オーディオ機器調 4 画面統合ダーク UI（日英切替・初期 `1280 × 850`）**：下部タブバー（`詳細設定`・`PEQ / DSP`・`HOME`・`PLAYER`）、`PRE-DSP / SAFETY` ＆リアルタイム変換速度表示（`変換速度 x.xx`）付き OLED シグナルパス、**ADI-2 スタイル 2 秒ピークホールド L/R dB ＆ 赤色 `OVR` 警告付き** 32 バンド FFT スペアナ、`HOME`・`PLAYER` 統一の **`-99.0 〜 0.0 dB` FP64高精度デジタルボリューム**、フィルター／変調器ホットスワップ、タスクトレイ常駐＆DAC 自動再接続、GitHub Releases 自動アップデート（SHA-256 検証付き）を搭載しています。

### 収録ドキュメント

| ファイル | 内容 |
|---|---|
| **[FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md)** | 全フィルター・Aurallis7／SDM 変調器・PCM シェーパーの設計思想・音の傾向・おすすめ早見表（日本語） |
| **[FILTER_AND_MODULATOR_GUIDE.en.md](FILTER_AND_MODULATOR_GUIDE.en.md)** | 全フィルター・モジュレーター・PCM シェーパー完全ガイド（English） |
| **[REFERENCE_DSP.md](REFERENCE_DSP.md)** | 独自 `aura-*` フィルター・`Aurallis7` トレリス変調器・GPU／QoS 設計の技術仕様と実測監査データ |
| **[FILTERS.md](FILTERS.md)** | 汎用多相 Sinc（`casc-sinc-*`）・長大 FFT Sinc（`sinc-64k〜4m`）・1 ループ ΔΣ 変調器の仕様 |
| **[README.txt](README.txt)** | メモ帳でもすぐ読める簡易導入・操作ガイド |
| **[CHANGELOG.md](CHANGELOG.md)** | リリース履歴・v1.3.0 変更内容 |

### ファイル構成

- `AurallisCore.exe`：メイン操作・設定ウィンドウ（ダーク UI・日本語／English 切替対応）
- `bin\AurallisCoreEngine.exe`：リアルタイム DSP／変調／出力エンジン本体
- `bin\AurallisCoreDriver.dll`：ビットパーフェクト取り込み用の仮想 ASIO ドライバー（`Aurallis Core`）
- `bin\polyphase.ptx` / `bin\nupols_fdl.ptx`：NVIDIA CUDA FP64 カーネル
- `Register-Driver.ps1`：仮想 ASIO ドライバーの手動登録／解除スクリプト
- `Build.ps1`・`src\`・`tools\`・`vendor\`：GPLv3 に準拠した完全ソースコード一式

---

## 動作要件

- **OS**：Windows 11 / 10 64-bit（.NET Framework 4.8 以降・Windows 標準搭載）
- **CPU**：AVX2 / FMA 対応の x64 CPU（Intel 第 4 世代以降 / AMD Zen 以降）
  - **AVX2 対応 CPU** では、純 AVX2 ハイブリッド版 `Aurallis7-256-AVX2` / `Aurallis7-512-AVX2` や超軽量な `SDM7` / `SDM5` でリアルタイム変調が可能です。
  - **AVX-512 対応 CPU**（AMD Ryzen 7000 / 9000 など）では、`Aurallis7` トレリス変調器の超高速経路が自動で有効になり、`Aurallis7-256-optimized` / `Aurallis7-512-fast` がフル性能で動作します。
  - **Intel ハイブリッド CPU**（Core Ultra 200S / 第 12〜14 世代）では、自動で P コア優先＋HighQoS 制御が有効になります。
- **GPU（任意）**：FP64 対応 GPU（NVIDIA CUDA 11+ / AMD Radeon RDNA2+・Intel Arc B・旧 GeForce の OpenCL FP64）。なくても CPU のみで全機能が動作します。
- **DAC**：公式 ASIO ドライバー対応の USB DAC（Native DSD / Native PCM）、または WASAPI 排他出力（DoP / PCM）対応の DAC。

---

## はじめての導入手順（4 ステップ）

### ステップ 1：ZIP を移動しないフォルダーへ展開する

1. **[Releases](https://github.com/hamu-Aurallis/AurallisCore/releases/latest)** から `AurallisCore-1.3.0-win-x64.zip` をダウンロードし、**右クリック →「プロパティ」** を開いて下部に「許可する」が出ていればチェックを入れて **「OK」** を押します。
2. `C:\Tools\AurallisCore` や `ドキュメント\AurallisCore` など、**あとから場所を移動しないフォルダー** へ展開します。
   - ※仮想ドライバーを登録すると `bin\AurallisCoreDriver.dll` の絶対パスが Windows へ記録されます。展開先をあとから移動した場合は、再登録を行ってください。

### ステップ 2：起動して DAC 出力を設定する（`詳細設定` タブ）

1. 展開したフォルダー直下の **`AurallisCore.exe`** をダブルクリックして起動します。
   - Windows SmartScreen の青い画面が出た場合は、**「詳細情報」→「実行」** をクリックしてください。
   - 表示言語は Windows の言語設定に自動で追従します（下部 **`詳細設定`** タブ → **「表示言語 / Language」** から日本語 / English をいつでも即時切替できます）。
2. 下部タブバーの **`詳細設定`** を開き、お使いの DAC に合わせて出力を設定します（変更はすべて即時自動保存されます）。
   - **出力方式**：通常は **`Native ASIO`**（ASIO 非対応 DAC のみ WASAPI 排他 / DoP を選択）。
   - **ASIOドライバ出力**：お使いの USB DAC の公式 ASIO ドライバーを選択（見つからないときは **「機器を再検出」**）。
   - **44.1/48kHz系統の設定**（DSD 時）：既定の **`44.1 kHz系に固定`** のままを強く推奨します（FAQ Q1 参照）。
   - **ピーク保護（先読み）**：既定の **ON** のまま（通常区間はビット完全バイパスで劣化なし）。

### ステップ 3：フォーマット・フィルター・音量を選ぶ（`HOME` / `PEQ / DSP` タブ）

1. 下部タブバーの **`HOME`** を開き、**「サウンドコントロール」** でフォーマット・レート・フィルター・モジュレーターを選びます（再生中のライブ・ホットスワップにも対応）。
   - **迷ったときの王道おすすめ（DSD256）**：
     - 出力フォーマット：`DSD（1ビット変換）` / DSDレート：`DSD256`
     - 1x フィルター（44.1/48kHz）：`aura-apod-minimax-Min`（精細・王道）または `aura-analog-adaptive-transient`（定常透明＋過渡鮮度）
     - Nx フィルター（88.2kHz～）：`aura-hires-clean-Inter`
     - DSDモジュレーター：`Aurallis7-256-optimized`（AVX-512）または `Aurallis7-256-AVX2`（AVX2）、超軽量なら `SDM7 High Precision`
   - **PCM アップサンプリング派のおすすめ**：
     - 出力フォーマット：`PCM（アップサンプリング）` / PCM上限レート：DAC 上限（例：`768 kHz (705.6 / 768)`）
     - `詳細設定` タブの `Baseレートの整数倍を守る`：**ON** / `量子化ビット深度（PCM）`：`32 bit`（24 bit DAC は `24 bit`）
     - マルチビット・ノイズシェーパー：`15th-Order Ultra Shaper (352.8k+)`
2. 右側の **`FP64高精度デジタルボリューム`** ダイヤルを確認します（範囲 **`-99.0 〜 0.0 dB`**、既定 **`-3.0 dB`**）。
   - **マウスホイール**：**`0.5 dB`** 刻み ／ **`Shift`＋ホイール** または **上下ドラッグ**：**`0.1 dB`** 刻み ／ **ダブルクリック**：`-3.0 dB` へリセット ／ **`ミュート`** ボタン・中クリック・`M` キー：ミュート切替。
3. *(任意)* 下部 **`PEQ / DSP`** タブでは、12 バンド PEQ（Equalizer APO / AutoEQ `.txt` 読込対応）、ボリューム連動 **ISO 226 ダイナミック・ラウドネス**、64-bit WAV コンボリューション、**BS2B 標準 / ITD 付き高度クロスフィード**、**NOS 補償**、L/R バランス、180° 極性反転を再生中のまま 12 ms クロスフェードで調整できます。

### ステップ 4：再生を開始する（内蔵プレーヤー または 外部プレーヤー）

#### 方法 A：内蔵ダイレクト FP64 プレーヤーでそのまま聴く（`PLAYER` タブ・仮想ドライバ不要）

1. 下部タブバーの **`PLAYER`** を開きます（`HOME` の外部出力が停止していることを確認）。
2. 左ペインの **`フォルダ`** からローカル音楽フォルダーを追加し、**WAV / AIFF / DSF（DSD64〜512）/ FLAC / MP3 / M4A (ALAC/AAC) / WMA / OGG** をそのまま高音質再生できます。
3. **`アルバム`**（ジャケットタイル一覧 → 左側大ジャケット詳細、`戻る` ボタン＆マウス戻るボタン対応）、**`曲`**、**`アーティスト`**、**`プレイリスト`**（`⋮` →「曲・順序を編集」で右端の `＝` ドラッグ並び替え＆M3U/M3U8 対応）を快適に切り替えられます。

#### 方法 B：Qobuz・foobar2000 などの外部プレーヤーから聴く（`HOME` タブ・仮想 ASIO ドライバ）

1. **初回のみ：仮想 ASIO ドライバー（`Aurallis Core`）を登録する**
   - **アプリ内から登録（おすすめ）**：`HOME` 右下の **`仮想ドライバ登録`** をクリックし、管理者確認（UAC）で **「はい」** を押します。状態バッジが **「登録が必要」** から **「停止中」** に変われば完了です。
   - **PowerShell から手動登録・解除**：管理者として開いた Windows PowerShell で展開先フォルダーへ移動して実行します。

~~~powershell
# 登録
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1

# 登録解除（アンインストール時）
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister
~~~

   > **ヒント**：仮想ドライバーを使わず、ブラウザや通常アプリの音をそのまま高音質化したい場合は、`詳細設定` タブの「入力」を **「WASAPIループバック」** へ切り替えて使うこともできます。

2. `HOME` 右下の金色の **`開始`** ボタンを押し、状態バッジが **「入力待機」** になったことを確認します。
3. Qobuz や foobar2000 などのプレーヤー側の出力設定で、ASIO デバイス **「Aurallis Core」** を選んで再生を開始します。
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

### Q4. 再生を押してから音が出るまで 1〜3 秒ほど間がある
**A.** 初期バッファ（既定 750 ms）と超長尺リニア位相フィルターの先読み遅延による正常動作です（`aura-sinc-4m-nupols` や `sinc-4m` は 44.1 kHz 入力時で約 3.0 秒）。レスポンス重視の場合は `aura-apod-minimax-Min` や `aura-analog-adaptive-transient` をお選びください。

### Q5. 音切れ・プチノイズが出る（特に DSD512 や `Aurallis7` 使用時）
**A.** `Aurallis7-512-fast` は **AVX-512 対応 CPU**（Ryzen 7000/9000 等）向けです。AVX2 のみの CPU で DSD512 を使う場合は **`Aurallis7-512-AVX2`**、**`SDM7 High Precision 512x`**、または **`SDM7 Balanced 512x`** を、DSD256 では **`Aurallis7-256-AVX2`** や **`SDM7 High Precision`** を選び、必要に応じて `詳細設定` タブの `初期バッファ（ms）` を `1000〜1500 ms` へ増やしてください。

### Q6. GPU 設定を ON にしたのに CPU 処理になる / AMD・Intel GPU でも使える？
**A.** NVIDIA CUDA および AMD Radeon（RDNA2+）・Intel Arc B・旧 GeForce の OpenCL FP64 に対応しています。GPU は超長尺 FFT FIR（`aura-sinc-4m-nupols` / `sinc-256k〜4m` / `casc-sinc-sharp-xl*`）や異系列変換で動作し、標準タップ系（`aura-apod-*` / `aura-dpss-*` / `aura-analog-*`）は CPU 単体でも 55x〜86x 実時間で高速動作するため自動で CPU 実行されます。

### Q7. 不具合が起きたとき、どうやって報告すればいい？
**A.** **必ず変換を「停止」した状態** でウィンドウ右下の **`診断レポート`** を押してください。環境・設定・**DAC の全対応レート診断結果**・直近ログが 1 つのファイル（`logs\AurallisCore-diag-*.txt`）に保存されますので、GitHub Issue へそのまま添付してください。

### Q8. アップデート方法とアンインストール方法
- **自動アップデート（おすすめ）**：**`詳細設定` タブ → `About（アップデート・開発者支援）`** から GitHub Releases の最新版を確認し、SHA-256 検証付きでワンクリック自動更新できます。（手動更新の場合は、プレーヤーと Aurallis Core を終了して新しい ZIP を同じフォルダーへ上書きしてください。`%LOCALAPPDATA%\AurallisCore\` の設定・ライブラリは引き継がれます。）
- **アンインストール**：仮想ドライバーを登録していた場合は管理者 PowerShell で `powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister` を実行して登録を解除したあと、展開フォルダーを削除してください（設定ファイルは `%LOCALAPPDATA%\AurallisCore\` に保存されています）。

---

## 開発者支援（BOOTH）

**Aurallis Core** は GNU GPLv3 の下で全フィルター・全モジュレーター・GPU 機能を完全無料・オープンソースとして公開しています。

もし日々のリスニングで気に入っていただけた場合、**BOOTH** からの任意のご支援は今後の新フィルター研究・実機 DAC 互換性検証・機能改善の大きな励みになります。

- **BOOTH（開発者支援ページ）**：https://hamu-aurallis.booth.pm/

アプリ内の **`詳細設定` タブ → `About（アップデート・開発者支援）`** からもいつでも開くことができます。

---

## ソースからのビルドとライセンス・商標表記

~~~powershell
powershell -ExecutionPolicy Bypass -File .\Build.ps1
~~~

- 本ソフトウェアは **GNU General Public License v3.0（GPLv3）** の下で配布されます（[LICENSE](LICENSE) / [COPYING.txt](COPYING.txt)）。
- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH.
- **DSD** is a registered trademark of Sony Group Corporation.
