========================================================================
Aurallis Core 1.3.0  はじめに（導入・操作・トラブル対処ガイド）
========================================================================

内蔵のダイレクト FP64 音楽プレーヤー（PLAYER タブ）による直接再生、または
Qobuz・foobar2000 などの外部音楽プレーヤーから仮想 ASIO ドライバ／WASAPI
ループバック経由でステレオ PCM を受け取り、全段 FP64（64-bit 浮動小数点）
Pre-DSP（12 バンド PEQ・ISO 226 ラウドネス・WAV コンボリューション・
BS2B / ITD クロスフィード・NOS 補償）、出力段アナログモデリング
「Aurallis Organic Engine」、最高品位 DSD 変換（最大 DSD512）または
高精細 PCM アップサンプリング（最大 705.6 / 768 kHz）を行って DAC へ出力する
Windows 向けオープンソース（GPLv3）ソフトです。

  - メイン操作画面     : AurallisCore.exe
  - 変換エンジン本体   : bin\AurallisCoreEngine.exe
  - 仮想ASIOドライバ   : bin\AurallisCoreDriver.dll
  - 詳しい解説         : README.md / FILTER_AND_MODULATOR_GUIDE.md

------------------------------------------------------------------------
1. 動作要件
------------------------------------------------------------------------
- OS  : Windows 11 / 10 64-bit（.NET Framework 4.8 以降）
- CPU : AVX2 / FMA 対応 x64 CPU
        （AVX-512 対応 CPU は Aurallis7 を自動高速化 /
          Intel ハイブリッド CPU は自動で P コア優先＋HighQoS 制御）
- GPU : 任意（NVIDIA CUDA / AMD Radeon RDNA2+・Intel Arc B などの
        OpenCL FP64 対応。非対応環境は自動で CPU 処理）
- DAC : 公式 ASIO ドライバ対応 USB DAC、または WASAPI 排他対応 DAC

------------------------------------------------------------------------
2. はじめての導入手順（4 ステップ）
------------------------------------------------------------------------
[ステップ 1] ZIP を移動しないフォルダーへ展開する
  - 展開前に ZIP を右クリック →「プロパティ」→「許可する」にチェック
    を入れて「OK」を押してから展開すると安全です。
  - C:\Tools\AurallisCore など、あとから移動しない場所へ展開します。

[ステップ 2] 起動して DAC 出力を設定する（詳細設定タブ）
  - 展開先直下の AurallisCore.exe をダブルクリックして起動します。
  - Windows SmartScreen の青い画面が出たら「詳細情報」→「実行」。
  - 下部タブの「詳細設定」を開き、お使いの DAC の「ASIOドライバ出力」
    （または WASAPI / DoP 出力先）を選びます（変更は即時自動保存されます）。
    ※DSD 時の「44.1/48kHz系統の設定」は、多くの DAC で安定動作する
      既定の「44.1 kHz系に固定」のままお使いください。

[ステップ 3] フィルター・音量・Pre-DSP を選ぶ（HOME / PEQ / DSP タブ）
  - HOME の「サウンドコントロール」でフォーマット・フィルター・
    モジュレーターを選びます（再生中のライブ切替にも対応）。
    おすすめ設定（DSD256）:
      1x フィルター  : aura-apod-minimax-Min
                       （または aura-analog-adaptive-transient）
      Nx フィルター  : aura-hires-clean-Inter
      モジュレーター : Aurallis7-256-optimized（AVX2 は Aurallis7-256-AVX2）
      FP64高精度デジタルボリューム:
                       -3.0 dB（-99.0〜0.0 dB、ホイールで 0.5 dB /
                       Shift＋ホイール・上下ドラッグで 0.1 dB 単位調整）
  - 必要に応じて下部「PEQ / DSP」タブから 12 バンド PEQ・ISO 226 ラウドネス・
    WAV コンボリューション・BS2B/ITD クロスフィード・NOS 補償等を設定できます。

[ステップ 4] 再生を開始する
  (方法 A: 内蔵プレーヤー「PLAYER」タブで聴く・仮想ドライバ登録不要)
  1. 下部タブの「PLAYER」を開き、左ペイン「フォルダ」から音楽フォルダーを追加。
  2. WAV / AIFF / DSF / FLAC / MP3 / M4A / WMA / OGG をそのまま再生できます。

  (方法 B: 外部プレーヤーから仮想 ASIO ドライバで聴く・初回のみ登録)
  1. 未登録時は HOME 右下に「仮想ドライバ登録」ボタンが出ます。
     クリックして管理者確認（UAC）で「はい」を押してください。
     ※手動登録・解除は管理者 PowerShell で以下を実行:
       powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1
       powershell -ExecutionPolicy Bypass -File .\Register-Driver.ps1 -Unregister
  2. HOME 右下の「開始」を押して「入力待機」になったら、プレーヤー側の
     ASIO 出力先で「Aurallis Core」を選んで再生してください。
     ※初回再生時はアンプや DAC の音量を絞ってご確認ください。

------------------------------------------------------------------------
3. よくある困りごとと対処
------------------------------------------------------------------------
- DSD512 で無音になる:
    多くの USB DAC は 48 kHz 系 DSD512 (24.576 MHz) に非対応です。
    「詳細設定」タブ →「44.1/48kHz系統の設定」を「44.1 kHz系に固定」に
    してください。
- 「ASIO init failed」や「ドライバ使用中」で開始できない:
    同じ DAC を使っている他アプリ（プレーヤー等）の再生を停止し、
    必要ならプレーヤーの出力先を一度別デバイスへ切り替えて戻します。
    ※内蔵プレーヤーと外部仮想ドライバは排他分離されています。
- 音が出るまで 1〜3 秒ほど間がある:
    初期バッファ（既定 750 ms）と長尺フィルターの先読み遅延による
    正常動作です（419 万タップの aura-sinc-4m-nupols は約 3 秒）。
- 音切れが出る:
    DSD512 で AVX-512 非対応 CPU の場合は「Aurallis7-512-AVX2」または
    「SDM7 High Precision 512x」を選び、「詳細設定」タブの
    「初期バッファ（ms）」を増やしてください。
- 不具合報告（診断レポートの保存）:
    必ず「停止」を押した状態で右下の「診断レポート」をクリックし、
    作成された logs\AurallisCore-diag-*.txt をお送りください。
- 自動アップデート:
    「詳細設定」タブ →「About（アップデート・開発者支援）」から
    GitHub Releases の最新版確認・SHA-256 検証付き自動更新が可能です。

------------------------------------------------------------------------
4. ライセンス・商標表記
------------------------------------------------------------------------
- 本ソフトウェアは GNU General Public License v3.0 (GPLv3) の下で
  配布されます。全文は COPYING.txt を参照してください。
- ASIO is a trademark and software of Steinberg Media Technologies GmbH.
- DSD is a registered trademark of Sony Group Corporation.
