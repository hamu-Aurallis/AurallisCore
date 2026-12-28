#pragma once

#define NOMINMAX
#include <d2d1_1.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "audio_tags.hpp"
#include "gpu_context.hpp"
#include "lyrics.hpp"
#include "spectrum_state.hpp"
#include "theme.hpp"
#include "widgets.hpp"

namespace aurallis::nowplaying {

struct MiniPlayerLayout {
    D2D1_RECT_F card{};
    D2D1_RECT_F art{};
    D2D1_RECT_F text_area{};
    D2D1_RECT_F prev_btn{};
    D2D1_RECT_F play_btn{};
    D2D1_RECT_F next_btn{};
    D2D1_RECT_F expand_btn{};
    D2D1_RECT_F progress_bar{};
    bool visible = false;
};

struct FullscreenLayout {
    D2D1_RECT_F bounds{};
    D2D1_RECT_F close_btn{};
    D2D1_RECT_F route_area{};
    D2D1_RECT_F art_rect{};
    D2D1_RECT_F detail_rect{};
    D2D1_RECT_F spec_rect{};
    D2D1_RECT_F title_rect{};
    D2D1_RECT_F waveform_btn{};
    D2D1_RECT_F subtitle_rect{};
    D2D1_RECT_F badge_rect{};
    D2D1_RECT_F seek_rect{};
    D2D1_RECT_F shuffle_btn{};
    D2D1_RECT_F prev_btn{};
    D2D1_RECT_F play_btn{};
    D2D1_RECT_F next_btn{};
    D2D1_RECT_F repeat_btn{};
    D2D1_RECT_F fav_btn{};
    D2D1_RECT_F right_card{};
    D2D1_RECT_F tab_lyrics{};
    D2D1_RECT_F tab_queue{};
    D2D1_RECT_F refresh_btn{};
    D2D1_RECT_F source_badge{};
    D2D1_RECT_F list_clip{};
    bool show_spectrum = false;
};

struct ListScrollbar {
    bool visible = false;
    D2D1_RECT_F track{};
    D2D1_RECT_F thumb{};
    float max_scroll = 0.0f;
};

constexpr float kLyricRowH = 46.0f;
constexpr float kPlainLyricRowH = 30.0f;
constexpr float kQueueRowH = 52.0f;

// =========================================================================
// Crisp Vector Micro-Icons (Zero Unicode/Emoji Fallback Glyphs!)
// =========================================================================
inline void DrawChevronGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                             float cx, float cy, float s, bool up, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    float d = up ? -1.0f : 1.0f;
    ctx->DrawLine(D2D1::Point2F(cx - s, cy - d * s * 0.45f), D2D1::Point2F(cx, cy + d * s * 0.45f), br, 1.7f);
    ctx->DrawLine(D2D1::Point2F(cx, cy + d * s * 0.45f), D2D1::Point2F(cx + s, cy - d * s * 0.45f), br, 1.7f);
}

inline void DrawCloseXGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                            float cx, float cy, float s, const D2D1_COLOR_F& col, float stroke = 1.6f) {
    auto* br = gpu.Solid(col);
    ctx->DrawLine(D2D1::Point2F(cx - s, cy - s), D2D1::Point2F(cx + s, cy + s), br, stroke);
    ctx->DrawLine(D2D1::Point2F(cx + s, cy - s), D2D1::Point2F(cx - s, cy + s), br, stroke);
}

inline void DrawWaveformGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                              float cx, float cy, float s, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    static constexpr float kH[5] = { 0.42f, 0.85f, 1.0f, 0.68f, 0.36f };
    float gap = s * 0.46f;
    float bw = std::max(1.8f, s * 0.24f);
    float x0 = cx - gap * 2.0f;
    for (int i = 0; i < 5; ++i) {
        float x = x0 + i * gap;
        float hh = s * kH[i];
        ctx->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x - bw * 0.5f, cy - hh, x + bw * 0.5f, cy + hh), bw * 0.5f, bw * 0.5f), br);
    }
}

inline void DrawDragHandleGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                                float cx, float cy, float hw, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    float dy = 3.2f;
    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - hw, cy - dy - 1.0f, cx + hw, cy - dy + 1.0f), 1.0f, 1.0f), br);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - hw, cy + dy - 1.0f, cx + hw, cy + dy + 1.0f), 1.0f, 1.0f), br);
}

inline ListScrollbar ComputeListScrollbar(const D2D1_RECT_F& clip, float scroll_y, float total_h) {
    ListScrollbar sb{};
    float view_h = std::max(1.0f, theme::RectH(clip));
    sb.max_scroll = std::max(0.0f, total_h - view_h);
    if (sb.max_scroll <= 1.0f) return sb;
    sb.visible = true;
    sb.track = D2D1::RectF(clip.right - 11.0f, clip.top + 3.0f, clip.right - 1.0f, clip.bottom - 3.0f);
    float track_h = std::max(1.0f, theme::RectH(sb.track));
    float bar_h = std::clamp(track_h * (view_h / std::max(1.0f, total_h)), 30.0f, track_h);
    float frac = std::clamp(scroll_y / sb.max_scroll, 0.0f, 1.0f);
    float bar_y = sb.track.top + frac * (track_h - bar_h);
    sb.thumb = D2D1::RectF(sb.track.left + 1.5f, bar_y, sb.track.right - 1.5f, bar_y + bar_h);
    return sb;
}

inline float ComputeLyricsTotalHeight(const TrackLyrics& lyr, bool has_lyrics, float view_h) {
    if (!has_lyrics) return 0.0f;
    if (lyr.is_synced) {
        float pad = view_h * 0.36f;
        return pad + static_cast<float>(lyr.synced_lines.size()) * kLyricRowH + pad;
    }
    int lines = 1;
    for (wchar_t c : lyr.plain_text) if (c == L'\n') ++lines;
    return 28.0f + static_cast<float>(lines) * kPlainLyricRowH;
}

