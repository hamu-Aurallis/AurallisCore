# Changelog

All notable changes to **Aurallis Core** are documented here.

## [2.1.1] — 2027-01-02 — Twin Analog VU Meter, Library Search, 50 kHz Extended Spectrum, Persistent Metadata Cache & Critical Bug Fixes (#1, #2)

### 日本語（重要度順）

#### 1. 不具合修正（GitHub Issues #1・#2 および追加報告）
- **内蔵プレーヤー再生時に無音のまま超高速早送りされる不具合を修正（#1）**：`Realtek ASIO` 等の未接続／初期化失敗ドライバ使用時に再接続待機ループへ吸い込まれて曲が高速スキップされる問題を修正。内蔵プレーヤーの初回 DAC オープン失敗時は即座にエラー通知・停止し、再生中の途中切断時のみ再生位置とデコードを凍結したまま安全に再接続待機するよう改善しました。また `AsioWindow` を非表示トップレベルウィンドウへ改め、専用 DAC ASIO ドライバを優先自動選択するよう改善しています。
- **大規模ライブラリの起動時・フォルダ切替時フル再スキャン＆ダブルクリック二重待機を解消（#2）**：永続バイナリキャッシュ `library_cache.bin`（原子的置換書込）と `FindFirstFileExW` 高速差分スキャンを実装。起動直後・フォルダ／プレイリスト切替時にキャッシュから即座に表示し、裏側で差分のみを検証します。フォルダのダブルクリック展開時に不要な再スキャンが走る問題も解消しました。
- **ライブラリ登録フォルダ削除後に残り続け再起動で復活する不具合を修正**：フォルダ削除時にキャッシュスナップショット・表示中一覧・`last_player_folder` を即時クリア＆永続化し、再起動後に削除済みフォルダが復活しないよう修正しました。
- **曲一覧で Hi-Res バッジ有無によりアーティスト名の位置がずれる不具合を修正**：Hi-Res バッジ欄およびフォーマット表記欄を固定タブラー列幅へ統一し、Hi-Res 曲と通常曲が混在してもアーティスト列の縦揃えが 1 px もずれないようにしました。
- **タスクマネージャ表示名の文字化け修正**：リソース定義（`FileDescription`）を `"Aurallis Core"` のみへ整理し、タスクマネージャで正しく「Aurallis Core」と表示されるようにしました。

#### 2. 新機能 ＆ UX 大幅強化
- **Now Playing デュアル・アナログ VU メーター搭載**：曲情報右のアクション行に VU メーター切替ボタンを追加し、曲情報直下のインラインドックで 32 バンド OLED スペアナと排他切替表示できるようになりました。IEC 60268-17（300 ms）準拠の線形整流積分＋角度空間 2 次ばね減衰バリスティクス（-20 VU 以下の微小音量域や一時停止時も段差ゼロで滑らかに動作）を備え、`詳細設定 → 外観・言語 → VU メーターの文字盤` から **`テーマに連動（標準）`** / **`オブシディアン黒`** / **`温白色クラシック`** を選択できます。
- **ライブラリ展開式検索バー（日本語 IME・全フォルダ横断対応）**：ライブラリ上部にコンパクトな検索バー（`Ctrl+F` 対応）を新設。クリックで下方へ展開し、検索対象フィルタ（`すべて` / `曲名` / `アーティスト` / `アルバム` / `フォルダ`）、登録済み全フォルダ横断検索（未キャッシュフォルダのバックグラウンド自動インデックス付き）、`検索` ボタンを表示します。`Enter` で確定して元の高さへ自動収納します。
- **スペクトラムアナライザ 50 kHz 広帯域表示設定**：`詳細設定 → 外観・言語 → スペアナ表示帯域` に **`広帯域（〜50 kHz · Hi-Res）`**（再生中ライブ切替対応）を追加。50 kHz 設定時は左 2/3（21 バンド）を `24 Hz〜20 kHz`、右 1/3（11 バンド）を `20 kHz〜50 kHz` に割り当てる 2 区間対数スケール＋4096 点 FFT（192 kHz 上限）＋ナイキスト保護で超高帯域を広々と正確に可視化します。
- **Player / 外部入力（ASIO 入力）のサイドバー統合＆視認性向上**：サイドバー最上部に `[Player | ASIO 入力]` 切替・テーマ切替・動作ステータス・アクションボタンを統合（旧左下の重複欄を廃止）。Player モード時は「外部入力を開始」を廃止して再生中のみ「停止」を表示、ASIO 入力時は「外部入力を開始」へ表記統一し、稼働中はモード切替をグレーアウトロック。外部入力モード選択時は `Now Playing`・`ライブラリ`・フォルダ一覧・下部再生バーをグレーアウト無効化します。
- **Now Playing 同期歌詞のジャケット中央完全整列 ＆ 文字サイズ設定**：再生中の歌詞行が 1 行目から曲終わりの最終行まで常に「スペアナ／VU 非表示時のジャケット中央高さ」に完全整列するよう修正（ドック開閉でも上下にずれません）。さらに `詳細設定 → 外観・言語` に **`歌詞の文字サイズ`**（`小` / `標準` / `大` / `特大`）を追加しました。

---

### English (Ordered by Impact)

