#pragma once

#include <algorithm>
#include <string>
#include <vector>
#include "dsp_config.hpp"
#include "preferences.hpp"

namespace aurallis {
namespace guide {

struct InfoContent {
    std::wstring title;
    std::wstring body;
};

struct GuideSectionItem {
    std::wstring heading;
    std::wstring body;
};

inline bool StartsWith(const std::string& s, const char* prefix) {
    size_t n = std::strlen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

inline std::wstring FilterHint(const std::string& id, bool ja) {
    if (id == "aura-apod-minimax-Linear") return ja ? L"高解像・アポダイジング直線位相" : L"Sharp apodizing linear phase";
    if (id == "aura-apod-minimax-Inter")  return ja ? L"高解像・中間位相バランス" : L"Sharp apodizing intermediate";
    if (id == "aura-apod-minimax-Min")    return ja ? L"高解像・最小位相（前リンギング無）" : L"Sharp minimum phase (no pre-ring)";
    if (id == "aura-dpss-gauss-medium")   return ja ? L"万能バランス・おすすめ" : L"All-round balanced (Recommended)";
    if (id == "aura-dpss-gauss-long")     return ja ? L"高密度バランス・長タップ" : L"Rich balanced long-tap";
    if (id == "aura-dpss-gauss-xl")       return ja ? L"極高密度・超長タップ" : L"Ultra-dense extra-long tap";
    if (id == "aura-hires-clean-Inter")   return ja ? L"ハイレゾ向け・クリア中間位相" : L"Clean Hi-Res intermediate";
    if (id == "aura-hires-clean-Min")     return ja ? L"ハイレゾ向け・最小位相" : L"Clean Hi-Res minimum phase";
    if (id == "aura-analog-asym-transient")     return ja ? L"アナログ感・過渡重視" : L"Analog transient focus";
    if (id == "aura-analog-nonring-gauss")      return ja ? L"無リンギング・聴き疲れ少" : L"Non-ringing gentle sound";
    if (id == "aura-analog-adaptive-transient") return ja ? L"自然なアタック・HPSS調波保護" : L"Natural attack + HPSS protection";
    if (id == "aura-wta-4m-106bit")       return ja ? L"4M 106-bit・超高精度（高負荷）" : L"4M 106-bit ultra-precision";
    if (id == "aura-wta-8m-106bit")       return ja ? L"8M 106-bit・極高精度（GPU推奨）" : L"8M 106-bit (GPU recommended)";
    if (id == "aura-wta-16m-106bit")      return ja ? L"16M 106-bit・最高峰（GPU推奨）" : L"16M 106-bit flagship (GPU)";
    if (id == "aura-sinc-4m-nupols")      return ja ? L"4M 超急峻FP64（GPU推奨）" : L"4M steep FP64 (GPU)";
    if (id == "aura-sinc-8m-nupols")      return ja ? L"8M 超急峻FP64（GPU推奨）" : L"8M steep FP64 (GPU)";
    if (id == "aura-sinc-16m-nupols")     return ja ? L"16M 超急峻FP64（GPU推奨）" : L"16M steep FP64 (GPU)";
    if (StartsWith(id, "sinc-"))          return ja ? L"超長タップ単段FFT Sinc" : L"Ultra-long single-stage FFT";
    if (id.find("gauss") != std::string::npos)  return ja ? L"ガウス窓・滑らか自然" : L"Gaussian window, smooth";
    if (id.find("hires") != std::string::npos)  return ja ? L"ハイレゾ向け広帯域" : L"Wideband for Hi-Res";
    if (id.find("-hb") != std::string::npos)    return ja ? L"ハーフバンド・軽負荷" : L"Half-band, lightweight";
    if (id.find("steep") != std::string::npos || id.find("sharp") != std::string::npos)
        return ja ? L"急峻カットオフ・多段Sinc" : L"Steep cutoff cascaded Sinc";
    if (StartsWith(id, "casc-sinc-"))     return ja ? L"標準多段Sincフィルター" : L"Standard cascaded Sinc";
    return L"";
}

inline std::wstring ModulatorHint(const std::string& id, bool ja) {
    // DSD Modulators
    if (id == "aurallis7-256-optimized") return ja ? L"高純度トレリス・標準バランス" : L"High-purity trellis balanced";
    if (id == "aurallis7-256-avx2")      return ja ? L"高速AVX2トレリス・おすすめ" : L"Fast AVX2 trellis (Recommended)";
    if (id == "aurallis7-256-akm")       return ja ? L"Volterra ISI・低OOB（高純度）" : L"Volterra ISI, low OOB (High purity)";
    if (id == "aurallis7-256-akm-avx2")  return ja ? L"Volterra ISI・低OOB（高速AVX2）" : L"Volterra ISI, low OOB (Fast AVX2)";
    if (id == "aurallis7-256-fast")      return ja ? L"軽量高速トレリス" : L"Lightweight fast trellis";
    if (id == "aurallis7-256-super")     return ja ? L"最高探索トレリス（高負荷）" : L"Max-depth trellis (Heavy)";
    if (id == "aurallis7-512-avx2")      return ja ? L"DSD512向け高速AVX2トレリス" : L"Fast AVX2 trellis for DSD512";
    if (id == "aurallis7-512-akm-avx2")  return ja ? L"DSD512 Volterra ISI・低OOB" : L"DSD512 Volterra ISI, low OOB";
    if (id == "aurallis7-512-fast")      return ja ? L"DSD512軽量トレリス" : L"Lightweight DSD512 trellis";
    if (id == "aurallis7-512-super")     return ja ? L"DSD512最高探索（超高負荷）" : L"Max-depth DSD512 (Very heavy)";
    if (id == "aurallis7-512-isi")       return ja ? L"ディスクリート1-bit向けISI強化" : L"Volterra ISI for discrete 1-bit";
    if (id == "sdm9-balanced")           return ja ? L"9次超高純度・1ループおすすめ" : L"9th-order 1-loop (Recommended)";
    if (id == "sdm9-precision-512")      return ja ? L"DSD512向け9次広帯域" : L"9th-order wideband for DSD512";
    if (StartsWith(id, "sdm7-balanced")) return ja ? L"7次バランス・軽快標準" : L"7th-order balanced standard";
    if (StartsWith(id, "sdm7-precision"))return ja ? L"7次高精度・1ループ" : L"7th-order high precision";
    if (StartsWith(id, "sdm7-light") || StartsWith(id, "sdm7-ultra-light") || id == "sdm7-classic")
        return ja ? L"7次低負荷・省リソース" : L"7th-order low CPU load";
    if (StartsWith(id, "sdm7-"))         return ja ? L"7次標準モジュレーター" : L"7th-order standard modulator";
    if (StartsWith(id, "sdm5-"))         return ja ? L"5次超軽量・安定重視" : L"5th-order ultra-light & stable";
    // PCM Shapers
    if (id == "shaper-aurallis") return ja ? L"M=4先読み低OOB・おすすめ" : L"M=4 look-ahead low OOB (Recommended)";
    if (id == "shaper-r2r")      return ja ? L"NOS R-2R DAC向けゼロクロス分散" : L"Zero-cross dispersal for NOS R-2R";
    if (id == "shaper-15")       return ja ? L"15次超高精度（352.8kHz+向け）" : L"15th-order ultra (352.8 kHz+)";
    if (id == "shaper-9")        return ja ? L"9次バランス（176.4kHz+向け）" : L"9th-order balanced (176.4 kHz+)";
    if (id == "shaper-5")        return ja ? L"5次万能・全レート対応" : L"5th-order all-rate compatible";
    if (id == "shaped-tpdf")     return ja ? L"高域整形TPDFディザ" : L"High-pass shaped TPDF dither";
    if (id == "tpdf")            return ja ? L"標準フラットTPDFディザ" : L"Standard flat TPDF dither";
    if (id == "none")            return ja ? L"丸めのみ（ディザなし）" : L"Plain rounding (no dither)";
    return L"";
}

inline InfoContent FilterDetailInfo(const std::string& id, bool ja) {
    std::wstring wname = theme::Utf8ToWide(id);
    if (StartsWith(id, "aura-wta-")) {
        bool is16 = id.find("16m") != std::string::npos;
        bool is8 = id.find("8m") != std::string::npos;
        return {
            wname,
            ja ? (std::wstring(L"【種別】全段 106-bit Double-Double WTA 超長タップ NUPOLS\n")
                  + (is16 ? L"【タップ数】16,777,217 タップ（約11.9秒遅延・GPU推奨）\n"
                          : (is8 ? L"【タップ数】8,388,609 タップ（約5.9秒遅延・GPU推奨）\n"
                                 : L"【タップ数】4,194,305 タップ（約3.0秒遅延）\n"))
                  + L"\n係数生成から FFT・畳み込み・後段カスケードまで一度も 53-bit へ丸めず 106-bit（-638 dB フロア）で貫通処理する最高峰フィルターです。\n"
                    L"• 音の傾向：圧倒的な空間の見通し、微細残響の再現力、定位の正確さ。\n"
                    L"• おすすめ：106-bit Pre-DSP と併用したリファレンス試聴（詳細設定で GPU FIR 高速化 ON 推奨）。\n"
                    L"• 負荷目安：高〜超高（再生開始・シーク時にタップ長分の遅延があります）。")
               : (std::wstring(L"[Type] End-to-End 106-bit Double-Double WTA NUPOLS\n")
                  + L"\nProcesses prototype taps, FFT, FDL convolution, and cascaded stages entirely in 106-bit Double-Double without 53-bit rounding.\n"
                    L"• Sound: Extraordinary depth, micro-detail retrieval, and pinpoint imaging.\n"
                    L"• Recommended: Pair with 106-bit Pre-DSP and GPU FIR acceleration.\n"
                    L"• Load: High to Very High (long group delay on start/seek).")
        };
    }
    if (StartsWith(id, "aura-sinc-") && id.find("nupols") != std::string::npos) {
        return {
            wname,
            ja ? L"【種別】超急峻 FP64 超長タップ NUPOLS（4M / 8M / 16M）\n\n"
                 L"数百万タップの Kaiser-Sinc カーネルを非均一分割畳み込みでリアルタイム処理します。\n"
                 L"• 音の傾向：極めてフラットな高域とカミソリのような急峻な帯域分離。\n"
                 L"• おすすめ：CD (44.1 kHz) 音源の限界解像度を引き出したいとき（GPU 高速化 ON 推奨）。\n"
                 L"• 負荷目安：中〜高（GPU 利用時は非常に軽快）。"
               : L"[Type] Ultra-Steep FP64 Long-Tap NUPOLS (4M / 8M / 16M)\n\n"
                 L"Real-time non-uniform partitioned convolution with multi-million-tap Kaiser-Sinc kernels.\n"
                 L"• Sound: Razor-sharp band separation and extended spatial precision.\n"
                 L"• Recommended: Maximizing resolution on 44.1 kHz CD sources (enable GPU accel).\n"
                 L"• Load: Medium to High (fast with GPU)."
        };
    }
    if (StartsWith(id, "aura-apod-minimax-")) {
        std::wstring ph = (id.find("Min") != std::string::npos) ? (ja ? L"最小位相（前リンギングゼロ）" : L"Minimum Phase (zero pre-ringing)")
                        : (id.find("Inter") != std::string::npos) ? (ja ? L"中間位相（前後リンギングの均衡）" : L"Intermediate Phase (balanced)")
                        : (ja ? L"直線位相（位相歪みゼロ）" : L"Linear Phase (zero phase distortion)");
        return {
            wname,
            ja ? (L"【種別】Aurallis アポダイジング Minimax フィルター（" + ph + L"）\n\n"
                  L"CD 録音時のプリリンギングを抑制しながら -220 dB 級の阻止域減衰を実現する高解像リファレンス系です。\n"
                  L"• 音の傾向：輪郭が明瞭で透明感が高く、録音現場の空気感をシャープに描写。\n"
                  L"• おすすめ：44.1 / 48 kHz の CD・配信音源全般。\n"
                  L"• 負荷目安：低〜中（低遅延で操作レスポンスも軽快）。")
               : (L"[Type] Aurallis Apodizing Minimax Filter (" + ph + L")\n\n"
                  L"Suppresses source ADC pre-ringing while maintaining >220 dB stopband rejection.\n"
                  L"• Sound: Crisp focus, high clarity, and clean studio transparency.\n"
                  L"• Recommended: General 44.1 / 48 kHz CD and lossless tracks.\n"
                  L"• Load: Low to Medium.")
        };
    }
    if (StartsWith(id, "aura-dpss-gauss-")) {
        return {
            wname,
            ja ? L"【種別】Aurallis DPSS-Gauss バランスフィルター（medium / long / xl）\n\n"
                 L"周波数特性のフラットさと時間軸の自然さを高次元で両立させた Aurallis Core の標準万能フィルターです。\n"
                 L"• 音の傾向：クセが少なく濃密で滑らか。ジャンルを選ばず長時間のリスニングに最適。\n"
                 L"• おすすめ：迷ったときの第一候補（medium が最も軽快、long/xl でさらに高密度）。\n"
                 L"• 負荷目安：低（medium）〜中（xl）。"
               : L"[Type] Aurallis DPSS-Gauss Balanced Filter (medium / long / xl)\n\n"
                 L"Balances flat frequency response and natural time-domain decay with >220 dB rejection.\n"
                 L"• Sound: Natural, dense, and versatile across every genre.\n"
                 L"• Recommended: Best all-round default choice.\n"
                 L"• Load: Low (medium) to Medium (xl)."
        };
    }
    if (StartsWith(id, "aura-hires-clean-")) {
        return {
            wname,
            ja ? L"【種別】Aurallis ハイレゾ専用クリーンフィルター（Inter / Min）\n\n"
                 L"88.2 / 96 / 192 kHz 以上のハイレゾ音源向けに、超高域の自然な伸びとリンギングの少なさを最適化したフィルターです。\n"
                 L"• 音の傾向：伸びやかで澄み切った高域、軽やかで開放的な音場。\n"
                 L"• おすすめ：Nx フィルター（88.2 kHz 以上）の定番設定。\n"
                 L"• 負荷目安：低。"
               : L"[Type] Aurallis Hi-Res Clean Filter (Intermediate / Minimum)\n\n"
                 L"Tailored for 88.2 kHz+ Hi-Res sources with clean ultrasonic roll-off and minimal ringing.\n"
                 L"• Sound: Airy, open, and effortlessly transparent.\n"
                 L"• Recommended: Ideal default for Nx (88.2 kHz+) sources.\n"
                 L"• Load: Low."
        };
    }
    if (StartsWith(id, "aura-analog-")) {
        return {
            wname,
            ja ? L"【種別】Aurallis アナログ時間軸重視フィルター（非リンギング／HPSS 適応過渡）\n\n"
                 L"時間軸のインパルス応答（立ち上がりと減衰の自然さ）を最優先した設計です。特に adaptive-transient はゼロ位相 HPSS 調波保護により、打楽器のアタックと持続音の高域を両立します。\n"
                 L"• 音の傾向：デジタル臭さが少なく、アナログレコードや生演奏に近い自然なアタックと聴き疲れのなさ。\n"
                 L"• おすすめ：ジャズ・アコースティック・ボーカル・長時間リスニング。\n"
                 L"• 負荷目安：低〜中。"
               : L"[Type] Aurallis Analog Time-Domain Filter (Non-ringing / Adaptive HPSS)\n\n"
                 L"Prioritizes clean impulse response and natural transients. adaptive-transient adds zero-phase HPSS protection to keep sustained highs intact during drum attacks.\n"
                 L"• Sound: Organic, fatigue-free, with natural acoustic attack.\n"
                 L"• Recommended: Jazz, acoustic, vocals, and long listening sessions.\n"
                 L"• Load: Low to Medium."
        };
    }
    return {
        wname,
        ja ? (L"【種別】Sinc / 多段ポリフェーズ補間フィルター\n【ひとこと】" + FilterHint(id, true) +
              L"\n\n高精度 64-bit FP64 演算でアップサンプリングを行います。タップ長が大きいほど帯域分離が急峻になり、ガウス窓や短タップほど時間軸が滑らかになります。")
           : (L"[Type] Sinc / Cascaded Polyphase Filter\n[Summary] " + FilterHint(id, false) +
              L"\n\n64-bit FP64 upsampling filter. Longer taps provide steeper cutoff; shorter or Gaussian windows favor smooth time-domain response.")
    };
}

inline InfoContent ModulatorDetailInfo(const std::string& id, bool is_pcm, bool ja) {
    std::wstring wname = theme::Utf8ToWide(id);
    if (is_pcm) {
        if (id == "shaper-aurallis") {
            return {
                wname,
                ja ? L"【種別】Aurallis M=4 先読みマルチビット・シェーパー（PCM おすすめ）\n\n"
                     L"4 候補のビーム先読み探索によりディザ量を従来の 1/4 へ抑えつつ、帯域外超音波ノイズ（OOB）を大幅に低減します。\n"
                     L"• 音の傾向：背景の静寂感が高く、繊細な余韻までくっきり浮かび上がる音。\n"
                     L"• おすすめ：PCM 出力（176.4〜768 kHz）全般の第一候補。\n"
                     L"• 負荷目安：低〜中。"
                   : L"[Type] Aurallis M=4 Look-Ahead Multi-Bit Shaper (Recommended)\n\n"
                     L"Uses M=4 look-ahead search to quarter dither level while cutting out-of-band noise by ~6 dB.\n"
                     L"• Sound: Jet-black background and crisp micro-dynamics.\n"
                     L"• Recommended: Best default for 176.4–768 kHz PCM output.\n"
                     L"• Load: Low to Medium."
            };
        }
        if (id == "shaper-r2r") {
            return {
                wname,
                ja ? L"【種別】R-2R ゼロクロス分散シェーパー\n\n"
                     L"NOS R-2R ラダー DAC で歪みやすいゼロ付近（MSB メジャーキャリー 0↔-1）の連続反転を約 47% 削減しつつ、誤差を可聴帯域外へ追い出します。\n"
                     L"• 音の傾向：小音量時のザラつきが減り、滑らかで澄んだ弱音表現。\n"
                     L"• おすすめ：NOS R-2R DAC をお使いの方。\n"
                     L"• 負荷目安：低。"
                   : L"[Type] R-2R Zero-Cross Dispersal Shaper\n\n"
                     L"Reduces MSB major-carry (0↔-1) switching by ~47% for NOS R-2R ladder DACs while preserving full audio-band SNR.\n"
                     L"• Sound: Cleaner low-level detail with reduced zero-cross glare.\n"
                     L"• Recommended: NOS R-2R DACs.\n"
                     L"• Load: Low."
            };
        }
        return {
            wname,
            ja ? (L"【種別】64-bit FP64 PCM ノイズシェーパー / ディザ\n【ひとこと】" + ModulatorHint(id, true) +
                  L"\n\nDAC へ渡す最終ビット深度（24/32-bit）へ量子化する際、量子化ノイズを可聴帯域外へ押し出す処理です。高レート（352.8/768 kHz）ほど高次シェーパー（shaper-15 / shaper-aurallis）の恩恵が大きくなります。")
               : (L"[Type] 64-bit FP64 PCM Noise Shaper / Dither\n[Summary] " + ModulatorHint(id, false) +
                  L"\n\nPushes quantization noise above the audible band when quantizing to 24/32-bit PCM. Higher rates benefit most from higher-order shapers.")
        };
    }

    if (StartsWith(id, "aurallis7-")) {
        bool is_akm = id.find("akm") != std::string::npos;
        bool is_isi = id.find("isi") != std::string::npos;
        return {
            wname,
            ja ? (std::wstring(L"【種別】Aurallis7 7次ストリーミング・トレリス変調器\n")
                  + (is_akm ? L"【チューニング】2次記憶 Volterra ISI 抑制 ＋ 低帯域外ノイズ（OOB）特化\n"
                            : (is_isi ? L"【チューニング】ディスクリート 1-bit DAC 向け 2次記憶 Volterra ISI 強化\n"
                                      : L"【チューニング】マルチ候補先読み探索による超高精度 1-bit 変調\n"))
                  + L"\n未来のサンプルを先読み探索して最適な 1-bit パルス列を決定する Aurallis Core の主力変調器です。\n"
                    L"• 音の傾向：圧倒的な静けさ・立体感・緻密な倍音再現。\n"
                    L"• おすすめ：PC の CPU 余力がある環境での DSD256 / DSD512 再生（AVX2 版は高速・低負荷）。\n"
                    L"• 負荷目安：中〜高（DSD512 時は詳細設定のマルチコア高速化 ON 推奨）。")
               : (std::wstring(L"[Type] Aurallis7 7th-Order Streaming Trellis Modulator\n")
                  + L"\nUses look-ahead beam search to pick the optimal 1-bit DSD pulse stream.\n"
                    L"• Sound: Remarkable silence, 3D imaging, and refined harmonic texture.\n"
                    L"• Recommended: DSD256 / DSD512 playback on desktop CPUs (AVX2 variants run fast).\n"
                    L"• Load: Medium to High.")
        };
    }
    if (StartsWith(id, "sdm9-")) {
        return {
            wname,
            ja ? L"【種別】SDM9 9次 1 ループ ΔΣ モジュレーター（おすすめ）\n\n"
                 L"軽量な 1 ループ構造のまま 9 次 NTF（Gauss-Legendre 零点配置）を実現し、DSD256 で 246 dB 超の極めて高いダイナミックレンジを達成します。\n"
                 L"• 音の傾向：極めてクリアで雑味がなく、トレリスに迫る静粛性と軽快さを両立。\n"
                 L"• おすすめ：CPU 負荷を抑えつつ最高クラスの純度を得たい方。\n"
                 L"• 負荷目安：低。"
               : L"[Type] SDM9 9th-Order 1-Loop Delta-Sigma Modulator (Recommended)\n\n"
                 L"Lightweight single-loop 9th-order NTF achieving >246 dB dynamic range at DSD256.\n"
                 L"• Sound: Exceptionally clean, silent, and effortless.\n"
                 L"• Recommended: Top purity with low CPU usage.\n"
                 L"• Load: Low."
        };
    }
    return {
        wname,
        ja ? (L"【種別】1 ループ ΔΣ DSD モジュレーター\n【ひとこと】" + ModulatorHint(id, true) +
              L"\n\n軽量で安定性の高い 1 ループ構造の DSD 変調器です。SDM5 は超軽量・高安定、SDM7 は標準バランス、SDM9 は最高純度となります。")
           : (L"[Type] 1-Loop Delta-Sigma DSD Modulator\n[Summary] " + ModulatorHint(id, false) +
              L"\n\nLightweight, stable 1-loop DSD modulator. SDM5 is lightest, SDM7 balanced, and SDM9 highest purity.")
    };
}

inline InfoContent HomeSectionInfo(int kind, bool ja) {
    switch (kind) {
        case 0: // Sound Control
            return {
                ja ? L"サウンドコントロール（かんたん / 高度）" : L"Sound Control (Easy / Advanced)",
                ja ? L"音源をどの形式（PCM / DSD）とフィルター・モジュレーターで変換して DAC へ送るかを決める中枢パネルです。\n\n"
                     L"• 【かんたん】：出力フォーマット・システム負荷（低/中/高）・音の傾向（4種）を選ぶだけで、最適なフィルター・モジュレーター・演算精度を自動適用します。\n"
                     L"• 【高度】：1x（44.1/48kHz）用・Nx（88.2kHz以上）用フィルターやモジュレーター／ノイズシェーパーを個別に細かく指定できます。\n"
                     L"• タブを切り替えただけでは現在の設定は上書きされないため、安心して行き来できます。"
                   : L"Controls how audio is upsampled and modulated before reaching your DAC.\n\n"
                     L"• [Easy]: Pick Output Format, System Load (Low/Mid/High), and Sound Style (4 presets) to automatically configure filters, modulators, and precision.\n"
                     L"• [Advanced]: Fine-tune 1x/Nx filters and DSD modulators / PCM shapers individually.\n"
                     L"• Switching between Easy and Advanced never overwrites your current settings."
            };
        case 1: // Organic Engine
            return {
                L"Aurallis Organic Engine",
                ja ? L"真空管アンプや純A級アンプが持つ自然な低次倍音と時間軸特性を、64-bit FP64 内部オーバーサンプリング演算で再現するアナログモデリング機能です。\n\n"
                     L"• aura-tube-warm：300B 直熱三極管風の温かく艶やかな音色\n"
                     L"• aura-tube-rich：KT88 パワー管風の厚みとエネルギー感\n"
                     L"• aura-classa-pure：純A級半導体アンプ風の端正で瑞々しい質感\n\n"
                     L"• 質感 ON / フラット：ON で出力トランス・出力インピーダンス由来の帯域ニュアンスも再現、フラットでは周波数特性を変えず倍音・時間軸特性のみ付加します。\n"
                     L"• 強度（標準 / 強 / 超強）：効果の掛かり具合を 3 段階で調整できます。"
                   : L"64-bit FP64 analog output-stage modeling reproducing low-order harmonics and natural dynamics of tube and pure Class-A amplifiers.\n\n"
                     L"• aura-tube-warm: Warm, lush 300B SET character\n"
                     L"• aura-tube-rich: Full-bodied KT88 power-tube authority\n"
                     L"• aura-classa-pure: Refined, clean pure Class-A texture\n\n"
                     L"• Voicing ON / Flat: ON adds transformer/impedance tonal contour; Flat keeps frequency response ruler-flat while adding harmonic texture.\n"
                     L"• Strength (1x / 2x / 3x): Scales effect depth in three steps."
            };
        case 2: // Volume & Loudness
            return {
                ja ? L"高精度デジタルボリューム ＆ ラウドネス正規化" : L"Precision Digital Volume & Loudness Normalization",
                ja ? L"【高精度デジタルボリューム】\n"
                     L"64-bit FP64（または 106-bit Double-Double）のまま減衰処理を行い、ビット落ちや音質劣化を極限まで抑えて音量を調整します。\n"
                     L"• 推奨：ヘッドルーム確保のため通常は -3.0 dB 以下がおすすめです（ホイール 0.5 dB / Shift 0.1 dB / ダブルクリックで -3.0 dB 復帰）。\n\n"
                     L"【ラウドネス・ノーマライゼーション（ITU-R BS.1770-4）】\n"
                     L"曲やアルバムごとの録音音量のバラつきを目標 LUFS（標準 -16 LUFS）に自動で揃えます。\n"
                     L"• 曲ごと (Playerのみ)：曲全体の音量を事前計測し、曲中の抑揚を保ったまま一定ゲインで再生します。\n"
                     L"• 常に調整：外部 ASIO / WASAPI 入力も含めリアルタイムに音量を自動補正します。"
                   : L"[Precision Digital Volume]\n"
                     L"Attenuates level in 64-bit FP64 (or 106-bit Double-Double) to avoid bit-truncation loss.\n"
                     L"• Tip: Keep around -3.0 dB or lower for intersample peak headroom (Wheel 0.5 dB / Shift 0.1 dB / Double-click resets to -3.0 dB).\n\n"
                     L"[Loudness Normalization (ITU-R BS.1770-4)]\n"
                     L"Matches track loudness differences to your target LUFS (default -16 LUFS).\n"
                     L"• Per-Track (Player): Constant gain per track preserving full internal dynamics.\n"
                     L"• Always: Real-time adaptive loudness matching for all inputs."
            };
        default:
            return { L"Aurallis Core", L"" };
    }
}

inline void ApplyEasyPresetToPrefs(Preferences& prefs, PreDspSettings& dsp, const DeviceCatalog& catalog) {
    int load = std::clamp(prefs.easy_load_level, 0, 2);      // 0=Low, 1=Mid, 2=High
    int style = std::clamp(prefs.easy_sound_preset, 0, 3);   // 0=Balanced, 1=Reference, 2=Analog, 3=HiResClean

    // 1. Filters (1x & Nx)
    switch (style) {
        case 0: // Balanced (Recommended)
            if (load == 0)      { prefs.one_filter = "aura-dpss-gauss-medium"; prefs.nx_filter = "aura-hires-clean-Inter"; }
            else if (load == 1) { prefs.one_filter = "aura-dpss-gauss-long";   prefs.nx_filter = "aura-dpss-gauss-medium"; }
            else                { prefs.one_filter = "aura-dpss-gauss-xl";     prefs.nx_filter = "aura-dpss-gauss-long"; }
            break;
        case 1: // Reference / High Precision
            if (load == 0)      { prefs.one_filter = "aura-apod-minimax-Inter";  prefs.nx_filter = "aura-hires-clean-Inter"; }
            else if (load == 1) { prefs.one_filter = "aura-apod-minimax-Linear"; prefs.nx_filter = "aura-apod-minimax-Inter"; }
            else                { prefs.one_filter = "aura-wta-4m-106bit";       prefs.nx_filter = "aura-apod-minimax-Linear"; }
            break;
        case 2: // Natural / Analog
            if (load == 0)      { prefs.one_filter = "aura-analog-nonring-gauss";      prefs.nx_filter = "aura-analog-nonring-gauss"; }
            else if (load == 1) { prefs.one_filter = "aura-analog-adaptive-transient"; prefs.nx_filter = "aura-analog-nonring-gauss"; }
            else                { prefs.one_filter = "aura-analog-adaptive-transient"; prefs.nx_filter = "aura-analog-asym-transient"; }
            break;
        case 3: // Hi-Res Clean
        default:
            if (load == 0)      { prefs.one_filter = "aura-hires-clean-Min";   prefs.nx_filter = "aura-hires-clean-Min"; }
            else if (load == 1) { prefs.one_filter = "aura-hires-clean-Inter"; prefs.nx_filter = "aura-hires-clean-Inter"; }
            else                { prefs.one_filter = "aura-dpss-gauss-long";   prefs.nx_filter = "aura-hires-clean-Inter"; }
            break;
    }

    // 2. Modulator / PCM Shaper
    auto has_mod = [&](const std::string& v) {
        for (const auto& m : catalog.modulators) if (m.value == v) return true;
        return catalog.modulators.empty();
    };
    if (load == 0) {
        prefs.modulator = "sdm7-balanced";
        prefs.modulator_512 = "sdm7-balanced-512";
        prefs.pcm_shaper = "shaper-5";
        dsp.dsp_precision = 64;
    } else if (load == 1) {
        prefs.modulator = has_mod("sdm9-balanced") ? "sdm9-balanced" : "sdm7-balanced";
        prefs.modulator_512 = has_mod("sdm9-precision-512") ? "sdm9-precision-512" : "sdm7-balanced-512";
        prefs.pcm_shaper = (prefs.pcm_max_rate >= 352800) ? "shaper-15" : "shaper-9";
        dsp.dsp_precision = 64;
    } else {
        if (has_mod("aurallis7-256-avx2")) prefs.modulator = "aurallis7-256-avx2";
        else if (has_mod("aurallis7-256-akm-avx2")) prefs.modulator = "aurallis7-256-akm-avx2";
        else prefs.modulator = "sdm9-balanced";

        if (has_mod("aurallis7-512-avx2")) prefs.modulator_512 = "aurallis7-512-avx2";
        else if (has_mod("aurallis7-512-akm-avx2")) prefs.modulator_512 = "aurallis7-512-akm-avx2";
        else prefs.modulator_512 = "sdm9-precision-512";

        prefs.pcm_shaper = "shaper-aurallis";
        dsp.dsp_precision = 106;
    }
    prefs.Validate();
}

inline std::vector<GuideSectionItem> GetGuideTabItems(int tab, bool ja) {
    std::vector<GuideSectionItem> out;
    if (tab == 0) {
        // Usage Guide
        out.push_back({
            ja ? L"1. 基本の使い方（最短 3 ステップ）" : L"1. Quick Start (3 Steps)",
            ja ? L"①「詳細設定」で出力先（ASIO ドライバ または WASAPI DAC）を選択します。\n"
                 L"②「HOME」のサウンドコントロールで「かんたん」を選び、出力フォーマット・システム負荷・音の傾向を選びます。\n"
                 L"③「Aurallis Core Player」タブで音楽フォルダを追加して再生します（他アプリの音を処理したい場合は「開始」ボタンを押します）。"
               : L"1) Open Settings and select your ASIO driver or WASAPI DAC.\n"
                 L"2) In HOME > Sound Control, use Easy mode to pick Output Format, System Load, and Sound Style.\n"
                 L"3) Add your music folder in the Player tab and press Play (or click Start for external apps via Virtual ASIO / WASAPI)."
        });
        out.push_back({
            ja ? L"2. PCM と DSD はどちらを選べばいい？" : L"2. Should I Choose PCM or DSD?",
            ja ? L"• DAC が DSD ネイティブ再生（ASIO DSD / DoP）に対応しているなら、DSD256 ＋「中」または「高」負荷がおすすめです。\n"
                 L"• DSD 非対応の DAC・NOS R-2R DAC・ゲーム／動画と併用したい場合は、PCM（384kHz / 768kHz）を選ぶと安定かつ高音質に再生できます。"
               : L"• If your DAC supports ASIO Native DSD or DoP, DSD256 at Medium or High load is a great place to start.\n"
                 L"• For PCM-only DACs, NOS R-2R DACs, or low-latency desktop use, choose PCM (384/768 kHz)."
        });
        out.push_back({
            ja ? L"3. 音飛び・負荷が高いときの対処法" : L"3. Troubleshooting Dropouts / High CPU",
            ja ? L"• 「かんたん」モードのシステム負荷を 1 段下げてみてください（高 → 中 → 低）。\n"
                 L"• NVIDIA / AMD GPU を搭載している場合は、「詳細設定 → GPU FIR 高速化」を ON にすると 4M〜16M タップの負荷が劇的に軽くなります。\n"
                 L"• 外部入力で途切れる場合は、「詳細設定 → 出力バッファ」を少し大きめ（750〜1000 ms）に設定してください。"
               : L"• Lower System Load by one step in Easy mode (High -> Mid -> Low).\n"
                 L"• Enable Settings > GPU FIR Accel if you have a CUDA/OpenCL GPU for 4M–16M filters.\n"
                 L"• Increase Output Buffer (750–1000 ms) if external input drops out."
        });
    } else if (tab == 1) {
        // Glossary
        out.push_back({ ja ? L"アップサンプリング / フィルター" : L"Upsampling & Filters",
            ja ? L"44.1 kHz などの音源を高精度な演算で 352.8 kHz PCM や DSD256 等へ変換する処理です。DAC 内蔵の簡易フィルターをバイパスし、高純度な波形へ再構成します。"
               : L"Converts 44.1 kHz+ audio to high-rate PCM or DSD using ultra-high-precision math, bypassing simple internal DAC filters." });
        out.push_back({ ja ? L"1x / Nx フィルター" : L"1x / Nx Filters",
            ja ? L"1x は CD 品質（44.1 / 48 kHz）の音源、Nx はハイレゾ（88.2 kHz 以上）の音源に自動適用されるフィルターです。"
               : L"1x applies to standard 44.1/48 kHz audio; Nx applies automatically to 88.2 kHz+ Hi-Res sources." });
        out.push_back({ ja ? L"DSD / DoP（DSD over PCM）" : L"DSD & DoP (DSD over PCM)",
            ja ? L"DSD は 1 ビット超高速サンプリング方式です。DoP は PCM の枠に DSD データをそのまま載せて送る規格で、音質劣化なく DSD 伝送できます。"
               : L"DSD is 1-bit high-rate audio. DoP packs raw DSD bits inside a PCM stream with zero loss for DACs without native ASIO DSD." });
        out.push_back({ ja ? L"モジュレーター / ノイズシェーパー" : L"Modulator / Noise Shaper",
            ja ? L"変換後の高精度データを DSD（1-bit）や PCM（24/32-bit）へ落とし込む際、量子化ノイズを人間の聴こえない超高域へ追い出す心臓部です。"
               : L"Shapes quantization noise out of the audible band when converting internal 64/106-bit audio to 1-bit DSD or 24/32-bit PCM." });
        out.push_back({ ja ? L"64-bit FP64 / 106-bit Double-Double" : L"64-bit FP64 / 106-bit Double-Double",
            ja ? L"内部計算の桁数です。標準の 64-bit でも極めて高精度ですが、106-bit にすると PEQ や WTA フィルターの丸め誤差を -638 dB まで追い込めます。"
               : L"Internal math precision. 64-bit FP64 is already ultra-clean; 106-bit Double-Double pushes numerical rounding down to -638 dB." });
        out.push_back({ L"Aurallis Organic Engine",
            ja ? L"真空管アンプ（300B / KT88）や純A級アンプの心地よい倍音や質感を加えるアナログモデリング機能です。強度 3 段階・質感 ON/OFF に対応します。"
               : L"Analog output-stage modeling adding tube (300B/KT88) or pure Class-A harmonic texture with 3 strength levels." });
        out.push_back({ ja ? L"PEQ / クロスフィード / 空間オーディオ / NOS 補償" : L"PEQ / Crossfeed / Spatial / NOS Comp",
            ja ? L"• PEQ：12 バンドで好みの帯域を細かく補正するイコライザー。\n"
                 L"• クロスフィード / 空間オーディオ：ヘッドホン特有の頭内定位を自然なスピーカー聴取に近づけます。\n"
                 L"• NOS 補償：NOS DAC 特有の高域減衰をフラットへ戻します。"
               : L"• PEQ: 12-band precision parametric EQ.\n"
                 L"• Crossfeed / Spatial Audio: Natural out-of-head speaker staging for headphones.\n"
                 L"• NOS Comp: Corrects high-frequency Sinc roll-off on NOS DACs." });
    } else if (tab == 2) {
        // Filter Guide
        out.push_back({ L"aura-dpss-gauss (medium / long / xl)",
            ja ? L"【万能・おすすめ】クセが少なく濃密で滑らか。迷ったらまずこれを選べば間違いありません。"
               : L"[Balanced Default] Natural, dense, and versatile for every genre." });
        out.push_back({ L"aura-apod-minimax (Linear / Inter / Min)",
            ja ? L"【高解像・クリア】CD 音源のプリリンギングを抑えつつ輪郭をシャープに描きます。Linear=直線位相、Inter=中間位相、Min=最小位相。"
               : L"[High Resolution] Apodizing filters for sharp focus and clean CD playback." });
        out.push_back({ L"aura-analog-adaptive-transient / nonring-gauss / asym-transient",
            ja ? L"【自然・アナログ志向】リンギングを抑え、打楽器の立ち上がりや生楽器の自然さを重視。adaptive-transient は HPSS 保護で高域の伸びも両立します。"
               : L"[Natural / Analog] Time-domain priority for fatigue-free listening and natural transients." });
        out.push_back({ L"aura-hires-clean (Inter / Min)",
            ja ? L"【ハイレゾ専用】88.2 kHz 以上の音源向けに超高域を澄み切って伸ばします。Nx フィルターの定番です。"
               : L"[Hi-Res Dedicated] Clean, airy extension tailored for 88.2 kHz+ sources." });
        out.push_back({ L"aura-wta-4m / 8m / 16m-106bit ＆ aura-sinc-4m / 8m / 16m-nupols",
            ja ? L"【超長タップ最高峰・GPU 推奨】400 万〜1,600 万タップで究極の空間精度を追求するフラッグシップ系統（遅延 3〜12 秒）。"
               : L"[Flagship Long-Tap, GPU Recommended] 4M–16M taps for ultimate spatial accuracy (3–12 s delay)." });
    } else {
        // Modulator & Shaper Guide
        out.push_back({ L"SDM9 Balanced / Precision 512 (DSD)",
            ja ? L"【DSD 1 ループ最高純度・おすすめ】低負荷ながら 9 次 NTF で極めて静粛かつクリアな DSD 変換を実現します。"
               : L"[Recommended 1-Loop DSD] Lightweight 9th-order NTF with ultra-clean silence." });
        out.push_back({ L"Aurallis7-256 / 512 (AVX2 / AKM / Optimized / Super / ISI)",
            ja ? L"【DSD トレリス最高峰】先読み探索で最適な 1-bit 列を決定。AVX2 系は高速、AKM 系は低 OOB＋2 次 Volterra ISI 強化、ISI 系はディスクリート 1-bit 向け。"
               : L"[Flagship Trellis DSD] Look-ahead beam search modulators. AVX2 is fast; AKM reduces OOB + Volterra ISI; ISI targets discrete 1-bit DACs." });
        out.push_back({ L"SDM7 / SDM5 (DSD)",
            ja ? L"【DSD 軽快・安定】CPU 負荷を最小限に抑えたい場合や、他作業と並行する際の安定再生に最適です。"
               : L"[Lightweight DSD] Minimal CPU load and rock-solid stability." });
        out.push_back({ L"shaper-aurallis / shaper-r2r / shaper-15 / 9 / 5 (PCM)",
            ja ? L"• shaper-aurallis：M=4 先読みで帯域外ノイズを大幅低減（PCM おすすめ）。\n"
                 L"• shaper-r2r：NOS R-2R DAC のゼロクロス歪みを抑える専用シェーパー。\n"
                 L"• shaper-15 / 9 / 5：レートに応じた高次ノイズシェーパー（352.8k+ なら 15、万能は 5）。"
               : L"• shaper-aurallis: M=4 look-ahead low-OOB shaper (PCM recommended).\n"
                 L"• shaper-r2r: Zero-cross dispersal shaper for NOS R-2R DACs.\n"
                 L"• shaper-15 / 9 / 5: Multi-order shapers matched to PCM sample rate." });
    }
    return out;
}

} // namespace guide
} // namespace aurallis