inline MiniPlayerLayout ComputeMiniPlayerLayout(const D2D1_RECT_F& footer_rect, float left_limit, float right_limit) {
    MiniPlayerLayout m{};
    float avail_w = right_limit - left_limit;
    if (avail_w < 230.0f) { m.visible = false; return m; }
    m.visible = true;
    float pill_w = std::min(avail_w, 550.0f);
    float cx = (left_limit + right_limit) * 0.5f;
    float fh = theme::RectH(footer_rect);
    float ph = std::min(fh - 12.0f, 54.0f);
    float py = footer_rect.top + (fh - ph) * 0.5f;
    m.card = D2D1::RectF(cx - pill_w * 0.5f, py, cx + pill_w * 0.5f, py + ph);

    float art_s = ph - 12.0f;
    m.art = D2D1::RectF(m.card.left + 8.0f, m.card.top + 5.0f, m.card.left + 8.0f + art_s, m.card.top + 5.0f + art_s);

    float cy = (m.card.top + m.card.bottom - 2.0f) * 0.5f;
    float btn_s = 28.0f;
    float play_s = 32.0f;
    float exp_w = 24.0f;
    m.expand_btn = D2D1::RectF(m.card.right - 8.0f - exp_w, cy - btn_s * 0.5f, m.card.right - 8.0f, cy + btn_s * 0.5f);
    m.next_btn   = D2D1::RectF(m.expand_btn.left - 4.0f - btn_s, cy - btn_s * 0.5f, m.expand_btn.left - 4.0f, cy + btn_s * 0.5f);
    m.play_btn   = D2D1::RectF(m.next_btn.left - 5.0f - play_s, cy - play_s * 0.5f, m.next_btn.left - 5.0f, cy + play_s * 0.5f);
    m.prev_btn   = D2D1::RectF(m.play_btn.left - 5.0f - btn_s, cy - btn_s * 0.5f, m.play_btn.left - 5.0f, cy + btn_s * 0.5f);

    m.text_area = D2D1::RectF(m.art.right + 10.0f, m.card.top + 4.0f, m.prev_btn.left - 8.0f, m.card.bottom - 5.0f);
    m.progress_bar = D2D1::RectF(m.card.left + 8.0f, m.card.bottom - 3.0f, m.card.right - 8.0f, m.card.bottom - 0.8f);
    return m;
}

inline void DrawMiniPlayer(GpuContext& gpu, ID2D1DeviceContext* ctx, const MiniPlayerLayout& m,
                           const D2D1_RECT_F& footer_origin,
                           ID2D1Bitmap* art_bmp,
                           bool has_track, const TrackInfo& tr,
                           bool external_active, const std::wstring& ext_title, const std::wstring& ext_sub,
                           bool is_playing, double pos_sec, double dur_sec,
                           bool is_error, const std::wstring& err_text,
                           bool overlay_open, int hover_id, int pressed_id, bool ja) {
    if (!m.visible) return;
    auto loc = [&](const D2D1_RECT_F& wr) {
        return D2D1::RectF(wr.left - footer_origin.left, wr.top - footer_origin.top,
                           wr.right - footer_origin.left, wr.bottom - footer_origin.top);
    };

    D2D1_RECT_F card = loc(m.card);
    bool card_hov = (hover_id == 700 || hover_id == 704);
    D2D1_COLOR_F bg = overlay_open
        ? (theme::IsLightMode() ? Rgba(248, 240, 222) : Rgba(34, 32, 26))
        : (card_hov ? theme::BgControlHov : theme::BgCard);
    D2D1_COLOR_F bdr = (overlay_open || card_hov) ? theme::Gold : theme::BorderControl;
    ctx->FillRoundedRectangle(D2D1::RoundedRect(card, 9.0f, 9.0f), gpu.Solid(bg));
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(card, 9.0f, 9.0f), gpu.Solid(bdr), overlay_open ? 1.3f : 1.0f);

    // Album art thumbnail
    D2D1_RECT_F ar = loc(m.art);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 6.0f, 6.0f), gpu.Solid(theme::BgOled));
    if (art_bmp && has_track) {
        ctx->PushAxisAlignedClip(ar, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        ctx->DrawBitmap(art_bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        ctx->PopAxisAlignedClip();
    } else {
        D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
        float r0 = theme::RectW(ar) * 0.30f;
        ctx->DrawEllipse(D2D1::Ellipse(ac, r0, r0), gpu.Solid(theme::BorderControl), 1.2f);
        ctx->FillEllipse(D2D1::Ellipse(ac, r0 * 0.30f, r0 * 0.30f), gpu.Solid(theme::GoldOnOled));
    }
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(ar, 6.0f, 6.0f), gpu.Solid(theme::BorderSubtle), 0.9f);

    // Title + Artist text
    D2D1_RECT_F ta = loc(m.text_area);
    float mid_y = (ta.top + ta.bottom) * 0.5f;
    std::wstring title_str, sub_str;
    D2D1_COLOR_F sub_col = theme::TextMuted;
    if (has_track) {
        title_str = tr.title;
        sub_str = tr.artist;
        if (!tr.album.empty()) {
            if (!sub_str.empty()) sub_str += L" · ";
            sub_str += tr.album;
        }
        if (sub_str.empty()) sub_str = tr.FormatBadge(false);
    } else if (external_active) {
        title_str = ext_title.empty() ? (ja ? L"外部入力 再生中" : L"External Input Active") : ext_title;
        sub_str = ext_sub;
    } else if (is_error && !err_text.empty()) {
        title_str = ja ? L"確認が必要" : L"Attention";
        sub_str = err_text;
        sub_col = theme::CoralRed;
    } else {
        title_str = ja ? L"再生中のトラックはありません" : L"Not Playing";
        sub_str = ja ? L"クリックして全画面プレーヤーを開く" : L"Click to open Now Playing";
    }
    gpu.DrawTextEllipsis(title_str, gpu.Fonts().ui_bold.Get(),
                         D2D1::RectF(ta.left, ta.top + 1.0f, ta.right, mid_y + 2.0f),
                         has_track ? theme::TextPrimary : theme::TextSecondary);
    gpu.DrawTextEllipsis(sub_str, gpu.Fonts().ui_xs.Get(),
                         D2D1::RectF(ta.left, mid_y + 1.0f, ta.right, ta.bottom),
                         sub_col);

    // Crisp Vector Transport Buttons (Prev, Play/Pause, Next, Expand chevron)
    auto draw_mini_icon = [&](const D2D1_RECT_F& wr, widgets::TransportIcon icon, int bid, bool primary) {
        D2D1_RECT_F r = loc(wr);
        bool hov = (hover_id == bid);
        bool prs = (pressed_id == bid);
        float cx = (r.left + r.right) * 0.5f;
        float cy = (r.top + r.bottom) * 0.5f;
        if (primary) {
            D2D1_COLOR_F fill = prs ? theme::GoldDim : (hov ? theme::GoldBright : theme::Gold);
            float rad = std::min(theme::RectW(r), theme::RectH(r)) * 0.48f;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(fill));
            widgets::DrawTransportGlyph(gpu, ctx, cx, cy, 6.2f, icon, Rgba(15, 19, 27));
        } else {
            if (hov || prs) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f),
                                          gpu.Solid(prs ? theme::BgControlAct : theme::BgControl));
            }
            D2D1_COLOR_F fg = hov ? theme::GoldBright : theme::TextPrimary;
            widgets::DrawTransportGlyph(gpu, ctx, cx, cy, 5.4f, icon, fg);
        }
    };
    draw_mini_icon(m.prev_btn, widgets::TransportIcon::Prev, 701, false);
    draw_mini_icon(m.play_btn, is_playing ? widgets::TransportIcon::Pause : widgets::TransportIcon::Play, 702, true);
    draw_mini_icon(m.next_btn, widgets::TransportIcon::Next, 703, false);

    // Vector chevron expand indicator
    {
        D2D1_RECT_F er = loc(m.expand_btn);
        bool hov = (hover_id == 704);
        if (hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(er, 6.0f, 6.0f), gpu.Solid(theme::BgControl));
        DrawChevronGlyph(gpu, ctx, (er.left + er.right) * 0.5f, (er.top + er.bottom) * 0.5f,
                         4.5f, !overlay_open, hov ? theme::GoldBright : theme::TextSecondary);
    }

    // Bottom progress line
    D2D1_RECT_F pb = loc(m.progress_bar);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(pb, 1.2f, 1.2f), gpu.Solid(theme::BgOled));
    if (has_track && dur_sec > 0.1) {
        float frac = static_cast<float>(std::clamp(pos_sec / dur_sec, 0.0, 1.0));
        if (frac > 0.002f) {
            D2D1_RECT_F fill = D2D1::RectF(pb.left, pb.top, pb.left + theme::RectW(pb) * frac, pb.bottom);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(fill, 1.2f, 1.2f), gpu.Solid(theme::Gold));
        }
    }
}

