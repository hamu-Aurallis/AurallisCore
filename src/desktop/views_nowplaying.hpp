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
    D2D1_RECT_F vu_btn{};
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
    D2D1_RECT_F seg_bg{};
    D2D1_RECT_F tab_lyrics{};
    D2D1_RECT_F tab_queue{};
    D2D1_RECT_F refresh_btn{};
    D2D1_RECT_F source_badge{};
    D2D1_RECT_F list_clip{};
    float lyrics_anchor_y = 0.0f;
    bool show_spectrum = false;
    bool embedded = false;
};

struct ListScrollbar {
    bool visible = false;
    D2D1_RECT_F track{};
    D2D1_RECT_F thumb{};
    float max_scroll = 0.0f;
};

constexpr float kLyricRowH = 50.0f;
constexpr float kPlainLyricRowH = 32.0f;
constexpr float kQueueRowH = 52.0f;

inline float ComputeLyricRowH(float font_scale) {
    return std::round(kLyricRowH * std::clamp(font_scale, 0.70f, 1.60f));
}

inline float ComputePlainLyricRowH(float font_scale) {
    return std::round(kPlainLyricRowH * std::clamp(font_scale, 0.70f, 1.60f));
}

// Exact vertical anchor offset inside list_clip fixed to the non-dock artwork vertical center
inline float ComputeLyricsAnchorOffset(const FullscreenLayout& f, float row_h) {
    float view_h = std::max(row_h, theme::RectH(f.list_clip));
    float anchor_y = (f.lyrics_anchor_y > 1.0f) ? f.lyrics_anchor_y : ((f.art_rect.top + f.art_rect.bottom) * 0.5f);
    float rel = anchor_y - f.list_clip.top;
    float lo = row_h * 0.5f;
    float hi = std::max(lo, view_h - row_h * 0.5f);
    return std::clamp(rel, lo, hi);
}

inline float ComputeLyricsPadTop(const FullscreenLayout& f, float row_h) {
    return ComputeLyricsAnchorOffset(f, row_h) - row_h * 0.5f;
}

// =========================================================================
// Crisp Vector Micro-Icons
// =========================================================================
inline void DrawChevronGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                             float cx, float cy, float s, bool up, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    float d = up ? -1.0f : 1.0f;
    ctx->DrawLine(D2D1::Point2F(cx - s, cy - d * s * 0.45f), D2D1::Point2F(cx, cy + d * s * 0.45f), br, 1.6f);
    ctx->DrawLine(D2D1::Point2F(cx, cy + d * s * 0.45f), D2D1::Point2F(cx + s, cy - d * s * 0.45f), br, 1.6f);
}

inline void DrawCloseXGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                            float cx, float cy, float s, const D2D1_COLOR_F& col, float stroke = 1.5f) {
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
    sb.track = D2D1::RectF(clip.right - 9.0f, clip.top + 3.0f, clip.right - 1.0f, clip.bottom - 3.0f);
    float track_h = std::max(1.0f, theme::RectH(sb.track));
    float bar_h = std::clamp(track_h * (view_h / std::max(1.0f, total_h)), 30.0f, track_h);
    float frac = std::clamp(scroll_y / sb.max_scroll, 0.0f, 1.0f);
    float bar_y = sb.track.top + frac * (track_h - bar_h);
    sb.thumb = D2D1::RectF(sb.track.left + 1.5f, bar_y, sb.track.right - 1.5f, bar_y + bar_h);
    return sb;
}

inline float ComputeLyricsTotalHeight(const TrackLyrics& lyr, bool has_lyrics, float view_h, float font_scale = 1.0f) {
    if (!has_lyrics) return 0.0f;
    if (lyr.is_synced) {
        if (lyr.synced_lines.empty()) return view_h;
        float row_h = ComputeLyricRowH(font_scale);
        // Exact total height so max_scroll = (n - 1) * row_h, allowing BOTH line 0 and the final line to center on artwork!
        return view_h + static_cast<float>(lyr.synced_lines.size() - 1) * row_h;
    }
    int lines = 1;
    for (wchar_t c : lyr.plain_text) if (c == L'\n') ++lines;
    return 28.0f + static_cast<float>(lines) * ComputePlainLyricRowH(font_scale);
}

inline MiniPlayerLayout ComputeMiniPlayerLayout(const D2D1_RECT_F& footer_rect, float left_limit, float right_limit) {
    MiniPlayerLayout m{};
    float avail_w = right_limit - left_limit;
    if (avail_w < 200.0f) { m.visible = false; return m; }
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
    float btn_s = 28.0f, play_s = 32.0f, exp_w = 24.0f;
    m.expand_btn = D2D1::RectF(m.card.right - 8.0f - exp_w, cy - btn_s * 0.5f, m.card.right - 8.0f, cy + btn_s * 0.5f);
    m.next_btn   = D2D1::RectF(m.expand_btn.left - 4.0f - btn_s, cy - btn_s * 0.5f, m.expand_btn.left - 4.0f, cy + btn_s * 0.5f);
    m.play_btn   = D2D1::RectF(m.next_btn.left - 5.0f - play_s, cy - play_s * 0.5f, m.next_btn.left - 5.0f, cy + play_s * 0.5f);
    m.prev_btn   = D2D1::RectF(m.play_btn.left - 5.0f - btn_s, cy - btn_s * 0.5f, m.play_btn.left - 5.0f, cy + btn_s * 0.5f);
    m.text_area = D2D1::RectF(m.art.right + 10.0f, m.card.top + 4.0f, m.prev_btn.left - 8.0f, m.card.bottom - 5.0f);
    m.progress_bar = D2D1::RectF(m.card.left + 8.0f, m.card.bottom - 3.0f, m.card.right - 8.0f, m.card.bottom - 0.8f);
    return m;
}