#### 1. Bug Fixes (GitHub Issues #1, #2 & User Reports)
- **Fixed Silent Fast-Forward on Built-In Player Startup Failure (#1)**: Prevented `auto_reconnect` from swallowing initial DAC open failures (such as unconnected `Realtek ASIO`), which previously caused the player reader to spin silently through tracks at ~46× speed. Initial open failures now surface a clear error immediately, while mid-playback disconnects freeze playback position and decoding safely until reconnected. Upgraded `AsioWindow` to a hidden top-level window and prioritized dedicated DAC ASIO drivers over generic wrappers.
- **Eliminated Full Rescans on Startup & Folder Double-Click Stalls (#2)**: Added a persistent binary metadata cache (`library_cache.bin`, atomic writes) with fast `FindFirstFileExW` incremental delta scanning for instant startup, instant folder/playlist switching, and zero redundant rescans when double-clicking folders in the tree.
- **Fixed Deleted Library Folders Persisting & Reappearing on Restart**: Deleting a root folder now removes its cache snapshot, cancels in-flight scans, clears displayed tracks/albums/artists, and clears `last_player_folder` so deleted folders stay gone after restart.
- **Fixed Track List Artist Column Misalignment**: Reserved fixed tabular widths for the `Hi-Res` badge and format string in the Tracks view so artist names align identically across Hi-Res and standard-resolution tracks.
- **Fixed Task Manager Display Name**: Cleaned `FileDescription` in `app.rc` to `"Aurallis Core"` so Task Manager no longer displays a mojibake UTF-8 em-dash.

#### 2. New Features & UX Improvements
- **Now Playing Twin Analog VU Meter**: Added an inline Twin Analog VU Meter toggle alongside the 32-band OLED spectrum below track info in Now Playing, featuring continuous angle-space IEC 60268-17 (300 ms) damped needle ballistics (silky smooth below `-20 VU` and smooth return on pause), peak-hold dot, and peak LED. Configurable under `Settings → Appearance & Language → VU Meter Dial Face` with **`Follow App Theme (Default)`**, **`Obsidian Dark`**, and **`Warm Ivory Classic`**.
- **Expandable Library Search Bar (Japanese IME & Cross-Folder Auto-Indexing)**: Added a compact top search bar (`Ctrl+F`) that expands downward on click to reveal scope pills (`All / Title / Artist / Album / Folder`), cross-folder toggle (with automatic background indexing of uncached root folders), and a `Search` button, collapsing back on `Enter`.
- **Extended 50 kHz FFT Spectrum Range**: Added `Spectrum Range` (`Standard 20 kHz` / `Extended 50 kHz · Hi-Res`, live-switchable) under `Settings → Appearance & Language`, backed by a desktop 4096-point FFT (192 kHz analysis ceiling), Nyquist protection for 44.1/48 kHz sources, and a 2-zone logarithmic axis placing `20 kHz` at 2/3 width for a wide `20–50 kHz` ultrasonic display.
- **Unified Top-Sidebar Source & Engine Card**: Consolidated `[Player | ASIO Input]`, theme toggle, live status, and action button at the top of the sidebar (removing the old bottom card). Player mode hides the external-input start button and shows `Stop` only while playing; ASIO mode displays `Start External Input`; switching modes is locked while active; and External Input mode greys out and disables `Now Playing`, `Library`, the sidebar browser, and the bottom playback bar.
- **Now Playing Lyrics Centering & Font Size Setting**: Fixed synced lyrics vertical anchoring to the non-dock artwork center all the way through the final line (never shifting when toggling Spectrum or VU), and added **`Lyrics Font Size`** (`Small / Standard / Large / Extra Large`) under `Settings → Appearance & Language`.

---

## [2.1.0] — 2026-12-29 — UI Craft Redesign (Sidebar Layout, Material Symbols, List-Detail Settings, Airy Sky Light Mode) & 60/120Hz Playback Freeze Fix

### 日本語（重要度順）

#### 1. ネイティブ GPU UI 全面ブラッシュアップ（サイドバー刷新・Material Symbols・設定刷新・ライトモード改善）
- **左サイドバー＋下部フルワイド・トランスポートバー構成へ刷新**：左上の冗長なアプリアイコン・ソフト名・バージョン表示を廃止して `Player | ASIO 入力` 切替とテーマ切替ボタンを最上部へすっきり配置し、選択中タブは Fluent 2 準拠の左ゴールドピルで視認性を高めました（バージョン表示は `詳細設定 → About` へ集約）。
- **Material Symbols 準拠ベクターアイコン統一**：全ナビゲーション・ツールバー・コントロールのアイコンを Direct2D による 24×24 角丸ストロークの Material Symbols 準拠デザインへ全面刷新しました。
- **詳細設定を Material 3 List-Detail 構成へ刷新**：左カテゴリレール（`オーディオ入出力` / `DSP・エンジン` / `再生・ライブラリ` / `外観・言語`）＋右スクロール対応 Fluent 2 横並びグループ行＋`互換性・詳細オプション` アコーディオンへ整理し、見通しと操作性を大幅に改善しました。
- **Airy Sky ライトモード ＆ Now Playing の洗練**：ライトモード背景を Android 版と統一感のある淡い朝空グラデーション＋すりガラス調サーフェスへ刷新。Now Playing 表示中は下部バー左の曲情報・重複ハートを自動非表示化して情報重複を解消し、ジャケットぼかし背景グラデーションを強化しました（ライトモード時も Now Playing のみ白背景＋ジャケットグラデーションを採用）。
- **下部バー曲情報＆アルバム単位再生キュー**：左下ミニトラック表示を「曲名／アルバム名／アーティスト名」の 3 行構成へ整理し（出力フォーマット重複を削除）、フォルダ再生時のキュー投入を「フォルダ全曲」から「選択中アルバムの曲のみ」へ改善しました（プレイリスト再生時はプレイリスト全曲を維持）。

#### 2. 60Hz / 120Hz 環境での再生時クリック不能フリーズの根本修正 ＆ 診断レポート強化
- **再生開始後にマウスクリックが反応しなくなる不具合を修正**：`WM_FRAME_TICK` で入力キュー（`QS_MOUSEBUTTON | QS_KEY`）を最優先処理し、`FramePacer` へ毎フレーム最小アイドル間隔（`2 ms`）および `DwmFlush()` 即時返却スピン検知＋モニター Hz 上限キャップ付き高精度 WaitableTimer フォールバックを導入。さらに再生中の `@pos` / `@speed` / `@norm` 受信時に発生していた同期 `Present1(1, 0)` の二重実行を廃止し、`WM_CAPTURECHANGED` / `WM_CANCELMODE` でのドラッグ状態安全リセットを追加しました。
- **診断レポートへ UI / 描画 / FramePacer 診断ログを追加**：`詳細設定 → 診断レポート` で出力されるレポートに GPU アダプター・DirectComposition・DPI・DWM リフレッシュレート・`FramePacer` 統計・`Present1` 実測時間・ストール回数・直近描画イベントログを自動記載するようにしました。

#### 3. その他の修正・改善
- **仮想 ASIO「ドライバ使用中」警告の自動復帰修正**：Roon 等の外部プレーヤー停止後も共有メモリ解放タイミングのずれで「ドライバ使用中」表示が残り続ける不具合を、停止中の軽量ポーリングおよびウィンドウ復帰時の自動再確認で解消しました。
- **共通 DSP コア（`Aurallis Core DSP`）同期維持**：ネイティブ ALAC デコーダー（`alac_decoder.hpp`）を含む共通 DSP コアを Android 版と SHA-256 完全一致で同期しています。

---

### English (Ordered by Impact)

#### 1. Native GPU UI Craft Redesign (Sidebar Navigation, Material Symbols, List-Detail Settings & Airy Sky Light Mode)
- **Cleaner Sidebar & Full-Width Bottom Transport Bar**: Removed redundant top-left app icon, title, and version header from the sidebar (version info is consolidated under `Settings → About`), placed the `Player | ASIO Input` mode switcher and theme toggle cleanly at the top, and added Fluent 2-style left gold active pills.
- **Unified Material Symbols Vector Iconography**: Replaced legacy glyphs across navigation and controls with custom 24×24 rounded-stroke Direct2D vector icons following Material Symbols Rounded proportions.
- **Material 3 List-Detail Settings Overhaul**: Redesigned `Settings` with a left category rail (`Audio I/O`, `DSP & Engine`, `Playback & Library`, `Appearance & Language`), right-side scrollable Fluent 2 horizontal grouped rows, and a collapsible `Compatibility & Advanced` accordion.
- **Airy Sky Light Mode & Refined Now Playing**: Updated Light Mode to a soft pastel sky gradient with translucent frosted surfaces matching Aurallis Core for Android. Eliminated Now Playing metadata duplication by automatically hiding the bottom-left mini-track and duplicate heart while on Now Playing, and strengthened the ambient album-art gradient (including a clean white base + vivid album-art gradient in Light Mode).
- **3-Line Mini-Track Info & Album-Scoped Queue**: Updated the bottom-left track readout to Title / Album / Artist (removing redundant output format text), and changed folder playback to enqueue only the selected album's tracks instead of dumping the entire folder (playlist playback continues to enqueue the full playlist).

#### 2. Root-Cause Fix for 60Hz / 120Hz Playback Click-Freeze & Render Diagnostics
- **Fixed Mouse Click Unresponsiveness During Playback**: Prioritized pending mouse/keyboard messages (`QS_MOUSEBUTTON | QS_KEY`) ahead of frame ticks, moved `AcknowledgeTick()` after `OnAnimTick()`, added a `2 ms` minimum idle gap plus fast-return `DwmFlush()` spin detection with a monitor-Hz-capped waitable-timer fallback in `FramePacer`, eliminated duplicate synchronous `Present1(1, 0)` calls during `@pos`/`@speed`/`@norm` bursts, and added `WM_CAPTURECHANGED` / `WM_CANCELMODE` drag-state resets.
- **UI / Rendering / FramePacer Diagnostics in Diagnostic Reports**: Automatically appends GPU adapter, DirectComposition, DPI, DWM refresh rate, `FramePacer` timing/fallback stats, `Present1` stall counters, and recent render events to exported diagnostic reports.

#### 3. Other Fixes & Improvements
- **Virtual ASIO "Driver In Use" Auto-Recovery**: Fixed an issue where the "Driver in use" warning stayed stuck after external players like Roon released the shared memory; the UI now automatically re-polls while idle and on window activation.
- **Unified DSP Core Parity**: Maintains 100% SHA-256 parity with `Aurallis Core DSP` (including native `alac_decoder.hpp`) shared with Aurallis Core for Android.

---

## [2.0.0] — 2026-12-28 — Native C++20 GPU UI, End-to-End 106-bit DSP, Built-In Player v2 & Easy/Advanced UX Overhaul

### 日本語（重要度順）

#### 1. 依存ゼロの完全ネイティブ C++20 GPU 支援 UI へ全面刷新
- 従来の WinForms（.NET / GDI+）を廃止し、**`Direct3D 11` + `Direct2D 1.1` + `DirectWrite` + `DirectComposition`** によるネイティブ C++20 UI へ全面刷新しました（**.NET Framework 不要**・領域別 GPU オフスクリーンキャッシュ＋部分ダーティ矩形更新 `Present1` で 4K 150% DPI でも定常描画 **0.3〜0.5 ms**）。
- **ダークモード ＆ ライトモード（フロストホワイト＆パステル配色）** の即時切替（ヘッダー右上／詳細設定）、VRR 有機 EL 向け **60 / 75 / 90 / 120 / 144 fps** VSync 同期フレームレート切替、Android 版共通アプリロゴ（`aurallis.ico`）、ネイティブ WinHTTP + CNG SHA-256 自動アップデートを搭載。

#### 2. 全段 106-bit Double-Double（`DD106`）DSP パイプライン ＆ 8M / 16M 超長タップ NUPOLS
- **`aura-wta-4m-106bit` / `aura-wta-8m-106bit` / `aura-wta-16m-106bit`**（最大 1,677 万タップ・イメージ抑圧 `-260 dB`・SoA AVX-512/AVX2 FFT・CUDA PTX / OpenCL 106-bit FDL GPU オフロード・後段 `DoubleRate::run_dd` まで 53-bit 丸めゼロ）および **`aura-sinc-8m-nupols` / `aura-sinc-16m-nupols`** を新設。
- 詳細設定から **`64-bit FP64` / `106-bit Double-Double` Pre-DSP** を再生中も 12 ms クロスフェードでライブ切替可能。`aura-wta-*-106bit` 併用時は入力から変調器直前まで切れ目のない **`106-bit FULL`** 直結動作となり、SIGNAL PATH / ボリューム表記も `106-bit` へ自動連動します。

#### 3. 内蔵音楽プレーヤー（`Aurallis Core Player`）の大幅進化
- **全画面 Now Playing（50:50 中央分割）＆ 同期歌詞エンジン**：下部ミニプレーヤーからジャケットブラー背景の Now Playing を展開。ローカル `.lrc` → 埋め込み歌詞 → LRCLIB 自動取得（TV サイズ除外・60〜240 fps 滑らか追従・行クリックシーク）、波形ボタンでの 32 バンド OLED スペアナ展開、再生リストのドラッグ＆ドロップ並び替えに対応。
- **真の 0 サンプル・ギャップレス再生**（曲終了 15 秒前先行オープン・同一レート無切断遷移、既定 ON）、**外部 `.cue` ＆ FLAC 埋め込み `CUESHEET` 区間再生**（分割 FLAC 誤展開防止ガード付き）、**`.dff` (DSDIFF) ネイティブ再生**（`-220 dB` 級 Byte-LUT SIMD `DsdDecimator64` ＆ 緑色 `DSD` バッジ）、**ネイティブ FP64 FLAC デコード**（`dr_flac` による `int32 → FP64` ビット完全展開）。
- **お気に入り（`♥`）**・プレイリスト管理（作成／名称変更／削除／並び替え／M3U）・2 カラムアルバム詳細・ジャケット拡大縮小・ビットレート表示・**`????` 破損タグ自動修復**、および HOME 統合 **ITU-R BS.1770-4 ラウドネス正規化**（曲ごと／常時・横向き `-23〜-10 LUFS` シークバー）を搭載。

#### 4. 初心者向け分かりやすさ改善（「かんたん / 高度」切替・`ⓘ` インフォ・使い方ガイド）
- `サウンドコントロール` 上部に **「かんたん」／「高度」** 切替を新設。「かんたん」時は出力フォーマット＋**システム負荷（低・中・高、高設定既定 `aurallis7-256-avx2`）× 音の傾向プリセット（4 種）** から一括最適設定でき、Organic Engine もアンプタイプ（`300B 真空管アンプ風` / `KT88 パワー真空管アンプ風` / `純A級半導体アンプ風`）と強度のみの簡素な構成になります。
- HOME 各所および選択中 1x/Nx フィルター・モジュレーター／シェーパーへ **`ⓘ` インフォボタン**（スクロール対応ポップアップ）を配置し、ドロップダウン右側に **ひとこと説明**、詳細設定上部に 4 タブ構成の **「使い方ガイド」** を追加しました。

#### 5. 共通 DSP コア統一 ＆ 音質・モジュレーター・空間 / アナログ処理の全面強化
- **Windows / Android 共通 DSP コア（`Aurallis Core DSP`）完全統一**（26 共通ファイル＋`dr_flac` の SHA-256 バイト完全一致）。
- **Aurallis Spatial Engine v2**（無着色 FP64 LCR＋360° 空間オーディオ・6 プリセット＋外部 BRIR・音場図・6 ロータリーノブ）を `PEQ / DSP` へ統合。
- **Aurallis Organic Engine 全レート対応 ＆ 強度 3 段階 ＆ リレー無音ディップ**：`44.1〜96 kHz` PCM でも内部 4×/8× 直線位相 OS（`> 210 dB`）で動作。強度 3 段階（`標準 / 強 / 超強`）およびライブ ON/OFF 時の約 70 ms クリックレス無音ディップを追加。
- **デクランプ Matched Biquad64 PEQ**（`44.1 / 48 kHz` 高域クランピングを Orfanidis/Vicanek 設計で解消・数値ダブルクリック入力・プリセット名称変更・種別ドロップダウン）。
- **新モジュレーター・シェーパー・フィルター強化**：2 次 Volterra ISI ＆ SCF OOB 最適化 **`Aurallis7-256/512-AKM*`**、9 次 NTF **`SDM9`**（`sdm9-balanced`: DSD256 DR20 `246.93 dB` / `sdm9-precision-512`）、PCM 用 **`shaper-aurallis`**（OOB `-6.04 dB` 低減）＆ **`shaper-r2r`**（ゼロクロス 47% 削減）、**`aura-analog-adaptive-transient`** のゼロ位相 HPSS 調波保護（高域ポンピング `2.104 dB → 0.00157 dB` 解消）。

#### 6. 安定性・入出力・不具合修正
- **長タップ（8M / 16M）再生中途中停止 ＆ 曲遷移グリッチ修正**：`finish_streaming()` / `finish_pcm_streaming()` の逐次ドレイン化により出力キュー溢れを根絶、`ASIO input ring overflow` 時の自動復旧・`NonuniformFir` キャッシュ化を実装。
- **DAC ハードウェア消費クロック直結スペアナ同期**（最大 23.8 秒遅延まで完全追従）、**WASAPI 入力デバイス選択**（再生ループバック＋物理録音入力 `eCapture`）、診断レポートへの直近エンジンログ自動添付を追加。

---

### English (Ordered by Impact)

#### 1. Zero-Dependency Native C++20 GPU-Accelerated UI Overhaul
- Replaced legacy WinForms (.NET / GDI+) with a pure native C++20 UI built on **`Direct3D 11` + `Direct2D 1.1` + `DirectWrite` + `DirectComposition`** (**no .NET runtime required**; per-region GPU offscreen bitmap caching and partial dirty-rect `Present1` deliver **0.3–0.5 ms** steady-state redraws at 4K 150% DPI).
- Added live **Dark Mode & Luminous Pastel Light Mode**, VSync-paced **60 / 75 / 90 / 120 / 144 fps** frame rate selection for VRR OLED monitors, unified application branding (`aurallis.ico`), and native WinHTTP + CNG SHA-256 GitHub Releases auto-update.

#### 2. End-to-End 106-Bit Double-Double (`DD106`) DSP Pipeline & 8M / 16M-Tap NUPOLS
- Added **`aura-wta-4m-106bit` / `aura-wta-8m-106bit` / `aura-wta-16m-106bit`** (up to 16.77M taps, `-260 dB` image rejection, SoA AVX-512/AVX2 FFT, CUDA PTX & OpenCL 106-bit FDL GPU offload, zero 53-bit rounding through `DoubleRate::run_dd`) and **`aura-sinc-8m-nupols` / `aura-sinc-16m-nupols`**.
- Added live-switchable **`64-bit FP64` / `106-bit Double-Double` Pre-DSP** (12 ms crossfade) that feeds directly into `aura-wta-*-106bit` for an unbroken **`106-bit FULL`** pipeline with synced `SIGNAL PATH` and `106-bit` digital volume indicators.

#### 3. Built-In `Aurallis Core Player` v2
- **Fullscreen Now Playing (50:50 Centered Split) & Synced Lyrics**: Blurred artwork backdrop, inline 32-band OLED spectrum toggle, drag-and-drop queue reordering, and automatic synced lyrics (local `.lrc` → embedded → LRCLIB with TV-size rejection and click-to-seek).
- **True 0-Sample Gapless Playback** (pre-opens next track 15 s early for seamless same-rate transitions, ON by default), **External `.cue` & Embedded FLAC `CUESHEET`** support (with split-FLAC CUESHEET guard), native **`.dff` (DSDIFF)** playback via `-220 dB` Byte-LUT SIMD `DsdDecimator64` with green `DSD` badge, and bit-exact native **`dr_flac` → FP64** FLAC decoding.
- **Favorites (`♥`)**, full playlist management (`M3U/M3U8`), 2-column Album Detail view, cover-art zoom, live bitrate readout, automatic **`????` corrupted-tag healing**, and HOME-integrated **ITU-R BS.1770-4 Loudness Normalization** (Per-Track / Always, `-23..-10 LUFS`).

#### 4. Beginner-Friendly UX (`Easy / Advanced` Mode, `ⓘ` Info Popups & Usage Guide)
- Added an **`Easy / Advanced`** toggle at the top of Sound Control: `Easy` mode configures filters and modulators automatically from **System Load (`Low / Mid / High`, with `aurallis7-256-avx2` default for High)** × **4 Sound Style Presets** and simplifies Organic Engine to friendly Amp Type names + Strength only.
- Added inline **`ⓘ` info buttons** with scrollable popups across HOME and active filters/modulators, one-line dropdown hints on every filter/modulator entry, and a 4-tab **Usage Guide** inside `Settings`.

#### 5. Unified DSP Core & Audio Quality Phase 2
- Unified the shared DSP core (**`Aurallis Core DSP`**) byte-for-byte with Aurallis Core for Android.
- Integrated **Aurallis Spatial Engine v2** (uncolored FP64 LCR + 360° spatializer, 6 presets, external BRIR, stage visual, 6 knobs) into `PEQ / DSP`.
- Upgraded **Aurallis Organic Engine** with automatic 4×/8× `> 210 dB` oversampling for `< 176.4 kHz` PCM (all-rate support), **3-step Strength** (`Standard / Strong / Ultra`), and a 70 ms clickless relay dip on live ON/OFF.
- Upgraded 12-band PEQ to **de-cramped Orfanidis/Vicanek Matched Biquad64** with double-click numeric entry, preset renaming, and dropdown filter-type selector.
- Added **`Aurallis7-256/512-AKM*`** (2nd-order Volterra ISI & SCF OOB optimization), 9th-order **`SDM9`** (`sdm9-balanced`: `246.93 dB` DR20 at DSD256 / `sdm9-precision-512`), PCM **`shaper-aurallis`** (`-6.04 dB` OOB reduction) & **`shaper-r2r`** (47% fewer zero-crossings), and zero-phase HPSS tonal protection for **`aura-analog-adaptive-transient`** (`2.104 dB → 0.00157 dB` attack error).

#### 6. Stability, I/O & QoL Fixes
- Fixed long-tap (`8M/16M`) mid-track stops and track-transition glitches via chunked `finish_streaming()` draining, automatic `ASIO input ring overflow` recovery, and `NonuniformFir` caching.
- Added hardware-clock-synchronized spectrum timing (accurate up to 23.8 s filter latency), selectable **WASAPI Playback Loopback & Capture (`eCapture`) Input Devices**, and automatic recent engine-log attachment in diagnostic reports.

---

## [1.3.0] — Aurallis Organic Engine (64-bit FP64 Output-Stage Analog Modeling & HOME Deck)

### English
- **Aurallis Organic Engine (`HOME` → `Sound Control` integrated deck)**:
  - Added a 64-bit FP64 series output-stage analog modeling engine running at the 16× oversampled grid (`705.6 / 768 kHz` for DSD, `>= 176.4 kHz` for PCM; bit-exact bypass when OFF or on `< 176.4 kHz` PCM, clickless 20 ms live ramps).
  - Features a 4-stage $C^\infty$ physical chain: series Class-A output stage with 2-pole Miller HF IMD protection, SET/oriented-core low-mid magnetic saturation (30–400 Hz, monotonic `H2 > H3 > H4 > H5`), auto-level-compensated cathode/B+ micro-dynamics (`±0.02 dB` unity gain), and toggleable Cytomic TPT SVF **Analog Voicing** (`Voicing` / strict `0.00 dB` `Flat FR`).
  - **Three Output Stage Topologies**:
    - `aura-tube-warm` (Warm SET triode tube — lush H2 warmth and silky vocals)
    - `aura-tube-rich` (Class-A power tube + heavy iron core — dense 3D body and punch)
    - `aura-classa-pure` (Discrete pure Class-A solid-state — ultra-low IMD, airy clarity)
  - Verified `< -300 dBFS` 8-phase aliasing (`-308.08 dBFS` at 768 kHz MAX / `-302.99 dBFS` at 384 kHz MAX), `-112 dBFS` CCIF 19+20 kHz IMD, and virtually zero real-time overhead on DSD512 (`2.55× → 2.56×`).
- **Tactile HOME Deck UI**:
  - Embedded directly inside `Sound Control` with master one-click `ON/OFF` power switch, power-linked `Voicing / Flat FR` toggle (auto-locked flat when OFF and restores prior preference on ON), topology-linked vector visuals (`SET` 300B tube / `POWER` KT88 tube / `CLASS A` discrete heatsink module), and 3 machined rotary knobs (`TUBE/IRON/H2↔H3` or `BIAS/BODY/H2↔H3`) with green sweet-spot guides and double-click optimal reset.

### 日本語
- **Aurallis Organic Engine（64-bit FP64 出力段アナログモデリング）を新搭載**：
  - 既存 FP64 アップサンプリング経路の 16× グリッド（DSD 時 `705.6 / 768 kHz`、PCM 時 `176.4 kHz` 以上）で動作する直列 $C^\infty$ 出力段モデルを実装しました（OFF 時および `176.4 kHz` 未満 PCM はビット完全バイパス、再生中のライブ切替・調整は 20 ms クリックレス）。
  - 2 次ミラー容量高域保護により高域の混変調（SMPTE / CCIF IMD）を抑えつつ、30〜400 Hz の出力トランス磁気飽和・有機的な H2/H3 密度・ユニティゲイン補償付きカソード／B+ 電源呼吸・ON/OFF 可能な微細アナログ質感（Cytomic TPT SVF、OFF 時は線形周波数特性 0.00 dB 完全フラット）を実現しています。
  - **3 つの出力段トポロジー**：
    - `aura-tube-warm（艶・温かみ）`：直熱三極管 SET 真空管風
    - `aura-tube-rich（太さ・立体感）`：A級パワー真空管＋大型鉄芯トランス風
    - `aura-classa-pure（純A級・高透明）`：ディスクリート純A級半導体アンプ風
  - 8 位相エイリアシング **`-308.08 dBFS`**（768 kHz MAX）・CCIF 19+20 kHz 混変調 **`-112.17 dBFS`**・DSD512 変換速度低下ゼロ（`2.55× → 2.56×`）を達成。
- **HOME 統合デッキ UI**：
  - `サウンドコントロール` 右下に一括 ON/OFF 電源スイッチ・電源連動の `質感 ON / フラット` 切替（OFF 時はフラット固定＆操作ロック、再 ON 時に直前設定を自動復帰）・トポロジー連動ビジュアル（`SET` 300B 管 / `POWER` パワー管 / `CLASS A` 純A級半導体）・推奨範囲ガイド＆ダブルクリック最適値リセット付き精密ロータリーノブ 3 基を統合しました。

---

## [1.2.6] — Native ASIO DSD Playback Hardening, Compatibility Options & Output Mode Switch Fix

### English
- **Native ASIO DSD Playback Hardening**:
  - Strictly verifies `kAsioSetIoFormat` transitions (`FormatType == kASIODSDFormat` + `kAsioGetIoFormat` read-back) and re-checks `getChannelInfo()` after `createBuffers()` to automatically follow drivers whose DSD sample type (`LSB1`/`MSB1`) settles after buffer allocation.
  - Added ~70 ms of pure DSD silence pre-roll (`0x69`/`0x96`, excluded from underrun counts) immediately after `start()` so discrete 1-bit DACs and XMOS receivers lock cleanly before audio begins.
  - Restores `kASIOPCMFormat` on clean teardown, expands startup & `--diagnose` telemetry (`min/max/gran`, `ms/buf`, `ch0/1 type`, `outFmt`/`getFmt`), and warns when bit-unit buffer duration is unusually short (`< 0.35 ms`).
- **Native ASIO DSD Compatibility Options (`Settings` & CLI)**:
  - Added **`ASIO Native DSD Bit Order (Compat)`** (`--asio-dsd-order`: `auto`, `msb1`, `lsb1`, `msb1-bswap32`, `lsb1-bswap32`) and **`ASIO DSD Buffer Units (Compat)`** (`--asio-units`: `bits`, `bytes`) in **Settings → I/O & Format Details** (active in DSD + Native ASIO mode) and included them in diagnostic reports.
- **Bug Fix — Output Mode Switch (`Native ASIO` ↔ `DoP / WASAPI`)**:
  - Fixed an issue where switching Output Mode from `Native ASIO` to `WASAPI Exclusive DoP` or `WASAPI PCM` overwrote the WASAPI output endpoint with the previously selected ASIO driver name (`WASAPI endpoint not found`). Existing affected configurations are also automatically healed on load.

### 日本語
- **Native ASIO DSD 再生の堅牢化**：
  - `kAsioSetIoFormat` 呼び出し後の `FormatType == kASIODSDFormat` 確認と `kAsioGetIoFormat` 読み戻し検証を追加し、`createBuffers()` 後の `getChannelInfo()` 再確認によってバッファ生成後に `LSB1`/`MSB1` 申告が変化するドライバへ自動追従するようにしました。
  - 再生開始（`start()`）直後に約 70 ms の純粋な DSD 無音プリロール（`0x69`/`0x96`・アンダーラン非加算）を送出し、ディスクリート 1-bit DAC や XMOS レシーバーのロック安定性を向上させました。
  - 終了時の `kASIOPCMFormat` 復帰、開始ログおよび `--diagnose` 出力の拡張（`min/max/gran`・`ms/buf`・`ch0/1 type`・`outFmt`/`getFmt`）、異常短バッファ（`< 0.35 ms`）時の `--asio-units bytes` 案内を追加しました。
- **Native ASIO DSD 互換性オプション（詳細設定 UI & CLI）**：
  - **`詳細設定 → 入出力・フォーマット詳細`** に **`ASIO Native DSD ビット配列（互換設定）`**（`--asio-dsd-order`: `auto` / `msb1` / `lsb1` / `msb1-bswap32` / `lsb1-bswap32`）および **`ASIO DSD バッファ単位（互換設定）`**（`--asio-units`: `bits` / `bytes`）を追加しました（DSD＋Native ASIO 時のみ有効・診断レポート出力対応）。
- **不具合修正 — 出力方式切替時の WASAPI 出力先上書き**：
  - `Native ASIO` から `WASAPI排他 DoP` / `WASAPI PCM` へ切り替えた際に旧 ASIO ドライバ名が WASAPI 出力先へ誤保存されて `WASAPI endpoint not found` となる不具合を修正しました（既に該当状態となった設定ファイルも読み込み時に自動修復されます）。

---

## [1.2.5] — Aurallis7 Multi-Core Acceleration, Unlimited Folder Tracks & Responsive Player Layout

### English
- **Aurallis7 Multi-Core Acceleration (`Settings` → `Aurallis7 Multi-Core Acceleration`)**:
  - Added opt-in **100% unmodified parity-matched segment-parallel trellis modulation** (`OFF [Default, sequential]` / `4 Threads` / `6 Threads` / `8 Threads`), keeping the default sequential path bit-identical while roughly doubling DSD512 throughput when enabled (e.g., `Aurallis7-512-super` `0.96x → 2.05–2.11x`, `Aurallis7-512-avx2` `1.41x → 2.34x`, `Aurallis7-512-isi` `0.93x → 1.97x` on 6 threads with 0 overload resets).
  - Unlike re-quantized parallel schemes, every emitted bit is 100% raw 7th-order `Aurallis7` trellis output spliced at an exact parity-matched boundary (`diff_rms -165 to -167 dBFS`). Enabling multi-core acceleration also unlocks `Aurallis7-512-super`, `Aurallis7-512-isi`, and `Aurallis7-512-fast` for DSD512.
  - **Smooth Spectrum & Playback Hardening**: Decoupled spectrum FFT delivery from 250 ms parallel segment bursts using an audio-time FIFO at a steady 40 Hz cadence with segment-latency compensation, established a clean thread priority hierarchy (Audio > DWM > UI > Parallel Trellis > Background), optimized `SpectrumAnalyzerPanel` with static OLED background & brush caching at 60 fps, and added automatic `PCM backlog` recovery with 18 ms seamless fade-in.
- **Unlimited Tracks per Folder in `Aurallis Core Player`**:
  - Added **`Remove Per-Folder Track Limit (3,000 tracks)`** in **Settings** (default OFF: 3,000 tracks / depth 4; ON: unlimited / depth 8), toggleable live with automatic folder re-scan.
  - Displays a hint when the default 3,000-track cap is reached, shows live scan progress for large libraries, isolates per-album cover-art errors with fallback to other tracks in the album, and accelerates grouped track list population.
- **`Aurallis Core Player` Layout Improvements**:
  - Replaced the fixed top deck height with a responsive ~1/3 height layout (`34%`, clamped for standard and 4K / 150% DPI full-screen displays), with DPI-aware `DarkCard` header padding to prevent overlap and smoothly scaled album artwork, transport controls, and rotary volume knob across window sizes and minimize/restore cycles.

### 日本語
- **Aurallis Core マルチコア高速化（`詳細設定` → `Aurallis7 マルチコア高速化`）**：
  - オプトイン式の **100% 無改変パリティ整合・区間並列トレリス変調**（`OFF（既定・逐次処理・最も原音忠実）` / `4 スレッド` / `6 スレッド` / `8 スレッド`）を実装。既定の OFF 時は従来逐次処理とビット 100% 同一を保ちつつ、ON 時は DSD512 変換速度を約 2 倍へ高速化します（6 スレッド実測：`Aurallis7-512-super` `0.96× → 2.05〜2.11×`、`Aurallis7-512-avx2` `1.41× → 2.34×`、`Aurallis7-512-isi` `0.93× → 1.97×`、過負荷リセット 0 回）。
  - 再量子化を行わず、全出力ビットが 100% 未改変の 7 次 `Aurallis7` 生出力となるパリティ整合スプライスを採用（`diff_rms -165〜-167 dBFS`）。有効化時は DSD512 モジュレーターに `Aurallis7-512-super` / `-isi` / `-fast` が自動解禁されます。
  - **スペアナ滑らかさ改善＆堅牢化**：オーディオ時間ベースの FIFO により 250 ms バースト入力と 40 Hz 定周期スペアナ送信を完全分離し、区間並列遅延補正・スレッド優先度階層化（オーディオ ＞ DWM ＞ UI ＞ 並列トレリス ＞ 背景）・GDI+ 静的 OLED 背景＆ブラシキャッシュによる 60 fps 軽量描画、`PCM backlog` 自動復帰＆18 ms フェードイン補完を実装しました。
- **フォルダの 3000 曲制限を撤廃（`Aurallis Core Player`）**：
  - **`詳細設定`** に **`プレーヤーのフォルダ別曲数上限（3000曲）を撤廃`** を追加（既定 OFF：3000 曲・深度 4 / ON：無制限・深度 8、再生中でも切替・自動再スキャン対応）。
  - 上限到達時の案内表示、大容量フォルダスキャン時の進捗表示、アルバム単位のジャケット読込例外隔離＆他トラックフォールバック、曲一覧の高速描画を追加しました。
- **`Aurallis Core Player` のレイアウト改善**：
  - 右ペイン上段（Now Playing＋スペアナ＋FP64 ボリューム）を固定高さから **レスポンシブ約 1/3 比率** へ刷新し、4K 150% 全画面表示でも美しく拡大するジャケット・操作ボタン・ロータリーノブ、DPI 連動パディングによるヘッダー重なり解消、最小化→復帰時のレイアウト安定性を実現しました。

---

## [1.2.0] — Built-In Direct FP64 Music Player (`Aurallis Core Player`), Advanced ITD Crossfeed, NOS Sinc Compensation, ISO 226 Loudness & ADI-2-Style L/R dB / OVR Meter

### English
- **Built-In Direct FP64 Music Player (`Aurallis Core Player`, `PLAYER` tab)**:
  - **Engine Direct File Playback (`--input player`)**: Bypasses the virtual ASIO driver to stream audio files directly into the end-to-end FP64 Pre-DSP -> FIR -> Modulator -> DAC pipeline, with native C++ bit-perfect decoders for **WAV** (8/16/24/32-bit PCM & 32/64-bit IEEE float), **AIFF/AIFC**, and **DSF** (1-bit DSD64–DSD512), plus Windows Media Foundation native-rate float decoding for **FLAC**, **MP3**, **M4A/ALAC/AAC**, **WMA**, and **OGG**.
  - **Strict Mode Separation**: `Aurallis Core Player` operates strictly when the external virtual driver / loopback session is stopped, with clear amber notice banners and one-click stop actions on both `HOME` and `PLAYER`.
  - **Smart Multi-Encoding Tag & Artwork Reader**: Automatic UTF-8 / Shift-JIS (CP932) / EUC-JP / UTF-16 / Windows-1252 detection across FLAC, WAV (`LIST/INFO` + `id3`), AIFF, DSF, MP3 (`ID3v2.2/2.3/2.4` + `ID3v1`), and M4A/MP4, plus embedded & folder cover art loading.
  - **Modern Two-Pane Player UI & Enlarged Default Window (`1280 x 850`)**:
    - Left pane with **Folders / Playlists** switcher (hierarchical folder browser + saved playlists with per-playlist `⋮` menu & M3U/M3U8 import/export).
    - Right pane puts Now Playing / transport, live Spectrum Analyzer, and the live-synced FP64 rotary volume knob in a compact top deck, giving the spacious lower browser to a **Cover-Art Album Tile Grid** (with `Hi-Res` badges, per-album `⋮` menu, and drill-in **Large-Jacket Album Detail View** supporting `Back` button and **mouse Back button `XButton1`**), **Album-Grouped Track View** (TuneBrowser-style cover headers + per-row `⋮` menu), **Artists** split view, and a **Qobuz-style Playlist View** (left cover thumbnails, Title/Artist/Album/Format/Time columns, per-track `⋮` menu) with opt-in **Edit Mode** (`⋮ -> Edit Tracks & Order`, enabling right-edge **`＝` drag-to-reorder handles** and a `Done` button).
- **ISO 226 Dynamic Loudness Compensation (`PEQ / DSP`)**: Coupled directly to the main FP64 digital volume dial over a smooth 20 dB ramp below `Vol-Ref` (`-60..0 dB`) with configurable `Bass` (`95 Hz` low-shelf, `0..+10 dB`) and `Treble` (`9.5 kHz` high-shelf, `0..+10 dB`) max boosts — bit-exact bypass at or above `Vol-Ref` and live 12 ms crossfade updates as you turn the volume knob.
- **Advanced ITD Crossfeed & NOS DAC Sinc Roll-Off Compensation (`PEQ / DSP`)**:
  - Selectable crossfeed mode (`BS2B Standard` vs `Advanced ITD` with 2-pole head-shadowing and sub-sample cubic Hermite fractional Interaural Time Delay `180–315 µs`, `250 µs` at level 5, preserving exact DC/bass mono unity).
  - Linear-phase 65-tap FP64 inverse-sinc FIR compensating Zero-Order Hold treble droop on NOS R-2R DACs (`+3.22 dB @ 20 kHz / 44.1 kHz`, `+2.66 dB @ 20 kHz / 48 kHz`).
- **Expanded FP64 Precision Digital Volume (`-99.0 .. 0.0 dB`) & Unified Rotary Knob UI**: Widened the digital attenuator from `-30..0 dB` to `-99.0..0.0 dB` across engine, HOME rotary dial, and Player's compact EQ-style rotary knob (both titled **FP64 Precision Digital Volume** / **`FP64高精度デジタルボリューム`**, unified at `0.5 dB` per wheel notch / `0.1 dB` with Shift).
- **ADI-2-Style L/R 2-Second Peak-Hold dB & Red `OVR` Indicator (`SPECTRUM ANALYZER`)**: Replaced technical `GR / dBTP` text in `SIGNAL PATH` (now `PRE-DSP / SAFETY` showing clear Pre-DSP & `SafeHeadroom` status) with an intuitive RME ADI-2-style stereo meter on the Spectrum Analyzer — 2-second peak-hold caps, per-channel post-volume peak dB (`-5.0`, `-∞`), and bold red **`OVR`** clip alert for 2 seconds whenever either channel hits `0.0 dBFS`.
- **Accurate Pipelined Real-Time Speed & Maximized Layout Fix**: Measures both FIR/Pre-DSP and parallel L/R modulation worker render times (`max(FIR+PreDSP, Mod)`), and keeps HOME proportions balanced when maximized on high-resolution displays.

### 日本語
- **内蔵ダイレクト FP64 音楽プレーヤー（`Aurallis Core Player` / `PLAYER` タブ）**：
  - **エンジン直結ファイル再生（`--input player`）**：仮想 ASIO ドライバを経由せず、ファイルデコードから FP64 Pre-DSP → FIR → モジュレーター → DAC まで単一プロセス直結で再生。**WAV / AIFF / DSF** の独自ネイティブデコーダに加え、Media Foundation 経由で **FLAC / MP3 / M4A (ALAC/AAC) / WMA / OGG** に対応。
  - **外部ドライバとの厳密な切り分け**：`Aurallis Core Player` は仮想ドライバ停止時のみ利用可能とし、相互に稼働中の場合は `HOME` / `PLAYER` それぞれに分かりやすい案内バナーとワンクリック停止ボタンを表示します。
  - **Shift-JIS 等マルチ文字コード自動判別タグ＆ジャケット読込**：UTF-8 / Shift-JIS (CP932) / EUC-JP / UTF-16 / Latin-1 を自動判別して文字化けを解消し、WAV/AIFF/FLAC/MP3/DSF/M4A 埋め込みジャケットおよびフォルダ画像を表示。
  - **ゆとりある初期ウィンドウサイズ（`1280 × 850`）・上部操作デッキ＋下部ライブラリ構成 ＆ 直感的なプレイリスト管理**：
    - 左ペインに **フォルダ階層ツリー / プレイリスト（各項目 `⋮` メニュー＆M3U/M3U8 対応）**、右ペイン上段に再生操作・ADI-2 メーター付きスペアナ・ロータリーツマミ式 `FP64高精度デジタルボリューム` を集約。
    - 下段の広い領域へ **ジャケットタイル式アルバム一覧**（各アルバム `⋮` メニュー付き、クリックで **左側大ジャケット付き曲一覧** へ移行、`戻る` ボタンおよび **マウス戻るボタン** 対応）、**アルバム区切り付き曲一覧**（見出し・各曲 `⋮` メニュー付き）、**アーティスト別表示** を配置。
    - プレイリスト選択時は通常 **左側に小型ジャケットを並べた曲一覧** を表示し、`⋮` →「曲・順序を編集」を押したときだけ **編集モード（各曲右端の `＝` ドラッグで曲順変更＆「完了」ボタン）** が有効になります。
- **ISO 226 ダイナミック・ラウドネス補正（`PEQ / DSP`）**：メイン画面の FP64 ボリュームと連動し、基準音量（`Vol-Ref`：`-60 〜 0 dB`）から下げるにつれて低域（95 Hz）・高域（9.5 kHz）を 20 dB 区間で滑らかに自動補正（`Vol-Ref` 以上では完全バイパス、12 ms クロスフェードでリアルタイム追従）。
- **ITD（耳間時間差）付き高度クロスフィード ＆ NOS DAC 用 Sinc ロールオフ補償（`PEQ / DSP`）**：
  - クロスフィード方式を **`BS2B標準`** と **`ITD付き高度`**（2 次頭部回折ローパス＋4 点エルミート補間によるサブサンプル分数遅延 `180〜315 µs`・レベル 5 で `250 µs`・モノラル低域 0.0 dB 維持）から選択可能。
  - NOS DAC のゼロ次ホールド高域減衰を補正する 65 タップ直線位相 FP64 逆 Sinc FIR（`NOS補償`：44.1 kHz 時 20 kHz `+3.22 dB` / 48 kHz 時 `+2.66 dB`）を追加。
- **FP64高精度デジタルボリュームを `-99.0 〜 0.0 dB` へ拡大 ＆ ツマミ統一**：エンジン・HOME ロータリーダイヤル・プレーヤー側ミニロータリーツマミすべてを `-99.0 dB` まで拡張し、名称を **`FP64高精度デジタルボリューム`**、ホイール刻みを **`0.5 dB`（Shift＋ホイール `0.1 dB`）** に統一。
- **ADI-2 スタイルの 2 秒ピークホールド付き L/R dB ＆ 赤色 `OVR` 表示（スペアナ）**：`SIGNAL PATH` 欄を分かりやすい `PRE-DSP / SAFETY` 表示へ刷新し、スペアナ右上の L/R バーに **2 秒ピークホールド縦線** と左右個別 dB 値、クリップ時の **2 秒間赤文字 `OVR`** 表示を追加。
- **並列変調時の変換速度計測を厳密化 ＆ 最大化レイアウト修正**：非同期 L/R 変調ワーカーの実稼働時間を計測して `max(FIR+PreDSP, 変調)` で算出し、ウィンドウ最大化時の HOME 比率バランスも改善。

---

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
