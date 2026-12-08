# Aurallis Core 1.2.0

**[English (README.md)](README.md)** | **日本語**

[![Version](https://img.shields.io/badge/release-v1.2.0-d4b06c?style=flat-square)](CHANGELOG.md)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-1b2434?style=flat-square)](#動作要件)
[![License](https://img.shields.io/badge/license-GPLv3-34d399?style=flat-square)](LICENSE)
[![Precision](https://img.shields.io/badge/DSP-64--bit%20FP64-7ab2f5?style=flat-square)](#aurallis-core-が追求した技術とこだわり)
[![BOOTHで支援](https://img.shields.io/badge/support-BOOTH-fc4d50?style=flat-square)](https://hamu-aurallis.booth.pm/)

**PC の圧倒的な FP64 演算力で、DAC の限界を引き出すリアルタイム・オーディオ処理エンジン。**

**Aurallis Core** は、Qobuz・foobar2000 などの Windows 音楽プレーヤーからステレオ PCM をビットパーフェクトに受け取り、リアルタイムで **最高品位 1 ビット DSD 変換（最大 DSD512）** または **最大 705.6 / 768 kHz 高精細 PCM アップサンプリング** を行って USB DAC へ送り出す、Windows 向けオープンソース（GPLv3）のリアルタイム DSP エンジンです。

![Aurallis Core 1.2.0 メイン画面](docs/images/aurallis-main-ja.png)

---

## Aurallis Core が追求した技術とこだわり

市販 DAC のチップ内部に実装できるデジタルフィルターや ΔΣ 変調器は、電力・発熱・回路面積という厳しい物理制約の中にあります。Aurallis Core は、その処理を現代のマルチコア CPU（AVX2 / AVX-512）と FP64 対応 GPU へ解放し、DAC に **「純粋な D/A 変換だけに専念してもらう」** ために設計されました。

- **全段 64-bit 浮動小数点（FP64）演算**：補間フィルター、高精度デジタルボリューム、先読みピーク保護、変調器まで全段を倍精度（FP64）で演算し、計算丸めによる劣化を理論限界まで排除しています。
- **独自設計 `aura-*` フィルター群**：
  - 通過域リップル `10⁻⁹ dB` 未満・阻止域 **`−220 dB`** 級を達成した精密 Remez アポダイジング＆DPSS フィルター。
  - 定常音は −220 dB 級の超高解像を維持したまま、ドラムや撥弦のアタック瞬間だけ無リンギング・ガウス経路へゼロ位相で切り替わる **非 LTI 過渡適応ハイブリッドフィルター**（`aura-analog-adaptive-transient`）。
  - 419 万タップの超長尺 Sinc を低遅延で畳み込む **NUPOLS 非均一分割 FFT 畳み込み**（`aura-sinc-4m-nupols`、阻止域 **`−252.1 dB`**）。
- **先読みビーム探索トレリス変調器 `Aurallis7`（AVX-512 ＆ 純 AVX2 ハイブリッド版）**：1 サンプル先の誤差だけを見る従来の貪欲 ΔΣ 変調器とは異なり、最大 8 本の候補パスを並列追跡しながら **48〜64 ビット先の未来を見通して最適な 1 ビット列を選抜**。可聴帯域ダイナミックレンジ **229 dB 超**・ノイズフロア変調（NFM）**1 dB 未満**・過負荷リセット 0 回を実時間達成します。v1.1.0 では純 AVX2 命令のみで動作する **`Aurallis7-256-AVX2`（2.91x）**・**`Aurallis7-512-AVX2`（1.39x）** も追加しました。
- **64-bit FP64 Pre-DSP（ADI-2 スタイル専用画面）**：12 バンド パラメトリック EQ（10 プリセット枠・自動プリアンプ・Equalizer APO / AutoEQ `.txt`＆XML 読込/書出）、ボリューム連動 **ISO 226 ダイナミック・ラウドネス補正**、64-bit 分割 FFT WAV コンボリューション、切替式 10 段階 **BS2B 標準 / ITD 付き高度クロスフィード**、**NOS DAC 用直線位相 Sinc ロールオフ補償**、L/R バランス、極性反転（180°）を再生中リアルタイム切替対応で統合。
- **内蔵ダイレクト FP64 音楽プレーヤー（`Aurallis Core Player` / `PLAYER` タブ）**：仮想ドライバを経由せず WAV / AIFF / DSF / FLAC / MP3 / M4A (ALAC/AAC) / WMA / OGG を全段 FP64 パイプラインへ直結再生。ジャケットタイル式アルバム一覧・大ジャケット詳細画面（マウス戻る対応）・アルバム区切り曲一覧・ジャケット付きプレイリスト（`⋮` メニュー＆`＝` ドラッグ曲順編集）・Shift-JIS 等マルチ文字コード自動判別を搭載。
- **最大 705.6 / 768 kHz PCM＋15 次マルチビット・ノイズシェーパー**：DSD 非対応 DAC や PCM 派のリスナーにも、同じ全フィルターと 24-bit 出力で **225.7 dB DR** を実現する 15 次シェーパー（`shaper-15`）を提供します。
- **マルチベンダー GPU FP64 オフロード**：NVIDIA CUDA に加え、AMD Radeon（RDNA2 以降）・Intel Arc B シリーズ・旧世代 GeForce 向けの **OpenCL FP64（`cl_khr_fp64`）** に対応。非対応環境では自動で CPU 処理へ安全にフォールバックします。
- **Windows 11 ハイブリッド CPU リアルタイム最適化**：Intel Core Ultra 200S / 第 12〜14 世代などの P/E コア混載 CPU において、Windows の省電力降格（EcoQoS）を抑止し、**HighQoS＋P コア優先 CPU Set＋MMCSS `"Pro Audio"`＋1.0 ms 高精度タイマー** で安定したリアルタイム再生を実現します。
- **オーディオ機器調 4 画面統合ダーク UI（日英切替対応）**：下部タブバー（`詳細設定`・`PEQ / DSP`・`HOME`・`PLAYER`）、リアルタイム変換速度表示付き OLED シグナルパス、**ADI-2 スタイル 2 秒ピークホールド L/R dB ＆ 赤色 `OVR` 警告付き** 32 バンド FFT スペアナ、`-99.0 〜 0.0 dB` FP64 高精度デジタルボリューム、フィルター／変調器ホットスワップ、タスクトレイ常駐＆DAC 自動再接続、GitHub Releases 自動アップデート機能を搭載しています。

### 収録ドキュメント

| ファイル | 内容 |
|---|---|
| **[FILTER_AND_MODULATOR_GUIDE.md](FILTER_AND_MODULATOR_GUIDE.md)** | 全フィルター・Aurallis7／SDM 変調器・PCM シェーパーの設計思想・音の傾向・おすすめ早見表（日本語） |
| **[FILTER_AND_MODULATOR_GUIDE.en.md](FILTER_AND_MODULATOR_GUIDE.en.md)** | 全フィルター・モジュレーター・PCM シェーパー完全ガイド（English） |
| **[REFERENCE_DSP.md](REFERENCE_DSP.md)** | 独自 `aura-*` フィルター・`Aurallis7` トレリス変調器・GPU／QoS 設計の技術仕様と実測監査データ |
| **[FILTERS.md](FILTERS.md)** | 汎用多相 Sinc（`casc-sinc-*`）・長大 FFT Sinc（`sinc-64k〜4m`）・1 ループ ΔΣ 変調器の仕様 |
| **[README.txt](README.txt)** | メモ帳でもすぐ読める簡易導入・操作ガイド |
| **[CHANGELOG.md](CHANGELOG.md)** | リリース履歴・v1.2.0 変更内容 |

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
  - **AVX-512 対応 CPU**（AMD Ryzen 7000 / 9000 など）では、`Aurallis7` トレリス変調器の超高速経路が自動で有効になり、`Aurallis7-512-fast` による DSD512 リアルタイム変調も可能です。
  - **Intel ハイブリッド CPU**（Core Ultra 200S / 第 12〜14 世代）では、自動で P コア優先＋HighQoS 制御が有効になります。
- **GPU（任意）**：FP64 対応 GPU（NVIDIA CUDA 11+ / AMD Radeon RDNA2+・Intel Arc B・旧 GeForce の OpenCL FP64）。なくても CPU のみで全機能が動作します。
- **DAC**：公式 ASIO ドライバー対応の USB DAC（Native DSD / Native PCM）、または WASAPI 排他出力（DoP / PCM）対応の DAC。

---

## はじめての導入手順（4 ステップ）

### ステップ 1：ZIP を移動しないフォルダーへ展開する

1. ダウンロードした ZIP ファイルを **右クリック →「プロパティ」** を開き、下部に「セキュリティ：このファイルは他のコンピューターから取得した…」と出ていたら **「許可する」にチェック →「OK」** を押します。
2. `C:\Tools\AurallisCore` や `ドキュメント\AurallisCore` など、**あとから場所を移動しないフォルダー** へ展開します。
   - ※仮想ドライバーの登録時に `bin\AurallisCoreDriver.dll` の絶対パスが Windows へ記録されます。展開先をあとから移動した場合は、ステップ 3 の登録をやり直してください。

### ステップ 2：Aurallis Core を起動する

- 展開したフォルダー直下の **`AurallisCore.exe`** をダブルクリックして起動します。
- Windows SmartScreen の青い画面（「Windows によって PC が保護されました」）が出た場合は、**「詳細情報」→「実行」** をクリックしてください。
- 表示言語は Windows の言語設定に自動で追従します（**「詳細設定…」→「表示言語 / Language」** から日本語 / English をいつでも即時切替できます）。

### ステップ 3：仮想ドライバーを登録する（初回のみ）

Qobuz や foobar2000 などの音楽プレーヤーから OS ミキサーを経由せずビットパーフェクトに音を受け取るため、初回のみ仮想 ASIO ドライバー（**`Aurallis Core`**）を Windows へ登録します。

#### 方法 A：メイン画面のボタンから登録する（おすすめ・かんたん）

1. 初回起動時は右上の状態バッジが **「登録が必要」** になり、ウィンドウ左下に **「仮想ドライバを登録…」** ボタンが表示されます。
2. **「仮想ドライバを登録…」** をクリックし、Windows の管理者確認画面（UAC）で **「はい」** を押します。
3. 登録が完了すると状態バッジが **「停止中」** に変わり、「仮想ドライバを登録…」ボタンは自動で消えます。

#### 方法 B：PowerShell から手動で登録・解除する

1. スタートメニューで「PowerShell」を検索し、「Windows PowerShell」を右クリック → **「管理者として実行」**。
2. 展開先フォルダーへ移動してスクリプトを実行します。

~~~powershell
cd "C:\Tools\AurallisCore"
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1
~~~

- **登録を解除（アンインストール）するとき**：

~~~powershell
powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister
~~~

> **ヒント**：仮想ドライバーを使わず、ブラウザや通常アプリの音をそのまま高音質化したい場合は、登録せずに「詳細設定…」→「入力」を **「WASAPIループバック」** へ切り替えて使うこともできます。

### ステップ 4：DAC とフィルターを設定して再生を開始する

1. ウィンドウ左下の **「詳細設定…」** を開き、お使いの DAC に合わせて入出力を設定します。
   - **入力**：通常は **`Aurallis Core 仮想ドライバ`**。
   - **出力方式**：通常は **`Native ASIO`**（ASIO 非対応 DAC のみ WASAPI 排他 / DoP を選択）。
   - **ASIOドライバ出力**：お使いの USB DAC の公式 ASIO ドライバーを選択（見つからないときは左下の **「機器を再検出」**）。
   - **44.1/48kHz系統の設定**（DSD 時）：既定の **`44.1 kHz系に固定`** のままを強く推奨します（FAQ Q1 参照）。
   - **ピーク保護（先読み）**：既定の **ON** のまま（通常区間はビット完全バイパスで劣化なし）。
   - 設定が終わったら右下の **「決定」**（開いたまま反映したいときは **「適用」**）を押します。
2. メイン画面下部の **「サウンドコントロール」** でフォーマット・レート・フィルター・モジュレーターを選びます。
   - **迷ったときの王道おすすめ（DSD256）**：
     - 出力フォーマット：`DSD（1ビット変換）` / DSDレート：`DSD256`
     - 1x フィルター（44.1/48kHz）：`aura-apod-minimax-Min`（精細・王道）または `aura-analog-adaptive-transient`（定常透明＋過渡鮮度）
     - Nx フィルター（88.2kHz～）：`aura-hires-clean-Inter`
     - DSDモジュレーター：`Aurallis7-256-optimized`（軽めが良い場合は `SDM7 High Precision`）
   - **PCM アップサンプリング派のおすすめ**：
     - 出力フォーマット：`PCM（アップサンプリング）` / PCM上限レート：DAC 上限（例：`768 kHz (705.6 / 768)`）
     - 詳細設定の `Baseレートの整数倍を守る`：**ON** / `量子化ビット深度（PCM）`：`32 bit`（24 bit DAC は `24 bit`）
     - マルチビット・ノイズシェーパー：`15th-Order Ultra Shaper (352.8k+)`
3. メイン画面右上の **「高精度デジタルボリューム（dB）」ダイヤル** を確認します（既定 **`-3.0 dB`**）。
   - ダイヤルにカーソルを合わせて **マウスホイール上下**、または **左ドラッグの上下** で **0.1 dB 単位** の繊細な調整ができます（`Shift`＋ホイールで 0.5 dB 刻み、ダブルクリックで `-3.0 dB` に戻ります）。
4. 右下の金色の **「開始」** ボタンを押し、状態バッジが **「入力待機」** になったことを確認します。
5. Qobuz や foobar2000 などのプレーヤー側の出力設定で、ASIO デバイス **「Aurallis Core」** を選んで再生を開始します。
   - **初回再生時はアンプや DAC の音量を十分に絞った状態で**、DAC 本体の表示が意図した DSD / PCM レートに切り替わっていることを確認してください。

---

## よくある質問（FAQ）＆トラブルシューティング

### Q1. DSD512 を選んだのに無音になる（DAC の画面が切り替わらない・音が出ない）
**A.** 多くの USB DAC（ESS / XMOS 搭載機を含む）は、**DSD512 において 44.1 kHz 系（22.5792 MHz）のみ対応** しており、48 kHz 系（24.576 MHz）の DSD512 を送るとエラーを出さずに無音になる仕様があります。
- **`詳細設定…` → `44.1/48kHz系統の設定`** が **`44.1 kHz系に固定`** になっているか確認してください（既定値です）。

### Q2. 「ASIO init failed: No device」などのエラーで開始できない
**A.** 他のアプリが同じ DAC の ASIO ドライバーを占有しているか、USB 接続が一時的に認識されていません。他アプリを停止し、DAC の入力切替・電源を確認してから **`詳細設定…` → `機器を再検出`** を押して選び直してください。

### Q3. 状態表示が「ドライバ使用中」のまま「開始」を押せない
**A.** プレーヤー側が仮想ドライバー `Aurallis Core` を掴んだままになっています。プレーヤー側の再生を止め、必要なら出力先を一度別のデバイスへ切り替えて戻してください。

### Q4. 再生を押してから音が出るまで 1〜3 秒ほど間がある
**A.** 初期バッファ（既定 750 ms）と超長尺リニア位相フィルターの先読み遅延による正常動作です（`aura-sinc-4m-nupols` や `sinc-4m` は 44.1 kHz 入力時で約 3.0 秒）。レスポンス重視の場合は `aura-apod-minimax-Min` や `aura-analog-adaptive-transient` をお選びください。

### Q5. 音切れ・プチノイズが出る（特に DSD512 や `Aurallis7` 使用時）
**A.** `Aurallis7-512-fast` は AVX-512 対応 CPU（Ryzen 7000/9000 等）向けです。AVX2 CPU で DSD512 を使う場合は **`SDM7 High Precision 512x`** / **`SDM7 Balanced 512x`** を、DSD256 を軽くしたい場合は `Aurallis7-256-fast` / `SDM7 High Precision` を選び、必要に応じて `初期バッファ（ms）` を `1000〜1500 ms` へ増やしてください。

### Q6. GPU 設定を ON にしたのに CPU 処理になる / AMD・Intel GPU でも使える？
**A.** NVIDIA CUDA および AMD Radeon（RDNA2+）・Intel Arc B・旧 GeForce の OpenCL FP64 に対応しています。GPU は超長尺 FFT FIR（`aura-sinc-4m-nupols` / `sinc-256k〜4m` / `casc-sinc-sharp-xl*`）や異系列変換で動作し、標準タップ系（`aura-apod-*` / `aura-dpss-*` / `aura-analog-*`）は CPU 単体でも 55x〜86x 実時間で高速動作するため自動で CPU 実行されます。

### Q7. 不具合が起きたとき、どうやって報告すればいい？
**A.** **必ず変換を「停止」した状態** でウィンドウ左下の **「診断レポートを保存」** を押してください。環境・設定・**DAC の全対応レート診断結果**・直近ログが 1 つのファイル（`logs\AurallisCore-diag-*.txt`）に保存されますので、GitHub Issue へそのまま添付してください。

### Q8. アップデート方法とアンインストール方法
- **アップデート**：音楽プレーヤーと Aurallis Core をどちらも終了し、新しい ZIP の中身を同じフォルダーへ上書きしてください。設定と仮想ドライバー登録はそのまま引き継がれます。
- **アンインストール**：管理者 PowerShell で `powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister` を実行して仮想ドライバーの登録を解除したあと、展開フォルダーを削除してください（設定ファイルは `%LOCALAPPDATA%\AurallisCore\settings.xml` に保存されています）。

---

## 開発者支援（BOOTH）

**Aurallis Core** は GNU GPLv3 の下で全フィルター・全モジュレーター・GPU 機能を完全無料・オープンソースとして公開しています。

もし日々のリスニングで気に入っていただけた場合、**BOOTH** からの任意のご支援は今後の新フィルター研究・実機 DAC 互換性検証・機能改善の大きな励みになります。

- **BOOTH（開発者支援ページ）**：https://hamu-aurallis.booth.pm/

アプリ内の **「詳細設定…」→「About（バージョン・開発者支援）」** タブからもいつでも開くことができます。

---

## ソースからのビルドとライセンス・商標表記

~~~powershell
powershell -ExecutionPolicy Bypass -File .\Build.ps1
~~~

- 本ソフトウェアは **GNU General Public License v3.0（GPLv3）** の下で配布されます（[LICENSE](LICENSE) / [COPYING.txt](COPYING.txt)）。
- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH.
- **DSD** is a registered trademark of Sony Group Corporation.