inline void DrawMiniPlayer(GpuContext&, ID2D1DeviceContext*, const MiniPlayerLayout&,
                           const D2D1_RECT_F&, ID2D1Bitmap*, bool, const TrackInfo&,
                           bool, const std::wstring&, const std::wstring&,
                           bool, double, double, bool, const std::wstring&,
                           bool, int, int, bool) {
    // Superseded in v2.0.2 by the Dedicated Full-Width Bottom Transport Bar
}

// Compute Apple Music-style Now Playing Stage inside the given Main Canvas bounds
inline FullscreenLayout ComputeFullscreenLayout(const D2D1_RECT_F& canvas, float ui_sc, bool show_spectrum, bool embedded = true) {
    FullscreenLayout f{};
    f.bounds = canvas;
    f.show_spectrum = show_spectrum;
    f.embedded = embedded;

    float x0 = canvas.left;
    float y0 = canvas.top;
    float W = theme::RectW(canvas);
    float H = theme::RectH(canvas);
    float pad = std::clamp(28.0f * ui_sc, 20.0f, 40.0f);

    // Minimal top strip: Left = Signal Path readout, Right = [Lyrics | Queue] Apple segmented pill (+ Refresh)
    float top_y = y0 + pad * 0.65f;
    float seg_h = 32.0f;
    float tab_w = 96.0f;
    float seg_w = tab_w * 2.0f + 8.0f;

    f.seg_bg = D2D1::RectF(x0 + W - pad - seg_w, top_y, x0 + W - pad, top_y + seg_h);
    f.tab_lyrics = D2D1::RectF(f.seg_bg.left + 3.0f, f.seg_bg.top + 3.0f, f.seg_bg.left + 3.0f + tab_w, f.seg_bg.bottom - 3.0f);
    f.tab_queue  = D2D1::RectF(f.tab_lyrics.right + 2.0f, f.seg_bg.top + 3.0f, f.seg_bg.right - 3.0f, f.seg_bg.bottom - 3.0f);

    f.refresh_btn = D2D1::RectF(f.seg_bg.left - 82.0f, top_y + 2.0f, f.seg_bg.left - 10.0f, top_y + seg_h - 2.0f);
    f.source_badge = D2D1::RectF(f.refresh_btn.left - 110.0f, top_y + 5.0f, f.refresh_btn.left - 8.0f, top_y + seg_h - 5.0f);
    f.close_btn = D2D1::RectF(0, 0, 0, 0);
    f.route_area = D2D1::RectF(x0 + pad, top_y - 2.0f, f.refresh_btn.left - 14.0f, top_y + seg_h + 6.0f);

    float content_t = top_y + seg_h + 18.0f;
    float content_b = y0 + H - pad * 0.75f;
    float content_h = std::max(300.0f, content_b - content_t);
    float content_w = std::max(560.0f, W - pad * 2.0f);
    float col_gap = std::clamp(34.0f * ui_sc, 24.0f, 52.0f);

    // Balanced 46% Left Hero Artwork / 54% Right Borderless Lyrics (always centered & breathable)
    float left_w = std::clamp((content_w - col_gap) * 0.45f, 270.0f, 460.0f);
    float left_x0 = x0 + pad + std::max(0.0f, ((content_w - col_gap) * 0.46f - left_w) * 0.5f);
    float left_cx = left_x0 + left_w * 0.5f;

    float info_h = 84.0f;
    // Always compute baseline artwork center (as if no inline spectrum/VU dock is shown)
    // so synced lyrics stay fixed at the true vertical center and NEVER jump upward when toggling Spectrum/VU!
    float base_max_art = std::min(left_w - 12.0f, content_h - info_h - 28.0f);
    float base_art_sz  = std::clamp(base_max_art, 160.0f, 380.0f);
    float base_start_y = content_t + std::max(0.0f, (content_h - (base_art_sz + 20.0f + info_h)) * 0.44f);
    f.lyrics_anchor_y  = base_start_y + base_art_sz * 0.5f;

    float spec_h = show_spectrum ? std::clamp(content_h * 0.175f, 96.0f, 128.0f) : 0.0f;
    float spec_gap = show_spectrum ? 16.0f : 0.0f;
    float max_art = std::min(left_w - 12.0f, content_h - info_h - spec_h - spec_gap - 28.0f);
    float art_sz = std::clamp(max_art, 160.0f, 380.0f);

    float total_left_h = art_sz + 20.0f + info_h + spec_gap + spec_h;
    float start_y = content_t + std::max(0.0f, (content_h - total_left_h) * 0.44f);

    f.art_rect = D2D1::RectF(left_cx - art_sz * 0.5f, start_y, left_cx + art_sz * 0.5f, start_y + art_sz);
    float det_w = std::max(art_sz, std::min(left_w, 400.0f));
    float det_h = std::max(art_sz, std::min(content_h - info_h - 16.0f, 380.0f));
    f.detail_rect = D2D1::RectF(left_cx - det_w * 0.5f, start_y, left_cx + det_w * 0.5f, start_y + det_h);

    float cx0 = f.art_rect.left;
    float cx1 = f.art_rect.right;
    float iy = f.art_rect.bottom + 20.0f;
    float btn_sz = 32.0f;
    f.vu_btn        = D2D1::RectF(cx1 - btn_sz, iy + 2.0f, cx1, iy + 2.0f + btn_sz);
    f.waveform_btn  = D2D1::RectF(f.vu_btn.left - 4.0f - btn_sz, iy + 2.0f, f.vu_btn.left - 4.0f, iy + 2.0f + btn_sz);
    f.fav_btn       = D2D1::RectF(f.waveform_btn.left - 4.0f - btn_sz, iy + 2.0f, f.waveform_btn.left - 4.0f, iy + 2.0f + btn_sz);
    f.title_rect    = D2D1::RectF(cx0, iy, f.fav_btn.left - 8.0f, iy + 34.0f);
    f.subtitle_rect = D2D1::RectF(cx0, iy + 36.0f, cx1, iy + 58.0f);
    f.badge_rect    = D2D1::RectF(cx0, iy + 60.0f, cx1, iy + 80.0f);

    if (show_spectrum) {
        f.spec_rect = D2D1::RectF(cx0, iy + info_h + spec_gap - 6.0f, cx1, iy + info_h + spec_gap - 6.0f + spec_h);
    }

    // Unused embedded transport rects (handled by Dedicated Full-Width Bottom Transport Bar)
    f.seek_rect = f.shuffle_btn = f.prev_btn = f.play_btn = f.next_btn = f.repeat_btn = D2D1::RectF(0, 0, 0, 0);

    // Right Column: Borderless Apple Music Lyrics / Queue Canvas
    float right_x0 = left_x0 + left_w + col_gap;
    f.right_card = D2D1::RectF(right_x0, content_t, x0 + W - pad, content_b);
    f.list_clip  = D2D1::RectF(f.right_card.left, content_t, f.right_card.right, content_b - 22.0f);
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
    bool show_vu = false;
    bool vu_warm_dial = false;
    int spectrum_max_khz = 20;
    bool show_detail = false;
    const SpectrumState* spectrum = nullptr;
    std::string state_kind;
    std::wstring route_line1;
    std::wstring route_line2;
    std::wstring precision_badge;
    std::vector<std::pair<std::wstring, std::wstring>> detail_rows;
    int right_tab = 0; // 0 = Lyrics, 1 = Queue
    bool lyrics_loading = false;
    bool has_lyrics = false;
    TrackLyrics lyrics{};
    float lyrics_scroll_y = 0.0f;
    float lyrics_focus_idx = -1.0f;
    float lyrics_font_scale = 1.0f;
    float queue_scroll_y = 0.0f;
    const std::vector<TrackInfo>* queue = nullptr;
    int queue_playing_idx = -1;
    int hover_id = 0;
    int pressed_id = 0;
    bool hover_scrollbar = false;
    bool dragging_scrollbar = false;
    int hover_lyric_idx = -1;
    int hover_queue_idx = -1;
    int hover_queue_sub = 0;
    int drag_queue_idx = -1;
    int drag_queue_target = -1;
    std::function<ID2D1Bitmap*(const TrackInfo&)> get_track_thumb;
    bool ja = true;
};