inline FullscreenLayout ComputeFullscreenLayout(float W, float H, float ui_sc, bool show_spectrum) {
    FullscreenLayout f{};
    f.bounds = D2D1::RectF(0.0f, 0.0f, W, H);
    f.show_spectrum = show_spectrum;
    float top_h = 56.0f;
    float pad = std::clamp(26.0f * ui_sc, 18.0f, 40.0f);
    f.close_btn = D2D1::RectF(W - pad - 104.0f, 12.0f, W - pad, 44.0f);
    f.route_area = D2D1::RectF(230.0f, 8.0f, f.close_btn.left - 14.0f, top_h - 8.0f);

    float content_t = top_h + 12.0f;
    float content_b = H - pad;
    float content_h = std::max(340.0f, content_b - content_t);
    float content_w = std::max(640.0f, W - pad * 2.0f);
    float col_gap = std::clamp(26.0f * ui_sc, 18.0f, 40.0f);

    // Always split strictly 50/50 down the center at any window or fullscreen width
    float left_w = std::max(300.0f, (content_w - col_gap) * 0.5f);
    float left_x0 = pad;
    float left_cx = left_x0 + left_w * 0.5f;

    float info_block_h = 194.0f;
    float spec_h = show_spectrum ? std::clamp(content_h * 0.175f, 114.0f, 148.0f) : 0.0f;
    float spec_gap = show_spectrum ? 12.0f : 0.0f;
    float max_art = std::min(left_w - 32.0f, content_h - info_block_h - spec_h - spec_gap - 18.0f);
    float art_sz = std::clamp(max_art, 156.0f, 500.0f);
    float total_left_h = art_sz + spec_gap + spec_h + 16.0f + info_block_h;
    float start_y = content_t + std::max(0.0f, (content_h - total_left_h) * 0.45f);

    f.art_rect = D2D1::RectF(left_cx - art_sz * 0.5f, start_y, left_cx + art_sz * 0.5f, start_y + art_sz);
    // Detail overlay expands slightly if jacket is compact so all rows stay spacious
    float det_w = std::max(art_sz, std::min(left_w - 20.0f, 440.0f));
    float det_h = std::max(art_sz, std::min(content_h - info_block_h - 16.0f, 400.0f));
    f.detail_rect = D2D1::RectF(left_cx - det_w * 0.5f, start_y, left_cx + det_w * 0.5f, start_y + det_h);

    float ctrl_w = std::min(left_w - 24.0f, std::max(art_sz + 48.0f, 380.0f));
    float cx0 = left_cx - ctrl_w * 0.5f;
    float cx1 = left_cx + ctrl_w * 0.5f;

    float below_art = f.art_rect.bottom;
    if (show_spectrum) {
        f.spec_rect = D2D1::RectF(cx0, below_art + spec_gap, cx1, below_art + spec_gap + spec_h);
        below_art = f.spec_rect.bottom;
    }

    float iy = below_art + 16.0f;
    float wf_sz = 32.0f;
    f.waveform_btn  = D2D1::RectF(cx1 - wf_sz, iy, cx1, iy + wf_sz);
    // Keep title visually centered while never overlapping waveform button
    f.title_rect    = D2D1::RectF(cx0 + wf_sz + 6.0f, iy, f.waveform_btn.left - 6.0f, iy + 32.0f);
    f.subtitle_rect = D2D1::RectF(cx0, iy + 34.0f, cx1, iy + 55.0f);
    f.badge_rect    = D2D1::RectF(cx0, iy + 58.0f, cx1, iy + 78.0f);
    f.seek_rect     = D2D1::RectF(cx0, iy + 90.0f, cx1, iy + 122.0f);

    float by = iy + 136.0f;
    float play_sz = 54.0f;
    float sm_sz = 40.0f;
    float gap_b = 12.0f;
    float sm_y  = by + (play_sz - sm_sz) * 0.5f;
    float total_tr_w = sm_sz * 5.0f + play_sz + gap_b * 5.0f;
    float tx = left_cx - total_tr_w * 0.5f;
    f.shuffle_btn = D2D1::RectF(tx, sm_y, tx + sm_sz, sm_y + sm_sz); tx += sm_sz + gap_b;
    f.prev_btn    = D2D1::RectF(tx, sm_y, tx + sm_sz, sm_y + sm_sz); tx += sm_sz + gap_b;
    f.play_btn    = D2D1::RectF(tx, by,   tx + play_sz, by + play_sz); tx += play_sz + gap_b;
    f.next_btn    = D2D1::RectF(tx, sm_y, tx + sm_sz, sm_y + sm_sz); tx += sm_sz + gap_b;
    f.repeat_btn  = D2D1::RectF(tx, sm_y, tx + sm_sz, sm_y + sm_sz); tx += sm_sz + gap_b;
    f.fav_btn     = D2D1::RectF(tx, sm_y, tx + sm_sz, sm_y + sm_sz);

    // Right column (~56%): Segmented Tabs (Lyrics | Queue) + Content Card
    float right_x0 = left_x0 + left_w + col_gap;
    f.right_card = D2D1::RectF(right_x0, content_t, W - pad, content_b);

    float tab_y = f.right_card.top + 14.0f;
    float tab_h = 34.0f;
    float tab_w = 116.0f;
    f.tab_lyrics = D2D1::RectF(f.right_card.left + 16.0f, tab_y, f.right_card.left + 16.0f + tab_w, tab_y + tab_h);
    f.tab_queue  = D2D1::RectF(f.tab_lyrics.right + 8.0f, tab_y, f.tab_lyrics.right + 8.0f + tab_w, tab_y + tab_h);

    f.refresh_btn  = D2D1::RectF(f.right_card.right - 16.0f - 88.0f, tab_y + 2.0f, f.right_card.right - 16.0f, tab_y + tab_h - 2.0f);
    f.source_badge = D2D1::RectF(f.refresh_btn.left - 118.0f, tab_y + 5.0f, f.refresh_btn.left - 8.0f, tab_y + tab_h - 5.0f);
    f.list_clip    = D2D1::RectF(f.right_card.left + 12.0f, tab_y + tab_h + 14.0f, f.right_card.right - 10.0f, f.right_card.bottom - 12.0f);
    return f;
}