inline void DrawFullscreenNowPlaying(GpuContext& gpu, ID2D1DeviceContext* ctx,
                                     const FullscreenLayout& f, const FullscreenDrawState& st) {
    float x0 = f.bounds.left;
    float y0 = f.bounds.top;
    float W = theme::RectW(f.bounds);
    float H = theme::RectH(f.bounds);
    auto T = [&](const wchar_t* ja, const wchar_t* en) -> std::wstring { return st.ja ? ja : en; };
    bool lm = theme::IsLightMode();

    ctx->PushAxisAlignedClip(f.bounds, D2D1_ANTIALIAS_MODE_ALIASED);

    // 1. Rich Jacket Ambient Gradient Backdrop
    //    Dark Mode : Obsidian base + strong blurred jacket glow
    //    Light Mode: Clean white base (Now Playing ONLY) + vivid blurred jacket gradient!
    ctx->FillRectangle(f.bounds, gpu.Solid(lm ? Rgba(250, 251, 253) : theme::BgChassis));
    if (st.art_blur_bmp && st.has_track) {
        D2D1_SIZE_F bsz = st.art_blur_bmp->GetSize();
        if (bsz.width > 1.0f && bsz.height > 1.0f) {
            float sc = std::max(W / bsz.width, H / bsz.height) * 1.18f;
            float dw = bsz.width * sc;
            float dh = bsz.height * sc;
            D2D1_RECT_F dst = D2D1::RectF(x0 + (W - dw) * 0.5f, y0 + (H - dh) * 0.5f,
                                          x0 + (W + dw) * 0.5f, y0 + (H + dh) * 0.5f);
            // Stronger ambient jacket bleed in both Dark (0.64) and Light (0.48) modes
            ctx->DrawBitmap(st.art_blur_bmp, dst, lm ? 0.48f : 0.64f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        // Soft radial vignette veil: lets jacket colors bloom strongly near artwork while keeping lyrics legible
        ComPtr<ID2D1RadialGradientBrush> vig;
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, lm ? Rgba(252, 253, 255, 0.20f) : Rgba(13, 13, 15, 0.28f) },
            { 0.55f, lm ? Rgba(252, 253, 255, 0.46f) : Rgba(13, 13, 15, 0.56f) },
            { 1.00f, lm ? Rgba(252, 253, 255, 0.72f) : Rgba(13, 13, 15, 0.78f) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(x0 + W * 0.30f, y0 + H * 0.44f),
                                                    D2D1::Point2F(0, 0), W * 0.78f, H * 0.82f),
                coll.Get(), vig.GetAddressOf());
        }
        ctx->FillRectangle(f.bounds, vig ? static_cast<ID2D1Brush*>(vig.Get())
                                         : static_cast<ID2D1Brush*>(gpu.Solid(lm ? Rgba(252, 253, 255, 0.48f) : Rgba(13, 13, 15, 0.56f))));
    } else {
        // Subtle ambient glow when idle (white + warm champagne whisper in Light Mode)
        ComPtr<ID2D1RadialGradientBrush> glow;
        D2D1_GRADIENT_STOP stops[2] = {
            { 0.0f, lm ? Rgba(218, 178, 92, 0.12f) : Rgba(214, 180, 108, 0.10f) },
            { 1.0f, Rgba(0, 0, 0, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 2, coll.GetAddressOf()))) {
            ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(x0 + W * 0.28f, y0 + H * 0.42f),
                                                    D2D1::Point2F(0, 0), W * 0.52f, H * 0.60f),
                coll.Get(), glow.GetAddressOf());
        }
        if (glow) ctx->FillRectangle(f.bounds, glow.Get());
    }

    // 2. Minimal Top Signal Strip (No boxed header chrome!)
    {
        float rx0 = f.route_area.left;
        float rx1 = f.route_area.right;
        if (rx1 - rx0 > 140.0f) {
            float ry_mid = (f.route_area.top + f.route_area.bottom) * 0.5f;
            float text_x0 = rx0;
            if (!st.precision_badge.empty()) {
                float bw = 88.0f;
                D2D1_RECT_F pb = D2D1::RectF(rx0, ry_mid - 11.0f, rx0 + bw, ry_mid + 11.0f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(pb, 6.0f, 6.0f), gpu.Solid(theme::GoldDarkBg));
                gpu.DrawTextEllipsis(st.precision_badge, gpu.Fonts().mono_small.Get(), pb, theme::GoldBright,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                text_x0 = pb.right + 10.0f;
            }
            gpu.DrawTextEllipsis(st.route_line1, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(text_x0, f.route_area.top + 1.0f, rx1, ry_mid + 1.0f),
                                 theme::TextSecondary);
            gpu.DrawTextEllipsis(st.route_line2, gpu.Fonts().ui_xs.Get(),
                                 D2D1::RectF(text_x0, ry_mid + 1.0f, rx1, f.route_area.bottom - 1.0f),
                                 theme::TextMuted);
        }
    }

    // Top-right Apple HIG Segmented Switcher: [Lyrics | Queue] + Refresh
    widgets::DrawSegmentedContainer(gpu, ctx, f.seg_bg, 9.0f);
    widgets::DrawSegmentedItem(gpu, ctx, f.tab_lyrics, T(L"歌詞", L"Lyrics"),
                               st.right_tab == 0, st.hover_id == 720, true, false);
    widgets::DrawSegmentedItem(gpu, ctx, f.tab_queue, T(L"再生キュー", L"Queue"),
                               st.right_tab == 1, st.hover_id == 721, true, false);
    if (st.right_tab == 0) {
        widgets::DrawButton(gpu, ctx, f.refresh_btn, T(L"再取得", L"Refresh"),
                            false, st.hover_id == 722, st.pressed_id == 722, st.has_track && !st.lyrics_loading);
    }

    // =========================================================================
    // 3. Left Column: Borderless Hero Artwork + Apple Typography + Inline Spectrum
    // =========================================================================
    D2D1_RECT_F ar = f.art_rect;
    // Soft ambient elevation shadow (zero heavy outer border!)
    D2D1_RECT_F sh = D2D1::RectF(ar.left + 2.0f, ar.top + 14.0f, ar.right + 2.0f, ar.bottom + 18.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 18.0f, 18.0f),
                              gpu.Solid(lm ? Rgba(0, 0, 0, 0.16f) : Rgba(0, 0, 0, 0.56f)));
    ctx->FillRoundedRectangle(D2D1::RoundedRect(ar, 14.0f, 14.0f), gpu.Solid(theme::BgOled));

    if (st.art_bmp && st.has_track) {
        // Clip artwork to crisp 14 DIP rounded rectangle via geometry layer
        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());
        ComPtr<ID2D1RoundedRectangleGeometry> rgeo;
        if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ar, 14.0f, 14.0f), rgeo.GetAddressOf()))) {
            ctx->PushLayer(D2D1::LayerParameters(ar, rgeo.Get()), nullptr);
            ctx->DrawBitmap(st.art_bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            ctx->PopLayer();
        } else {
            ctx->PushAxisAlignedClip(ar, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            ctx->DrawBitmap(st.art_bmp, ar, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            ctx->PopAxisAlignedClip();
        }
    } else {
        D2D1_POINT_2F ac{ (ar.left + ar.right) * 0.5f, (ar.top + ar.bottom) * 0.5f };
        float r0 = theme::RectW(ar) * 0.28f;
        ctx->DrawEllipse(D2D1::Ellipse(ac, r0, r0), gpu.Solid(Rgba(255, 255, 255, 0.10f)), 1.6f);
        ctx->DrawEllipse(D2D1::Ellipse(ac, r0 * 0.65f, r0 * 0.65f), gpu.Solid(Rgba(214, 180, 108, 0.22f)), 1.0f);
        ctx->FillEllipse(D2D1::Ellipse(ac, r0 * 0.16f, r0 * 0.16f), gpu.Solid(theme::GoldOnOled));
    }

    bool art_hov = (st.hover_id == 719);
    if (!st.show_detail && art_hov) {
        D2D1_RECT_F hint = D2D1::RectF(ar.right - 96.0f, ar.bottom - 34.0f, ar.right - 12.0f, ar.bottom - 12.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(hint, 11.0f, 11.0f), gpu.Solid(Rgba(13, 13, 15, 0.78f)));
        gpu.DrawTextEllipsis(T(L"詳細を表示", L"Track Info"), gpu.Fonts().ui_xs.Get(), hint, theme::TextOnOledPrimary,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    // Track & DSP Detail Overlay when clicking the album jacket
    if (st.show_detail) {
        D2D1_RECT_F dr = f.detail_rect;
        ctx->FillRoundedRectangle(D2D1::RoundedRect(dr, 14.0f, 14.0f),
                                  gpu.Solid(lm ? Rgba(255, 255, 255, 0.96f) : Rgba(18, 18, 21, 0.95f)));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(dr, 14.0f, 14.0f), gpu.Solid(theme::BorderFocus), 1.1f);

        float dx0 = dr.left + 18.0f, dx1 = dr.right - 18.0f;
        float dy = dr.top + 14.0f;
        gpu.DrawTextEllipsis(T(L"曲・出力・DSP 詳細", L"Track & DSP Details"), gpu.Fonts().card_title.Get(),
                             D2D1::RectF(dx0, dy, dx1 - 92.0f, dy + 22.0f), theme::TextPrimary);
        if (!st.precision_badge.empty()) {
            gpu.DrawTextEllipsis(st.precision_badge, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(dx1 - 92.0f, dy, dx1, dy + 22.0f), theme::GoldBright,
                                 DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        dy += 28.0f;
        ctx->DrawLine(D2D1::Point2F(dx0, dy), D2D1::Point2F(dx1, dy), gpu.Solid(theme::BorderHairline), 1.0f);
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

    // Track Typography (Left-aligned directly beneath artwork, Apple Music style)
    std::wstring title = st.has_track ? st.track.title : T(L"再生中のトラックはありません", L"Not Playing");
    std::wstring sub;
    if (st.has_track) {
        sub = st.track.artist;
        if (!st.track.album.empty()) {
            if (!sub.empty()) sub += L" — ";
            sub += st.track.album;
        }
    } else {
        sub = T(L"ライブラリから曲を選んで再生してください", L"Select a track from Library to start");
    }
    gpu.DrawTextEllipsis(title, gpu.Fonts().display_big.Get(), f.title_rect,
                         theme::TextPrimary, DWRITE_TEXT_ALIGNMENT_LEADING);
    gpu.DrawTextEllipsis(sub, gpu.Fonts().ui_med.Get(), f.subtitle_rect,
                         theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_LEADING);

    if (st.has_track) {
        // Avoid duplicating codec/bit/sample-rate already displayed in the top signal path strip
        std::wstring tech;
        if (st.track.bitrate_kbps > 0) {
            tech = std::to_wstring(st.track.bitrate_kbps) + L" kbps";
            if (st.track.IsHiRes()) tech += st.track.IsDsd() ? L" · Direct DSD" : L" · Lossless Master";
        } else {
            tech = st.track.FormatBadge(false);
        }
        if (!tech.empty()) {
            gpu.DrawTextEllipsis(tech, gpu.Fonts().mono_small.Get(), f.badge_rect,
                                 theme::Gold, DWRITE_TEXT_ALIGNMENT_LEADING);
        }
    }

    // Favorite Heart Button, Spectrum Waveform Button & Analog VU Meter Toggle Button
    {
        bool hov = (st.hover_id == 717);
        float cx = (f.fav_btn.left + f.fav_btn.right) * 0.5f;
        float cy = (f.fav_btn.top + f.fav_btn.bottom) * 0.5f;
        if (hov) ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 16.0f, 16.0f), gpu.Solid(theme::BgSubCard));
        widgets::DrawHeartIcon(gpu, ctx, D2D1::Point2F(cx, cy + 0.5f), 7.2f, st.is_favorite, hov, false);
    }
    {
        bool w_hov = (st.hover_id == 718);
        float cx = (f.waveform_btn.left + f.waveform_btn.right) * 0.5f;
        float cy = (f.waveform_btn.top + f.waveform_btn.bottom) * 0.5f;
        if (st.show_spectrum) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 16.0f, 16.0f), gpu.Solid(theme::GoldDarkBg));
        } else if (w_hov) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 16.0f, 16.0f), gpu.Solid(theme::BgSubCard));
        }
        widgets::DrawMsIcon(gpu, ctx, cx, cy, 17.5f, widgets::MsIcon::GraphicEq,
                            st.show_spectrum ? theme::GoldBright : (w_hov ? theme::TextPrimary : theme::TextSecondary), false);
    }
    {
        bool v_hov = (st.hover_id == 723);
        float cx = (f.vu_btn.left + f.vu_btn.right) * 0.5f;
        float cy = (f.vu_btn.top + f.vu_btn.bottom) * 0.5f;
        if (st.show_vu) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 16.0f, 16.0f), gpu.Solid(theme::GoldDarkBg));
        } else if (v_hov) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 16.0f, 16.0f), gpu.Solid(theme::BgSubCard));
        }
        widgets::DrawMsIcon(gpu, ctx, cx, cy, 18.0f, widgets::MsIcon::VuMeter,
                            st.show_vu ? theme::GoldBright : (v_hov ? theme::TextPrimary : theme::TextSecondary), false);
    }

    // Optional Inline Dock directly below track typography: 32-Band OLED Spectrum OR Twin Analog VU Meter
    if (st.show_vu && st.spectrum) {
        widgets::DrawAnalogVuMeterPair(gpu, ctx, f.spec_rect, *st.spectrum, st.vu_warm_dial);
    } else if (st.show_spectrum && st.spectrum) {
        widgets::DrawSpectrumOled(gpu, ctx, f.spec_rect, *st.spectrum, st.state_kind, true, st.spectrum_max_khz);
    }

    // =========================================================================
    // 4. Right Column: Borderless Apple Music Lyrics | Clean Borderless Queue
    // =========================================================================
    ctx->PushAxisAlignedClip(f.list_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float view_h = theme::RectH(f.list_clip);

    auto draw_scrollbar = [&](const ListScrollbar& sb) {
        if (!sb.visible) return;
        D2D1_COLOR_F tc = st.dragging_scrollbar ? theme::GoldBright
                        : (st.hover_scrollbar ? theme::Gold : Rgba(140, 140, 150, 0.28f));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(sb.thumb, 3.0f, 3.0f), gpu.Solid(tc));
    };

    if (st.right_tab == 0) {
        if (!st.has_track) {
            gpu.DrawTextEllipsis(T(L"曲を再生すると同期歌詞が表示されます", L"Play a track to view synced lyrics"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (st.lyrics_loading) {
            gpu.DrawTextEllipsis(T(L"歌詞を取得しています…", L"Fetching lyrics…"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::Gold,
                                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else if (!st.has_lyrics) {
            gpu.DrawTextEllipsis(T(L"歌詞が見つかりませんでした（右上の「再取得」または .lrc ファイルを配置）",
                                   L"No lyrics found (try Refresh or place a matching .lrc file)"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            float row_h = ComputeLyricRowH(st.lyrics_font_scale);
            float plain_row_h = ComputePlainLyricRowH(st.lyrics_font_scale);
            float total_h = ComputeLyricsTotalHeight(st.lyrics, st.has_lyrics, view_h, st.lyrics_font_scale);
            ListScrollbar sb = ComputeListScrollbar(f.list_clip, st.lyrics_scroll_y, total_h);
            float right_e = f.list_clip.right - (sb.visible ? 16.0f : 4.0f);

            if (st.lyrics.is_synced) {
                int active_idx = FindActiveLyricIndex(st.lyrics, st.pos_sec);
                float focus_idx = (st.lyrics_focus_idx >= 0.0f) ? st.lyrics_focus_idx : static_cast<float>(active_idx);
                float pad_top = ComputeLyricsPadTop(f, row_h);
                int n = static_cast<int>(st.lyrics.synced_lines.size());
                D2D1_MATRIX_3X2_F saved_xf{};
                ctx->GetTransform(&saved_xf);
                for (int i = 0; i < n; ++i) {
                    float y = f.list_clip.top + pad_top + i * row_h - st.lyrics_scroll_y;
                    if (y + row_h < f.list_clip.top - 10.0f) continue;
                    if (y > f.list_clip.bottom + 10.0f) break;

                    // Soft vertical edge fade (mimics CSS linear-gradient mask over blurred artwork!)
                    float cy = y + row_h * 0.5f;
                    float edge_fade = 1.0f;
                    float fade_zone = std::min(68.0f, view_h * 0.16f);
                    if (cy - f.list_clip.top < fade_zone) {
                        edge_fade = std::clamp((cy - f.list_clip.top) / fade_zone, 0.0f, 1.0f);
                    } else if (f.list_clip.bottom - cy < fade_zone) {
                        edge_fade = std::clamp((f.list_clip.bottom - cy) / fade_zone, 0.0f, 1.0f);
                    }

                    // Continuous smooth emphasis & scale (zero discrete font-object switching -> zero glitch/reflow on line change!)
                    float dist_f = (focus_idx >= 0.0f) ? std::fabs(static_cast<float>(i) - focus_idx) : 2.0f;
                    float t_act = std::clamp(1.0f - dist_f, 0.0f, 1.0f);
                    float emph = t_act * t_act * (3.0f - 2.0f * t_act);
                    float near_w = std::clamp(2.0f - dist_f, 0.0f, 1.0f);
                    bool is_hov = (i == st.hover_lyric_idx);

                    float base_alpha = 0.22f + 0.16f * near_w + 0.62f * emph;
                    if (is_hov) base_alpha = std::max(base_alpha, 0.82f);
                    float a = std::clamp(base_alpha * edge_fade, 0.0f, 1.0f);
                    D2D1_COLOR_F col = D2D1::ColorF(theme::TextPrimary.r, theme::TextPrimary.g, theme::TextPrimary.b, a);

                    float scale = 0.74f + 0.26f * emph;
                    float tx_left = f.list_clip.left + 2.0f;
                    float tx_right = right_e - (is_hov ? 62.0f : 4.0f);
                    D2D1_RECT_F tr = D2D1::RectF(tx_left, y, tx_right, y + row_h);

                    ctx->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(tx_left, cy)) * saved_xf);
                    gpu.DrawTextEllipsis(st.lyrics.synced_lines[static_cast<size_t>(i)].text,
                                         gpu.Fonts().lyric_active.Get(), tr, col,
                                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    ctx->SetTransform(saved_xf);

                    if (is_hov) {
                        gpu.DrawTextEllipsis(TrackInfo::FormatTime(st.lyrics.synced_lines[static_cast<size_t>(i)].time_sec),
                                             gpu.Fonts().mono_small.Get(),
                                             D2D1::RectF(right_e - 58.0f, y, right_e - 4.0f, y + row_h),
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
                    float y = f.list_clip.top + 14.0f + i * plain_row_h - st.lyrics_scroll_y;
                    if (y + plain_row_h < f.list_clip.top) continue;
                    if (y > f.list_clip.bottom) break;
                    gpu.DrawTextEllipsis(lines[static_cast<size_t>(i)], gpu.Fonts().lyric_near.Get(),
                                         D2D1::RectF(f.list_clip.left + 2.0f, y, right_e - 4.0f, y + plain_row_h),
                                         theme::TextPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }
            }
            draw_scrollbar(sb);
        }
    } else {
        // ---- PLAYBACK QUEUE (Borderless Rows + Thumbnails + Drag Handle) ----
        if (!st.queue || st.queue->empty()) {
            gpu.DrawTextEllipsis(T(L"再生キューは空です", L"Queue is empty"),
                                 gpu.Fonts().ui_med.Get(), f.list_clip, theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        } else {
            int n = static_cast<int>(st.queue->size());
            float total_h = n * kQueueRowH;
            ListScrollbar sb = ComputeListScrollbar(f.list_clip, st.queue_scroll_y, total_h);
            float qsc = std::clamp(st.queue_scroll_y, 0.0f, sb.max_scroll);
            int first = std::max(0, static_cast<int>(std::floor(qsc / kQueueRowH)));
            int last = std::min(n - 1, static_cast<int>(std::ceil((qsc + view_h) / kQueueRowH)));
            float right_e = f.list_clip.right - (sb.visible ? 16.0f : 2.0f);

            for (int i = first; i <= last; ++i) {
                const auto& qtr = (*st.queue)[static_cast<size_t>(i)];
                float y = f.list_clip.top + i * kQueueRowH - qsc;
                D2D1_RECT_F row = D2D1::RectF(f.list_clip.left, y + 2.0f, right_e, y + kQueueRowH - 2.0f);
                bool is_cur = (i == st.queue_playing_idx);
                bool is_drag = (i == st.drag_queue_idx);
                bool is_hov = (i == st.hover_queue_idx);
                if (is_drag) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 10.0f, 10.0f), gpu.Solid(theme::GoldDarkBg));
                    ctx->DrawRoundedRectangle(D2D1::RoundedRect(row, 10.0f, 10.0f), gpu.Solid(theme::BorderFocus), 1.2f);
                } else if (is_cur) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 10.0f, 10.0f), gpu.Solid(theme::GoldDarkBg));
                } else if (is_hov) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 10.0f, 10.0f), gpu.Solid(theme::BgSubCard));
                }

                float cy = (row.top + row.bottom) * 0.5f;
                if (is_cur) {
                    widgets::DrawTransportGlyph(gpu, ctx, row.left + 16.0f, cy, 4.5f, widgets::TransportIcon::Play, theme::GoldBright);
                } else {
                    gpu.DrawTextEllipsis(std::to_wstring(i + 1), gpu.Fonts().mono_small.Get(),
                                         D2D1::RectF(row.left + 2.0f, row.top, row.left + 30.0f, row.bottom),
                                         theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }

                float jsz = 36.0f;
                D2D1_RECT_F jr = D2D1::RectF(row.left + 34.0f, cy - jsz * 0.5f, row.left + 34.0f + jsz, cy + jsz * 0.5f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(jr, 6.0f, 6.0f), gpu.Solid(theme::BgOled));
                ID2D1Bitmap* jbmp = st.get_track_thumb ? st.get_track_thumb(qtr) : nullptr;
                if (jbmp) {
                    ctx->PushAxisAlignedClip(jr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    ctx->DrawBitmap(jbmp, jr, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    ctx->PopAxisAlignedClip();
                }

                float btn_w = 28.0f, btn_h = 28.0f;
                D2D1_RECT_F rm_r   = D2D1::RectF(row.right - 6.0f - btn_w, cy - btn_h * 0.5f, row.right - 6.0f, cy + btn_h * 0.5f);
                D2D1_RECT_F drag_r = D2D1::RectF(rm_r.left - 4.0f - btn_w, cy - btn_h * 0.5f, rm_r.left - 4.0f, cy + btn_h * 0.5f);
                D2D1_RECT_F dur_r  = D2D1::RectF(drag_r.left - 54.0f, row.top, drag_r.left - 8.0f, row.bottom);

                float tx0 = jr.right + 12.0f;
                gpu.DrawTextEllipsis(qtr.title, is_cur ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                                     D2D1::RectF(tx0, row.top + 5.0f, dur_r.left - 6.0f, cy + 1.0f),
                                     is_cur ? theme::GoldBright : theme::TextPrimary);
                std::wstring qsub = qtr.artist;
                if (!qtr.album.empty()) { if (!qsub.empty()) qsub += L" · "; qsub += qtr.album; }
                gpu.DrawTextEllipsis(qsub, gpu.Fonts().ui_xs.Get(),
                                     D2D1::RectF(tx0, cy + 1.0f, dur_r.left - 6.0f, row.bottom - 4.0f),
                                     theme::TextSecondary);
                gpu.DrawTextEllipsis(TrackInfo::FormatTime(qtr.duration_sec), gpu.Fonts().mono_small.Get(),
                                     dur_r, theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                bool drag_hov = is_drag || (is_hov && st.hover_queue_sub == 1);
                if (drag_hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(drag_r, 6.0f, 6.0f), gpu.Solid(theme::BgControlHov));
                DrawDragHandleGlyph(gpu, ctx, (drag_r.left + drag_r.right) * 0.5f, cy,
                                    6.5f, drag_hov ? theme::GoldBright : theme::TextMuted);

                bool rm_hov = (is_hov && st.hover_queue_sub == 2);
                if (rm_hov) ctx->FillRoundedRectangle(D2D1::RoundedRect(rm_r, 6.0f, 6.0f), gpu.Solid(theme::CoralRedBg));
                DrawCloseXGlyph(gpu, ctx, (rm_r.left + rm_r.right) * 0.5f, cy,
                                4.0f, rm_hov ? theme::CoralRed : theme::TextMuted, 1.5f);
            }

            if (st.drag_queue_idx >= 0 && st.drag_queue_target >= 0 && st.drag_queue_target <= n) {
                float drop_y = f.list_clip.top + st.drag_queue_target * kQueueRowH - qsc;
                drop_y = std::clamp(drop_y, f.list_clip.top + 2.0f, f.list_clip.bottom - 2.0f);
                ctx->DrawLine(D2D1::Point2F(f.list_clip.left + 8.0f, drop_y),
                              D2D1::Point2F(right_e - 8.0f, drop_y),
                              gpu.Solid(theme::GoldBright), 2.2f);
            }
            draw_scrollbar(sb);
        }
    }

    ctx->PopAxisAlignedClip();

    // Subtle bottom metadata footnote under Lyrics / Queue
    if (st.right_tab == 0 && st.has_lyrics && !st.lyrics.source_label.empty()) {
        gpu.DrawTextEllipsis(st.lyrics.source_label, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(f.right_card.left, f.list_clip.bottom + 4.0f, f.right_card.right, f.right_card.bottom),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    } else if (st.right_tab == 1 && st.queue) {
        std::wstring cnt = std::to_wstring(st.queue->size()) + T(L" 曲", L" tracks");
        gpu.DrawTextEllipsis(cnt, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(f.right_card.left, f.list_clip.bottom + 4.0f, f.right_card.right, f.right_card.bottom),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    ctx->PopAxisAlignedClip();
}

} // namespace aurallis::nowplaying