inline int FindActiveLyricIndex(const TrackLyrics& lyr, double pos_sec) {
    if (!lyr.is_synced || lyr.synced_lines.empty()) return -1;
    double t = pos_sec + 0.12;
    int active = -1;
    for (int i = 0; i < static_cast<int>(lyr.synced_lines.size()); ++i) {
        if (lyr.synced_lines[static_cast<size_t>(i)].time_sec <= t) active = i;
        else break;
    }
    return active;
}

struct FullscreenDrawState {
    ID2D1Bitmap* art_bmp = nullptr;
    ID2D1Bitmap* art_blur_bmp = nullptr;
    bool has_track = false;
    TrackInfo track{};
    bool is_playing = false;
    double pos_sec = 0.0;
    double dur_sec = 0.0;
    bool shuffle = false;
    int repeat_mode = 0;
    bool is_favorite = false;
    bool show_spectrum = false;
    bool show_detail = false;
    const SpectrumState* spectrum = nullptr;
    std::string state_kind;
    // Detailed top signal path line (line1 = I/O + precision, line2 = Filter / Modulator / DSP / PEQ)
    std::wstring route_line1;
    std::wstring route_line2;
    std::wstring precision_badge;
    std::vector<std::pair<std::wstring, std::wstring>> detail_rows;
    int right_tab = 0; // 0 = Lyrics, 1 = Queue
    bool lyrics_loading = false;
    bool has_lyrics = false;
    TrackLyrics lyrics{};
    float lyrics_scroll_y = 0.0f;
    float queue_scroll_y = 0.0f;
    const std::vector<TrackInfo>* queue = nullptr;
    int queue_playing_idx = -1;
    int hover_id = 0;
    int pressed_id = 0;
    bool hover_scrollbar = false;
    bool dragging_scrollbar = false;
    int hover_lyric_idx = -1;
    int hover_queue_idx = -1;
    int hover_queue_sub = 0; // 0=row, 1=drag(=), 2=remove(x)
    int drag_queue_idx = -1;
    int drag_queue_target = -1;
    std::function<ID2D1Bitmap*(const TrackInfo&)> get_track_thumb;
    bool ja = true;
};

inline void DrawFullscreenNowPlaying(GpuContext& gpu, ID2D1DeviceContext* ctx,
                                     const FullscreenLayout& f, const FullscreenDrawState& st) {
    float W = theme::RectW(f.bounds);
    float H = theme::RectH(f.bounds);
    auto T = [&](const wchar_t* ja, const wchar_t* en) -> std::wstring { return st.ja ? ja : en; };
    bool lm = theme::IsLightMode();

    // 1. Base backdrop + Blurred Album Jacket Background (matching Android PlayerScreens.kt)
    widgets::DrawWindowBackdrop(gpu, ctx, W, H);
    if (st.art_blur_bmp && st.has_track) {
        D2D1_SIZE_F bsz = st.art_blur_bmp->GetSize();
        if (bsz.width > 1.0f && bsz.height > 1.0f) {
            // Cover-fill preserving aspect ratio (with slight 1.08x bleed so edges stay soft)
            float sc = std::max(W / bsz.width, H / bsz.height) * 1.08f;
            float dw = bsz.width * sc;
            float dh = bsz.height * sc;
            D2D1_RECT_F dst = D2D1::RectF((W - dw) * 0.5f, (H - dh) * 0.5f, (W + dw) * 0.5f, (H + dh) * 0.5f);
            ctx->PushAxisAlignedClip(f.bounds, D2D1_ANTIALIAS_MODE_ALIASED);
            ctx->DrawBitmap(st.art_blur_bmp, dst, lm ? 0.24f : 0.36f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            ctx->PopAxisAlignedClip();
        }
        ctx->FillRectangle(f.bounds, gpu.Solid(lm ? Rgba(246, 250, 255, 0.72f) : Rgba(10, 13, 20, 0.62f)));
    } else {
        ctx->FillRectangle(f.bounds, gpu.Solid(lm ? Rgba(246, 250, 255, 0.86f) : Rgba(10, 13, 20, 0.88f)));
    }

    // 2. Top Header Bar ("Aurallis Core Player" + Detailed Signal Path + Close)
    ctx->FillRectangle(D2D1::RectF(0.0f, 0.0f, W, 56.0f),
                       gpu.Solid(lm ? Rgba(255, 255, 255, 0.76f) : Rgba(14, 18, 28, 0.78f)));
    ctx->DrawLine(D2D1::Point2F(0.0f, 56.0f), D2D1::Point2F(W, 56.0f), gpu.Solid(theme::BorderSubtle), 1.0f);

    gpu.DrawTextEllipsis(L"Aurallis Core Player", gpu.Fonts().card_title.Get(),
                         D2D1::RectF(26.0f, 12.0f, 224.0f, 44.0f), theme::GoldBright);

    // Rich 2-line Signal Path strip (Line 1: Input -> Output / Rate / Precision, Line 2: Filter / Modulator / Pre-DSP / PEQ / Organic)
    {
        float rx0 = f.route_area.left;
        float rx1 = f.route_area.right;
        if (rx1 - rx0 > 180.0f) {
            float ry_mid = (f.route_area.top + f.route_area.bottom) * 0.5f;
            float text_x0 = rx0;
            if (!st.precision_badge.empty()) {
                float bw = 88.0f;
                D2D1_RECT_F pb = D2D1::RectF(rx0, ry_mid - 11.0f, rx0 + bw, ry_mid + 11.0f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(pb, 10.0f, 10.0f), gpu.Solid(theme::GoldDarkBg));
                ctx->DrawRoundedRectangle(D2D1::RoundedRect(pb, 10.0f, 10.0f), gpu.Solid(theme::GoldDim), 1.0f);
                gpu.DrawTextEllipsis(st.precision_badge, gpu.Fonts().mono_small.Get(), pb, theme::GoldBright,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                text_x0 = pb.right + 10.0f;
            }
            gpu.DrawTextEllipsis(st.route_line1, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(text_x0, f.route_area.top, rx1, ry_mid + 1.0f),
                                 theme::TextPrimary);
            gpu.DrawTextEllipsis(st.route_line2, gpu.Fonts().ui_xs.Get(),
                                 D2D1::RectF(text_x0, ry_mid + 1.0f, rx1, f.route_area.bottom),
                                 theme::TextSecondary);
        }
    }

    // Close button (vector X + label)
    {
        bool hov = (st.hover_id == 710);
        bool prs = (st.pressed_id == 710);
        widgets::DrawButton(gpu, ctx, f.close_btn, T(L"閉じる", L"Close"), false, hov, prs, true);
        float xcx = f.close_btn.right - 18.0f;
        float xcy = (f.close_btn.top + f.close_btn.bottom) * 0.5f;
        DrawCloseXGlyph(gpu, ctx, xcx, xcy, 4.2f, hov ? theme::GoldBright : theme::TextSecondary, 1.5f);
    }

    // =========================================================================
    // 3. Left Column: Album Jacket (click for Details) + Optional Spectrum + Info + Seek + Transport
    // =========================================================================
    D2D1_RECT_F ar = f.art_rect;
    D2D1_RECT_F sh = D2D1::RectF(ar.left - 1.0f, ar.top + 6.0f, ar.right + 1.0f, ar.bottom + 11.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 16.0f, 16.0f),
                              gpu.Solid(lm ? Rgba(30, 48, 82, 0.15f) : Rgba(0, 0, 0, 0.55f)));
    ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 14.0f, 14.0f), gpu.Solid(theme::BgOled));
    if (st.art_bmp && st.has_track) {
        ctx->PushAxisAlignedClip(ar, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        ctx->DrawBitmap(st.art_bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        ctx->PopAxisAlignedClip();
    } else {
        D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
        float r0 = theme::RectW(ar) * 0.30f;
        ctx->DrawEllipse(D2D1::Ellipse(ac, r0, r0), gpu.Solid(theme::BorderControl), 2.0f);
        ctx->DrawEllipse(D2D1::Ellipse(ac, r0 * 0.68f, r0 * 0.68f), gpu.Solid(Rgba(212, 175, 106, 0.25f)), 1.0f);
        ctx->FillEllipse(D2D1::Ellipse(ac, r0 * 0.22f, r0 * 0.22f), gpu.Solid(theme::GoldOnOled));
    }
    if (st.has_track && st.track.IsHiRes() && !st.show_detail) {
        widgets::DrawQualityBadge(gpu, ctx,
                                  D2D1::RectF(ar.left + 12.0f, ar.bottom - 30.0f, ar.left + 64.0f, ar.bottom - 10.0f),
                                  st.track.IsDsd());
    }
    bool art_hov = (st.hover_id == 719);
    if (!st.show_detail && art_hov) {
        D2D1_RECT_F hint = D2D1::RectF(ar.right - 92.0f, ar.bottom - 30.0f, ar.right - 10.0f, ar.bottom - 10.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(hint, 10.0f, 10.0f), gpu.Solid(Rgba(12, 16, 24, 0.80f)));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(hint, 10.0f, 10.0f), gpu.Solid(theme::GoldDim), 1.0f);
        gpu.DrawTextEllipsis(T(L"詳細を表示", L"Track Info"), gpu.Fonts().ui_xs.Get(), hint, theme::GoldBright,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(ar, 14.0f, 14.0f),
                              gpu.Solid(art_hov ? theme::Gold : theme::BorderControl), art_hov ? 1.5f : 1.2f);

    // Jacket-Click Track & DSP Detail Overlay (matching Android PlayerScreens.kt!)
    if (st.show_detail) {
        D2D1_RECT_F dr = f.detail_rect;
        ctx->FillRoundedRectangle(D2D1::RoundedRect(dr, 14.0f, 14.0f),
                                  gpu.Solid(lm ? Rgba(250, 252, 255, 0.96f) : Rgba(12, 16, 24, 0.94f)));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(dr, 14.0f, 14.0f), gpu.Solid(theme::Gold), 1.4f);

        float dx0 = dr.left + 16.0f, dx1 = dr.right - 16.0f;
        float dy = dr.top + 12.0f;
        gpu.DrawTextEllipsis(T(L"曲・出力・DSP 詳細", L"Track & DSP Details"), gpu.Fonts().ui_bold.Get(),
                             D2D1::RectF(dx0, dy, dx1 - 90.0f, dy + 22.0f), theme::TextPrimary);
        if (!st.precision_badge.empty()) {
            gpu.DrawTextEllipsis(st.precision_badge, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(dx1 - 92.0f, dy, dx1, dy + 22.0f), theme::GoldBright,
                                 DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        dy += 26.0f;
        ctx->DrawLine(D2D1::Point2F(dx0, dy), D2D1::Point2F(dx1, dy), gpu.Solid(theme::BorderSubtle), 1.0f);
        dy += 8.0f;

        float footer_h_det = 24.0f;
        float avail_det_h = std::max(40.0f, (dr.bottom - footer_h_det - 6.0f) - dy);
        int max_rows = static_cast<int>(st.detail_rows.size());
        float row_step = (max_rows > 0) ? std::clamp(avail_det_h / static_cast<float>(max_rows), 18.0f, 26.0f) : 22.0f;
        float key_w = 88.0f;
        for (int i = 0; i < max_rows; ++i) {
            if (dy + row_step > dr.bottom - footer_h_det - 4.0f) break;
            gpu.DrawTextEllipsis(st.detail_rows[static_cast<size_t>(i)].first, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(dx0, dy, dx0 + key_w, dy + row_step), theme::Gold);
            gpu.DrawTextEllipsis(st.detail_rows[static_cast<size_t>(i)].second, gpu.Fonts().ui_xs.Get(),
                                 D2D1::RectF(dx0 + key_w + 6.0f, dy, dx1, dy + row_step), theme::TextPrimary);
            dy += row_step;
        }
        gpu.DrawTextEllipsis(T(L"クリックしてジャケットに戻る", L"Click to return to artwork"), gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(dx0, dr.bottom - footer_h_det, dx1, dr.bottom - 4.0f),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Optional Spectrum Analyzer + dB Meter OLED directly below the album jacket
    if (st.show_spectrum && st.spectrum) {
        widgets::DrawSpectrumOled(gpu, ctx, f.spec_rect, *st.spectrum, st.state_kind, true);
    }

    // Track Title + Right-Aligned Waveform Toggle Button
    std::wstring title = st.has_track ? st.track.title : T(L"トラックが選択されていません", L"No Track Selected");
    std::wstring sub;
    if (st.has_track) {
        sub = st.track.artist;
        if (!st.track.album.empty()) {
            if (!sub.empty()) sub += L"  ·  ";
            sub += st.track.album;
        }
    }
    gpu.DrawTextEllipsis(title, gpu.Fonts().display_med.Get(), f.title_rect,
                         theme::TextPrimary, DWRITE_TEXT_ALIGNMENT_CENTER);
    {
        bool w_hov = (st.hover_id == 718);
        bool w_prs = (st.pressed_id == 718);
        D2D1_COLOR_F w_bg = st.show_spectrum ? theme::GoldDarkBg : (w_prs ? theme::BgControlAct : (w_hov ? theme::BgControlHov : theme::BgControl));
        D2D1_COLOR_F w_bdr = st.show_spectrum ? theme::Gold : (w_hov ? theme::GoldDim : theme::BorderSubtle);
        D2D1_COLOR_F w_fg = st.show_spectrum ? theme::GoldBright : (w_hov ? theme::TextPrimary : theme::TextSecondary);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(f.waveform_btn, 8.0f, 8.0f), gpu.Solid(w_bg));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(f.waveform_btn, 8.0f, 8.0f), gpu.Solid(w_bdr), 1.0f);
        DrawWaveformGlyph(gpu, ctx,
                          (f.waveform_btn.left + f.waveform_btn.right) * 0.5f,
                          (f.waveform_btn.top + f.waveform_btn.bottom) * 0.5f,
                          7.5f, w_fg);
    }

    gpu.DrawTextEllipsis(sub, gpu.Fonts().ui_med.Get(), f.subtitle_rect,
                         theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (st.has_track) {
        std::wstring fmt = st.track.FormatBadge(true);
        if (!fmt.empty()) {
            gpu.DrawTextEllipsis(fmt, gpu.Fonts().mono_small.Get(), f.badge_rect,
                                 theme::Gold, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    // Interactive Seek Bar + Monospace Timestamps
    {
        float sy = f.seek_rect.top + 8.0f;
        D2D1_RECT_F trk = D2D1::RectF(f.seek_rect.left, sy - 2.5f, f.seek_rect.right, sy + 2.5f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(trk, 2.5f, 2.5f), gpu.Solid(theme::BgControl));
        double dur = st.dur_sec > 0.1 ? st.dur_sec : (st.has_track ? st.track.duration_sec : 0.0);
        float frac = (st.has_track && dur > 0.1) ? static_cast<float>(std::clamp(st.pos_sec / dur, 0.0, 1.0)) : 0.0f;
        float kx = trk.left + theme::RectW(trk) * frac;
        if (frac > 0.002f) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trk.left, trk.top, kx, trk.bottom), 2.5f, 2.5f),
                                      gpu.Solid(theme::Gold));
        }
        bool hov_s = (st.hover_id == 711);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, sy), hov_s ? 6.5f : 5.0f, hov_s ? 6.5f : 5.0f),
                         gpu.Solid(hov_s ? theme::GoldBright : theme::Gold));
        gpu.DrawTextEllipsis(TrackInfo::FormatTime(st.pos_sec), gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(f.seek_rect.left, sy + 9.0f, f.seek_rect.left + 80.0f, f.seek_rect.bottom),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_LEADING);
        gpu.DrawTextEllipsis(TrackInfo::FormatTime(dur), gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(f.seek_rect.right - 80.0f, sy + 9.0f, f.seek_rect.right, f.seek_rect.bottom),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Crisp Vector Circular Transport Buttons
    auto draw_ctrl = [&](const D2D1_RECT_F& r, widgets::TransportIcon icon, int bid, bool primary, bool active_acc) {
        bool hov = (st.hover_id == bid);
        bool prs = (st.pressed_id == bid);
        float cx = (r.left + r.right) * 0.5f;
        float cy = (r.top + r.bottom) * 0.5f;
        float rad = std::min(theme::RectW(r), theme::RectH(r)) * 0.48f;
        if (primary) {
            D2D1_COLOR_F fill = prs ? theme::GoldDim : (hov ? theme::GoldBright : theme::Gold);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(fill));
            widgets::DrawTransportGlyph(gpu, ctx, cx, cy, 9.5f, icon, Rgba(15, 19, 27));
        } else {
            D2D1_COLOR_F bg = active_acc ? theme::GoldDarkBg : (prs ? theme::BgControlAct : (hov ? theme::BgControlHov : theme::BgControl));
            D2D1_COLOR_F bdr = active_acc ? theme::Gold : (hov ? theme::GoldDim : theme::BorderSubtle);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(bg));
            ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(bdr), 1.0f);
            D2D1_COLOR_F fg = active_acc ? theme::GoldBright : (hov ? theme::TextPrimary : theme::TextSecondary);
            widgets::DrawTransportGlyph(gpu, ctx, cx, cy, 7.2f, icon, fg);
        }
    };
    draw_ctrl(f.shuffle_btn, widgets::TransportIcon::Shuffle, 712, false, st.shuffle);
    draw_ctrl(f.prev_btn,    widgets::TransportIcon::Prev,    713, false, false);
    draw_ctrl(f.play_btn,    st.is_playing ? widgets::TransportIcon::Pause : widgets::TransportIcon::Play, 714, true, false);
    draw_ctrl(f.next_btn,    widgets::TransportIcon::Next,    715, false, false);
    draw_ctrl(f.repeat_btn,  st.repeat_mode == 2 ? widgets::TransportIcon::RepeatOne : widgets::TransportIcon::Repeat, 716, false, st.repeat_mode > 0);
    // Vector Heart Favorite button
    {
        bool hov = (st.hover_id == 717);
        bool prs = (st.pressed_id == 717);
        float cx = (f.fav_btn.left + f.fav_btn.right) * 0.5f;
        float cy = (f.fav_btn.top + f.fav_btn.bottom) * 0.5f;
        float rad = std::min(theme::RectW(f.fav_btn), theme::RectH(f.fav_btn)) * 0.48f;
        D2D1_COLOR_F bg = st.is_favorite ? theme::GoldDarkBg : (prs ? theme::BgControlAct : (hov ? theme::BgControlHov : theme::BgControl));
        D2D1_COLOR_F bdr = st.is_favorite ? theme::Gold : (hov ? theme::GoldDim : theme::BorderSubtle);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(bg));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(bdr), 1.0f);
        widgets::DrawHeartIcon(gpu, ctx, D2D1::Point2F(cx, cy + 0.5f), 7.0f, st.is_favorite, hov, false);
    }

    // =========================================================================
    // 4. Right Column: Glass Panel with Lyrics (Draggable Scrollbar) | Queue (Art + Drag Handle)
    // =========================================================================
    D2D1_COLOR_F card_bg = lm ? Rgba(255, 255, 255, 0.78f) : Rgba(18, 23, 34, 0.78f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(f.right_card, 14.0f, 14.0f), gpu.Solid(card_bg));
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(f.right_card, 14.0f, 14.0f), gpu.Solid(theme::BorderSubtle), 1.0f);

    widgets::DrawPillToggle(gpu, ctx, f.tab_lyrics, T(L"歌詞", L"Lyrics"),
                            st.right_tab == 0, st.hover_id == 720, true, theme::Gold, false);
    widgets::DrawPillToggle(gpu, ctx, f.tab_queue, T(L"再生リスト", L"Queue"),
                            st.right_tab == 1, st.hover_id == 721, true, theme::Gold, false);

    if (st.right_tab == 0) {
        if (st.has_lyrics && !st.lyrics.source_label.empty()) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(f.source_badge, 10.0f, 10.0f), gpu.Solid(theme::BgControl));
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(f.source_badge, 10.0f, 10.0f), gpu.Solid(theme::BorderSubtle), 0.9f);
            gpu.DrawTextEllipsis(st.lyrics.source_label, gpu.Fonts().ui_xs.Get(), f.source_badge,
                                 theme::Gold, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        widgets::DrawButton(gpu, ctx, f.refresh_btn, T(L"再取得", L"Refresh"),
                            false, st.hover_id == 722, st.pressed_id == 722, st.has_track && !st.lyrics_loading);
    } else if (st.queue) {
        std::wstring cnt = std::to_wstring(st.queue->size()) + T(L" 曲", L" tracks");
        gpu.DrawTextEllipsis(cnt, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(f.tab_queue.right + 12.0f, f.tab_queue.top, f.right_card.right - 18.0f, f.tab_queue.bottom),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ctx->DrawLine(D2D1::Point2F(f.right_card.left + 14.0f, f.list_clip.top - 6.0f),
                  D2D1::Point2F(f.right_card.right - 14.0f, f.list_clip.top - 6.0f),
                  gpu.Solid(theme::BorderSubtle), 1.0f);

    ctx->PushAxisAlignedClip(f.list_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float view_h = theme::RectH(f.list_clip);

    auto draw_scrollbar = [&](const ListScrollbar& sb) {
        if (!sb.visible) return;
        ctx->FillRoundedRectangle(D2D1::RoundedRect(sb.track, 4.5f, 4.5f),
                                  gpu.Solid(lm ? Rgba(184, 198, 220, 0.35f) : Rgba(10, 14, 22, 0.55f)));
        D2D1_COLOR_F tc = st.dragging_scrollbar ? theme::GoldBright
                        : (st.hover_scrollbar ? theme::Gold : theme::BorderControl);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(sb.thumb, 3.5f, 3.5f), gpu.Solid(tc));
    };

    if (st.right_tab == 0) {
        // ---- LYRICS PANEL (Smooth 60-240fps Scroll + Draggable Scrollbar) ----
        if (!st.has_track) {
            gpu.DrawTextEllipsis(T(L"曲を再生すると歌詞が表示されます", L"Play a track to display lyrics"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (st.lyrics_loading) {
            gpu.DrawTextEllipsis(T(L"歌詞を取得しています…", L"Fetching lyrics…"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::Gold,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (!st.has_lyrics) {
            gpu.DrawTextEllipsis(T(L"歌詞が見つかりませんでした（右上の「再取得」または .lrc ファイルを配置してください）",
                                   L"No lyrics found (try Refresh or place a matching .lrc file)"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            float total_h = ComputeLyricsTotalHeight(st.lyrics, st.has_lyrics, view_h);
            ListScrollbar sb = ComputeListScrollbar(f.list_clip, st.lyrics_scroll_y, total_h);
            float right_e = f.list_clip.right - (sb.visible ? 16.0f : 6.0f);

            if (st.lyrics.is_synced) {
                int active_idx = FindActiveLyricIndex(st.lyrics, st.pos_sec);
                float pad_top = view_h * 0.36f;
                int n = static_cast<int>(st.lyrics.synced_lines.size());
                for (int i = 0; i < n; ++i) {
                    float y = f.list_clip.top + pad_top + i * kLyricRowH - st.lyrics_scroll_y;
                    if (y + kLyricRowH < f.list_clip.top - 10.0f) continue;
                    if (y > f.list_clip.bottom + 10.0f) break;
                    D2D1_RECT_F row = D2D1::RectF(f.list_clip.left + 8.0f, y, right_e, y + kLyricRowH - 4.0f);
                    bool is_act = (i == active_idx);
                    bool is_hov = (i == st.hover_lyric_idx);
                    if (is_act) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f),
                                                  gpu.Solid(lm ? Rgba(236, 206, 138, 0.24f) : Rgba(212, 175, 106, 0.15f)));
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(row.left + 3.0f, row.top + 8.0f, row.left + 6.5f, row.bottom - 8.0f), 2.0f, 2.0f),
                                                  gpu.Solid(theme::Gold));
                    } else if (is_hov) {
                        ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), gpu.Solid(theme::BgControl));
                    }
                    D2D1_COLOR_F col = is_act ? theme::TextPrimary : (is_hov ? theme::TextSecondary : theme::TextMuted);
                    IDWriteTextFormat* tf = is_act ? gpu.Fonts().card_title.Get() : gpu.Fonts().ui_med.Get();
                    D2D1_RECT_F tr = D2D1::RectF(row.left + 16.0f, row.top, row.right - (is_hov ? 64.0f : 16.0f), row.bottom);
                    gpu.DrawTextEllipsis(st.lyrics.synced_lines[static_cast<size_t>(i)].text, tf, tr, col,
                                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    if (is_hov) {
                        gpu.DrawTextEllipsis(TrackInfo::FormatTime(st.lyrics.synced_lines[static_cast<size_t>(i)].time_sec),
                                             gpu.Fonts().mono_small.Get(),
                                             D2D1::RectF(row.right - 60.0f, row.top, row.right - 10.0f, row.bottom),
                                             theme::Gold, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    }
                }
            } else {
                std::vector<std::wstring> lines;
                size_t p = 0;
                while (p <= st.lyrics.plain_text.size()) {
                    size_t nl = st.lyrics.plain_text.find(L'\n', p);
                    std::wstring ln = (nl == std::wstring::npos) ? st.lyrics.plain_text.substr(p) : st.lyrics.plain_text.substr(p, nl - p);
                    if (!ln.empty() && ln.back() == L'\r') ln.pop_back();
                    lines.push_back(std::move(ln));
                    if (nl == std::wstring::npos) break;
                    p = nl + 1;
                }
                for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
                    float y = f.list_clip.top + 14.0f + i * kPlainLyricRowH - st.lyrics_scroll_y;
                    if (y + kPlainLyricRowH < f.list_clip.top) continue;
                    if (y > f.list_clip.bottom) break;
                    gpu.DrawTextEllipsis(lines[static_cast<size_t>(i)], gpu.Fonts().ui_med.Get(),
                                         D2D1::RectF(f.list_clip.left + 16.0f, y, right_e - 8.0f, y + kPlainLyricRowH),
                                         theme::TextPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }
            }
            draw_scrollbar(sb);
        }
    } else {
        // ---- PLAYBACK QUEUE PANEL (Per-Track Jacket Thumbnail + Drag-to-Reorder '=' Handle) ----
        if (!st.queue || st.queue->empty()) {
            gpu.DrawTextEllipsis(T(L"再生リストは空です", L"Queue is empty"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            int n = static_cast<int>(st.queue->size());
            float total_h = n * kQueueRowH;
            ListScrollbar sb = ComputeListScrollbar(f.list_clip, st.queue_scroll_y, total_h);
            float qsc = std::clamp(st.queue_scroll_y, 0.0f, sb.max_scroll);
            int first = std::max(0, static_cast<int>(std::floor(qsc / kQueueRowH)));
            int last = std::min(n - 1, static_cast<int>(std::ceil((qsc + view_h) / kQueueRowH)));
            float right_e = f.list_clip.right - (sb.visible ? 16.0f : 4.0f);

            for (int i = first; i <= last; ++i) {
                const auto& qtr = (*st.queue)[static_cast<size_t>(i)];
                float y = f.list_clip.top + i * kQueueRowH - qsc;
                D2D1_RECT_F row = D2D1::RectF(f.list_clip.left + 2.0f, y + 2.0f, right_e, y + kQueueRowH - 2.0f);
                bool is_cur = (i == st.queue_playing_idx);
                bool is_drag = (i == st.drag_queue_idx);
                bool is_hov = (i == st.hover_queue_idx);
                if (is_drag) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f),
                                              gpu.Solid(lm ? Rgba(242, 222, 168, 0.55f) : Rgba(70, 56, 28, 0.65f)));
                    ctx->DrawRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), gpu.Solid(theme::GoldBright), 1.4f);
                } else if (is_cur) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), gpu.Solid(theme::GoldDarkBg));
                    ctx->DrawRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), gpu.Solid(theme::GoldDim), 1.0f);
                } else if (is_hov) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), gpu.Solid(theme::BgControl));
                }

                float cy = (row.top + row.bottom) * 0.5f;
                // Left index or vector play indicator
                if (is_cur) {
                    widgets::DrawTransportGlyph(gpu, ctx, row.left + 16.0f, cy, 4.5f, widgets::TransportIcon::Play, theme::GoldBright);
                } else {
                    gpu.DrawTextEllipsis(std::to_wstring(i + 1), gpu.Fonts().mono_small.Get(),
                                         D2D1::RectF(row.left + 2.0f, row.top, row.left + 30.0f, row.bottom),
                                         theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }

                // Small 36x36 rounded track jacket thumbnail on the left of each queue item
                float jsz = 36.0f;
                D2D1_RECT_F jr = D2D1::RectF(row.left + 32.0f, cy - jsz * 0.5f, row.left + 32.0f + jsz, cy + jsz * 0.5f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(jr, 5.0f, 5.0f), gpu.Solid(theme::BgOled));
                ID2D1Bitmap* jbmp = st.get_track_thumb ? st.get_track_thumb(qtr) : nullptr;
                if (jbmp) {
                    ctx->PushAxisAlignedClip(jr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    ctx->DrawBitmap(jbmp, jr, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    ctx->PopAxisAlignedClip();
                } else {
                    D2D1_POINT_2F jc{ (jr.left + jr.right) * 0.5f, (jr.top + jr.bottom) * 0.5f };
                    ctx->DrawEllipse(D2D1::Ellipse(jc, 10.0f, 10.0f), gpu.Solid(theme::BorderControl), 1.0f);
                    ctx->FillEllipse(D2D1::Ellipse(jc, 3.2f, 3.2f), gpu.Solid(theme::GoldOnOled));
                }
                ctx->DrawRoundedRectangle(D2D1::RoundedRect(jr, 5.0f, 5.0f), gpu.Solid(theme::BorderSubtle), 0.8f);

                // Right-side controls: Drag Handle '=' (sub 1) + Remove 'x' (sub 2)
                float btn_w = 28.0f, btn_h = 28.0f;
                D2D1_RECT_F rm_r   = D2D1::RectF(row.right - 6.0f - btn_w, cy - btn_h * 0.5f, row.right - 6.0f, cy + btn_h * 0.5f);
                D2D1_RECT_F drag_r = D2D1::RectF(rm_r.left - 4.0f - btn_w, cy - btn_h * 0.5f, rm_r.left - 4.0f, cy + btn_h * 0.5f);
                D2D1_RECT_F dur_r  = D2D1::RectF(drag_r.left - 54.0f, row.top, drag_r.left - 8.0f, row.bottom);

                float tx0 = jr.right + 10.0f;
                gpu.DrawTextEllipsis(qtr.title, is_cur ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                                     D2D1::RectF(tx0, row.top + 5.0f, dur_r.left - 6.0f, cy + 1.0f),
                                     is_cur ? theme::GoldBright : theme::TextPrimary);
                std::wstring qsub = qtr.artist;
                if (!qtr.album.empty()) { if (!qsub.empty()) qsub += L" · "; qsub += qtr.album; }
                gpu.DrawTextEllipsis(qsub, gpu.Fonts().ui_xs.Get(),
                                     D2D1::RectF(tx0, cy + 1.0f, dur_r.left - 6.0f, row.bottom - 4.0f),
                                     theme::TextMuted);
                gpu.DrawTextEllipsis(TrackInfo::FormatTime(qtr.duration_sec), gpu.Fonts().mono_small.Get(),
                                     dur_r, theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                // '=' Drag-to-reorder handle
                bool drag_hov = is_drag || (is_hov && st.hover_queue_sub == 1);
                if (drag_hov) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(drag_r, 6.0f, 6.0f), gpu.Solid(theme::BgControlHov));
                }
                DrawDragHandleGlyph(gpu, ctx, (drag_r.left + drag_r.right) * 0.5f, cy,
                                    6.5f, drag_hov ? theme::GoldBright : theme::TextMuted);

                // 'x' Remove button
                bool rm_hov = (is_hov && st.hover_queue_sub == 2);
                if (rm_hov) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(rm_r, 6.0f, 6.0f), gpu.Solid(theme::CoralRedBg));
                }
                DrawCloseXGlyph(gpu, ctx, (rm_r.left + rm_r.right) * 0.5f, cy,
                                4.0f, rm_hov ? theme::CoralRed : theme::TextMuted, 1.5f);
            }

            // Glowing drop insertion bar while dragging a queue track
            if (st.drag_queue_idx >= 0 && st.drag_queue_target >= 0 && st.drag_queue_target <= n) {
                float drop_y = f.list_clip.top + st.drag_queue_target * kQueueRowH - qsc;
                drop_y = std::clamp(drop_y, f.list_clip.top + 2.0f, f.list_clip.bottom - 2.0f);
                ctx->DrawLine(D2D1::Point2F(f.list_clip.left + 12.0f, drop_y),
                              D2D1::Point2F(right_e - 8.0f, drop_y),
                              gpu.Solid(theme::GoldBright), 2.4f);
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(f.list_clip.left + 12.0f, drop_y), 3.5f, 3.5f),
                                 gpu.Solid(theme::GoldBright));
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(right_e - 8.0f, drop_y), 3.5f, 3.5f),
                                 gpu.Solid(theme::GoldBright));
            }
            draw_scrollbar(sb);
        }
    }

    ctx->PopAxisAlignedClip();
}

} // namespace aurallis::nowplaying
