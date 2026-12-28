#pragma once

#include <d2d1_1.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "gpu_context.hpp"
#include "preferences.hpp"
#include "spectrum_state.hpp"
#include "theme.hpp"

namespace aurallis {
namespace widgets {

constexpr float kPi = 3.14159265358979323846f;

enum class NavIcon { Settings, Waveform, Home, Player };

enum class TransportIcon { Prev, Play, Pause, Stop, Next, Shuffle, Repeat, RepeatOne };

struct DropdownPopup {
    bool open = false;
    int target_id = -1;
    D2D1_RECT_F anchor_rect{};
    D2D1_RECT_F popup_rect{};
    std::vector<Choice> items;
    int selected_index = -1;
    int hover_index = -1;
    float scroll_y = 0.0f;
    float row_h = 30.0f;
    bool dragging_scrollbar = false;
    bool hover_scrollbar = false;
    float sb_drag_offset_y = 0.0f;

    void Close() {
        open = false;
        target_id = -1;
        hover_index = -1;
        dragging_scrollbar = false;
        hover_scrollbar = false;
    }

    float MaxScroll() const {
        float content_h = static_cast<float>(items.size()) * row_h + 8.0f;
        float view_h = theme::RectH(popup_rect);
        return std::max(0.0f, content_h - view_h);
    }

    bool HasScrollbar() const { return MaxScroll() > 1.0f; }

    D2D1_RECT_F ScrollbarTrackRect() const {
        return D2D1::RectF(popup_rect.right - 14.0f, popup_rect.top + 4.0f, popup_rect.right - 2.0f, popup_rect.bottom - 4.0f);
    }

    D2D1_RECT_F ScrollbarThumbRect() const {
        D2D1_RECT_F tr = ScrollbarTrackRect();
        float view_h = std::max(1.0f, theme::RectH(tr));
        float total_h = std::max(view_h, static_cast<float>(items.size()) * row_h);
        float bar_h = std::max(28.0f, view_h * (view_h / total_h));
        float ratio = HasScrollbar() ? (scroll_y / MaxScroll()) : 0.0f;
        float bar_y = tr.top + ratio * (view_h - bar_h);
        return D2D1::RectF(tr.left + 2.0f, bar_y, tr.right - 2.0f, bar_y + bar_h);
    }

    void SetScrollFromThumbTop(float thumb_top_y) {
        if (!HasScrollbar()) { scroll_y = 0.0f; return; }
        D2D1_RECT_F tr = ScrollbarTrackRect();
        D2D1_RECT_F th = ScrollbarThumbRect();
        float avail = std::max(1.0f, theme::RectH(tr) - theme::RectH(th));
        float ratio = std::clamp((thumb_top_y - tr.top) / avail, 0.0f, 1.0f);
        scroll_y = ratio * MaxScroll();
    }

    void ComputeRect(float win_w, float win_h) {
        bool any_hint = false;
        for (const auto& it : items) {
            if (!it.hint.empty()) { any_hint = true; break; }
        }
        float min_w = any_hint ? std::min(520.0f, win_w - 28.0f) : 240.0f;
        float w = std::max(theme::RectW(anchor_rect), min_w);
        w = std::min(w, win_w - 24.0f);
        float max_h = std::min(380.0f, win_h - 48.0f);
        float desired_h = std::min(max_h, static_cast<float>(items.size()) * row_h + 10.0f);
        float left = std::clamp(anchor_rect.left, 12.0f, std::max(12.0f, win_w - w - 12.0f));
        float top = anchor_rect.bottom + 4.0f;
        if (top + desired_h > win_h - 12.0f) {
            top = std::max(12.0f, anchor_rect.top - desired_h - 4.0f);
        }
        popup_rect = D2D1::RectF(left, top, left + w, top + desired_h);
        if (selected_index >= 0) {
            float item_top = selected_index * row_h;
            float view_h = theme::RectH(popup_rect) - 8.0f;
            if (item_top < scroll_y || item_top + row_h > scroll_y + view_h) {
                scroll_y = std::clamp(item_top - view_h * 0.35f, 0.0f, MaxScroll());
            }
        } else {
            scroll_y = 0.0f;
        }
    }

    int HitTestRow(float mx, float my) const {
        if (!open || !theme::PtInRectF(mx, my, popup_rect)) return -1;
        if (HasScrollbar() && mx >= ScrollbarTrackRect().left) return -1;
        float local_y = my - popup_rect.top - 4.0f + scroll_y;
        int idx = static_cast<int>(std::floor(local_y / row_h));
        if (idx >= 0 && idx < static_cast<int>(items.size())) return idx;
        return -1;
    }
};

// Airy Luminous Sky-Mist Frosted-Glass Backdrop for Light Mode (cached per window size!)
inline void DrawWindowBackdrop(GpuContext& gpu, ID2D1DeviceContext* ctx, float w, float h) {
    if (!theme::IsLightMode()) {
        ctx->FillRectangle(D2D1::RectF(0, 0, w, h), gpu.Solid(theme::BgChassis));
        return;
    }

    // Luminous sky-pearl vertical base gradient
    ComPtr<ID2D1LinearGradientBrush> base_grad;
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, Rgba(240, 247, 255) }, // Crisp open morning sky white-blue
            { 0.48f, Rgba(250, 252, 255) }, // Pure airy luminous pearl white
            { 1.00f, Rgba(238, 245, 253) }  // Soft cool porcelain mist
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(w * 0.25f, h)),
                coll.Get(), base_grad.GetAddressOf());
        }
    }
    ctx->FillRectangle(D2D1::RectF(0, 0, w, h), base_grad ? static_cast<ID2D1Brush*>(base_grad.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(theme::BgChassis)));

    // 4 ultra-soft wide pastel sky-mist radial bokeh glows (delicate, serene, transparent luxury)
    auto draw_cloud = [&](float cx, float cy, float rx, float ry, const D2D1_COLOR_F& c0, const D2D1_COLOR_F& c1) {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, c0 },
            { 0.52f, c1 },
            { 1.00f, D2D1::ColorF(c1.r, c1.g, c1.b, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf())) &&
            SUCCEEDED(ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), rx, ry),
                coll.Get(), br.GetAddressOf()))) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), br.Get());
        }
    };
    // Clear sky cerulean (upper-left)
    draw_cloud(w * 0.16f, h * 0.14f, w * 0.44f, h * 0.48f, Rgba(122, 196, 255, 0.24f), Rgba(148, 210, 255, 0.09f));
    // Sunlit warm champagne-peach (upper-right)
    draw_cloud(w * 0.84f, h * 0.16f, w * 0.42f, h * 0.46f, Rgba(255, 208, 152, 0.22f), Rgba(255, 224, 182, 0.08f));
    // Whisper of iris-lavender mist (lower-left)
    draw_cloud(w * 0.24f, h * 0.84f, w * 0.44f, h * 0.46f, Rgba(188, 170, 255, 0.16f), Rgba(206, 192, 255, 0.06f));
    // Airy aqua-mint sky reflection (lower-right)
    draw_cloud(w * 0.78f, h * 0.82f, w * 0.42f, h * 0.46f, Rgba(118, 224, 212, 0.18f), Rgba(150, 234, 224, 0.06f));
}

inline void DrawCardFrame(GpuContext& gpu, ID2D1DeviceContext* ctx, float w, float h,
                          const std::wstring& title, const std::wstring& subtitle = L"",
                          const std::wstring& right_badge = L"", const D2D1_COLOR_F* badge_color = nullptr) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 10.0f, 10.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgCard));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderSubtle), 1.0f);

    // Subtle top luminous glass sheen
    ctx->DrawLine(D2D1::Point2F(12.0f, 1.25f), D2D1::Point2F(w - 12.0f, 1.25f),
                  gpu.Solid(theme::IsLightMode() ? Rgba(255, 255, 255, 0.92f) : Rgba(255, 255, 255, 0.045f)), 1.0f);

    if (!title.empty()) {
        float title_right = right_badge.empty() ? (w - 16.0f) : (w - 140.0f);
        gpu.DrawTextEllipsis(title, gpu.Fonts().card_title.Get(),
                             D2D1::RectF(16.0f, 8.0f, std::max(80.0f, title_right), 34.0f),
                             theme::TextPrimary);
        if (!subtitle.empty() && right_badge.empty()) {
            gpu.DrawTextEllipsis(subtitle, gpu.Fonts().card_sub.Get(),
                                 D2D1::RectF(16.0f, 8.0f, w - 16.0f, 34.0f),
                                 theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        if (!right_badge.empty()) {
            D2D1_COLOR_F bc = badge_color ? *badge_color : theme::Gold;
            D2D1_RECT_F br = D2D1::RectF(w - 134.0f, 10.0f, w - 14.0f, 32.0f);
            D2D1_ROUNDED_RECT brr = D2D1::RoundedRect(br, 11.0f, 11.0f);
            ctx->FillRoundedRectangle(brr, gpu.Solid(theme::IsLightMode() ? Rgba(242, 246, 252, 0.92f) : Rgba(28, 36, 52, 0.9f)));
            ctx->DrawRoundedRectangle(brr, gpu.Solid(D2D1::ColorF(bc.r, bc.g, bc.b, 0.45f)), 1.0f);
            gpu.DrawTextEllipsis(right_badge, gpu.Fonts().mono_small.Get(), br, bc,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        ctx->DrawLine(D2D1::Point2F(14.0f, 38.0f), D2D1::Point2F(w - 14.0f, 38.0f),
                      gpu.Solid(theme::IsLightMode() ? Rgba(196, 210, 228, 0.65f) : Rgba(44, 55, 76, 0.7f)), 1.0f);
    }
}

inline void DrawButton(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                       const std::wstring& label, bool primary, bool hovered, bool pressed, bool enabled,
                       bool active_accent = false) {
    D2D1_COLOR_F fill = theme::BgControl;
    D2D1_COLOR_F border = theme::BorderControl;
    D2D1_COLOR_F text = theme::TextPrimary;

    if (!enabled) {
        fill = theme::BgControlDis;
        border = theme::BorderSubtle;
        text = theme::TextDisabled;
    } else if (primary) {
        if (theme::IsLightMode()) {
            fill = pressed ? Rgba(214, 178, 96) : (hovered ? Rgba(242, 212, 138) : Rgba(232, 198, 118));
            border = Rgba(206, 168, 82);
            text = Rgba(42, 33, 16);
        } else {
            fill = pressed ? Rgba(184, 148, 84) : (hovered ? theme::GoldBright : theme::Gold);
            border = theme::GoldBright;
            text = Rgba(15, 19, 27);
        }
    } else if (active_accent) {
        fill = hovered ? (theme::IsLightMode() ? Rgba(252, 240, 210) : Rgba(56, 46, 28)) : theme::GoldDarkBg;
        border = theme::Gold;
        text = theme::GoldBright;
    } else {
        fill = pressed ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl);
        border = hovered ? theme::GoldDim : theme::BorderControl;
        text = theme::TextPrimary;
    }

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 7.0f, 7.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(border), 1.0f);
    gpu.DrawTextEllipsis(label, primary ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                         theme::PadRect(r, 8.0f, 0.0f, 8.0f, 0.0f), text,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawStatusPill(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           const std::wstring& label, const std::string& kind) {
    D2D1_COLOR_F bg = theme::BgControl;
    D2D1_COLOR_F border = theme::BorderControl;
    D2D1_COLOR_F dot = theme::TextMuted;
    D2D1_COLOR_F text = theme::TextSecondary;

    if (kind == "playing") {
        bg = theme::EmeraldBg; border = theme::EmeraldBorder; dot = theme::Emerald; text = theme::Emerald;
    } else if (kind == "waiting" || kind == "buffering" || kind == "reconnecting") {
        bg = theme::AmberBg; border = theme::AmberBorder; dot = theme::Amber; text = theme::Amber;
    } else if (kind == "error") {
        bg = theme::CoralRedBg; border = theme::CoralRedBdr; dot = theme::CoralRed; text = theme::CoralRed;
    }

    float rad = theme::RectH(r) * 0.5f;
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, rad, rad);
    ctx->FillRoundedRectangle(rr, gpu.Solid(bg));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(border), 1.0f);

    float cy = (r.top + r.bottom) * 0.5f;
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 14.0f, cy), 4.0f, 4.0f), gpu.Solid(dot));
    gpu.DrawTextEllipsis(label, gpu.Fonts().ui_bold.Get(),
                         D2D1::RectF(r.left + 24.0f, r.top, r.right - 10.0f, r.bottom),
                         text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawComboBox(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& field_rect,
                         const std::wstring& caption, const std::wstring& value_label,
                         bool hovered, bool open, bool enabled) {
    // Caption label
    gpu.DrawTextEllipsis(caption, gpu.Fonts().ui_small.Get(),
                         D2D1::RectF(field_rect.left, field_rect.top, field_rect.right, field_rect.top + 20.0f),
                         enabled ? theme::TextSecondary : theme::TextDisabled);

    D2D1_RECT_F box = D2D1::RectF(field_rect.left, field_rect.top + 22.0f, field_rect.right, field_rect.bottom);
    D2D1_COLOR_F fill = !enabled ? theme::BgControlDis : (open ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl));
    D2D1_COLOR_F border = !enabled ? theme::BorderSubtle : (open ? theme::Gold : (hovered ? theme::GoldDim : theme::BorderControl));
    D2D1_COLOR_F text = !enabled ? theme::TextDisabled : theme::TextPrimary;

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 7.0f, 7.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(border), open ? 1.4f : 1.0f);

    gpu.DrawTextEllipsis(value_label, gpu.Fonts().ui_reg.Get(),
                         D2D1::RectF(box.left + 11.0f, box.top, box.right - 30.0f, box.bottom),
                         text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // Chevron
    float cx = box.right - 16.0f;
    float cy = (box.top + box.bottom) * 0.5f;
    float dir = open ? -1.0f : 1.0f;
    auto* br = gpu.Solid(enabled ? theme::TextSecondary : theme::TextDisabled);
    ctx->DrawLine(D2D1::Point2F(cx - 4.5f, cy - 2.0f * dir), D2D1::Point2F(cx, cy + 2.5f * dir), br, 1.5f);
    ctx->DrawLine(D2D1::Point2F(cx, cy + 2.5f * dir), D2D1::Point2F(cx + 4.5f, cy - 2.0f * dir), br, 1.5f);
}

inline void DrawDropdownPopup(GpuContext& gpu, ID2D1DeviceContext* ctx, const DropdownPopup& pop) {
    if (!pop.open) return;
    // Soft drop shadow
    D2D1_RECT_F sh = D2D1::RectF(pop.popup_rect.left + 2.0f, pop.popup_rect.top + 6.0f,
                                 pop.popup_rect.right + 4.0f, pop.popup_rect.bottom + 8.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 10.0f, 10.0f),
                              gpu.Solid(theme::IsLightMode() ? Rgba(24, 42, 72, 0.16f) : Rgba(0, 0, 0, 0.55f)));

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(pop.popup_rect, 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::GoldDim), 1.2f);

    D2D1_RECT_F clip = theme::PadRect(pop.popup_rect, 3.0f, 4.0f, 3.0f, 4.0f);
    ctx->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float view_h = theme::RectH(clip);
    int first = std::max(0, static_cast<int>(std::floor(pop.scroll_y / pop.row_h)));
    int last = std::min(static_cast<int>(pop.items.size()) - 1,
                        static_cast<int>(std::ceil((pop.scroll_y + view_h) / pop.row_h)));

    bool has_scroll = pop.HasScrollbar();
    float item_right = has_scroll ? (pop.ScrollbarTrackRect().left - 2.0f) : (clip.right - 2.0f);

    for (int i = first; i <= last; ++i) {
        float y = clip.top + i * pop.row_h - pop.scroll_y;
        D2D1_RECT_F row = D2D1::RectF(clip.left + 2.0f, y + 1.0f, item_right, y + pop.row_h - 1.0f);
        bool sel = (i == pop.selected_index);
        bool hov = (i == pop.hover_index);
        if (sel) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu.Solid(theme::GoldDarkBg));
            ctx->FillRectangle(D2D1::RectF(row.left + 2.0f, row.top + 5.0f, row.left + 5.0f, row.bottom - 5.0f),
                               gpu.Solid(theme::Gold));
        } else if (hov) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 5.0f, 5.0f), gpu.Solid(theme::BgControlHov));
        }
        const auto& item = pop.items[static_cast<size_t>(i)];
        if (!item.hint.empty() && (row.right - row.left) >= 310.0f) {
            float hint_w = std::min(220.0f, (row.right - row.left) * 0.44f);
            float label_right = row.right - hint_w - 14.0f;
            gpu.DrawTextEllipsis(item.label,
                                 sel ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_reg.Get(),
                                 D2D1::RectF(row.left + 12.0f, row.top, std::max(row.left + 90.0f, label_right), row.bottom),
                                 sel ? theme::GoldBright : theme::TextPrimary);
            gpu.DrawTextEllipsis(item.hint,
                                 gpu.Fonts().ui_xs.Get(),
                                 D2D1::RectF(label_right + 6.0f, row.top, row.right - 8.0f, row.bottom),
                                 sel ? theme::Gold : theme::TextMuted,
                                 DWRITE_TEXT_ALIGNMENT_TRAILING);
        } else {
            gpu.DrawTextEllipsis(item.label,
                                 sel ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_reg.Get(),
                                 D2D1::RectF(row.left + 12.0f, row.top, row.right - 8.0f, row.bottom),
                                 sel ? theme::GoldBright : theme::TextPrimary);
        }
    }

    ctx->PopAxisAlignedClip();

    // Interactive scrollbar track + draggable thumb
    if (has_scroll) {
        D2D1_RECT_F tr = pop.ScrollbarTrackRect();
        ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 4.0f, 4.0f),
                                  gpu.Solid(theme::IsLightMode() ? Rgba(210, 220, 236, 0.55f) : Rgba(12, 16, 24, 0.75f)));
        D2D1_RECT_F th = pop.ScrollbarThumbRect();
        D2D1_COLOR_F tc = pop.dragging_scrollbar ? theme::GoldBright
                        : (pop.hover_scrollbar ? theme::Gold : theme::BorderControl);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(th, 4.0f, 4.0f), gpu.Solid(tc));
    }
}

// Monochrome circular "i" info button (matching Android InfoPopupButton)
inline void DrawInfoButton(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           bool hovered, bool pressed = false) {
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    float rad = std::min(theme::RectW(r), theme::RectH(r)) * 0.44f;
    D2D1_COLOR_F fg = pressed ? theme::GoldBright : (hovered ? theme::Gold : theme::TextMuted);
    if (hovered || pressed) {
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad + 1.0f, rad + 1.0f),
                         gpu.Solid(D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, theme::IsLightMode() ? 0.14f : 0.16f)));
    }
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(fg), 1.25f);
    // Dot of 'i'
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - rad * 0.36f), rad * 0.13f, rad * 0.13f), gpu.Solid(fg));
    // Stem of 'i'
    ctx->DrawLine(D2D1::Point2F(cx, cy - rad * 0.08f), D2D1::Point2F(cx, cy + rad * 0.46f), gpu.Solid(fg), 1.45f);
}

// Clean theme-aware modal popup for Info (ⓘ) or 4-tab Usage Guide
struct ModalOverlayLayout {
    D2D1_RECT_F card{};
    D2D1_RECT_F close_btn{};
    D2D1_RECT_F body_clip{};
    std::array<D2D1_RECT_F, 4> tab_rects{};
};

inline ModalOverlayLayout ComputeModalOverlayLayout(float win_w, float win_h, bool is_guide) {
    ModalOverlayLayout lo{};
    float mw = std::clamp(win_w * (is_guide ? 0.68f : 0.52f), is_guide ? 540.0f : 400.0f, is_guide ? 820.0f : 620.0f);
    float mh = std::clamp(win_h * (is_guide ? 0.78f : 0.56f), is_guide ? 440.0f : 270.0f, is_guide ? 680.0f : 480.0f);
    mw = std::min(mw, win_w - 32.0f);
    mh = std::min(mh, win_h - 32.0f);
    float x0 = (win_w - mw) * 0.5f;
    float y0 = (win_h - mh) * 0.5f;
    lo.card = D2D1::RectF(x0, y0, x0 + mw, y0 + mh);
    lo.close_btn = D2D1::RectF(lo.card.right - 96.0f, lo.card.bottom - 44.0f, lo.card.right - 16.0f, lo.card.bottom - 14.0f);
    if (is_guide) {
        float tx0 = lo.card.left + 16.0f;
        float tx1 = lo.card.right - 16.0f;
        float gap = 6.0f;
        float tw = (tx1 - tx0 - gap * 3.0f) * 0.25f;
        float ty = lo.card.top + 50.0f;
        for (int i = 0; i < 4; ++i) {
            lo.tab_rects[i] = D2D1::RectF(tx0 + i * (tw + gap), ty, tx0 + i * (tw + gap) + tw, ty + 30.0f);
        }
        lo.body_clip = D2D1::RectF(lo.card.left + 16.0f, ty + 38.0f, lo.card.right - 16.0f, lo.close_btn.top - 12.0f);
    } else {
        lo.body_clip = D2D1::RectF(lo.card.left + 18.0f, lo.card.top + 52.0f, lo.card.right - 18.0f, lo.close_btn.top - 12.0f);
    }
    return lo;
}

inline void DrawInfoModal(GpuContext& gpu, ID2D1DeviceContext* ctx, float win_w, float win_h,
                          const ModalOverlayLayout& lo, const std::wstring& title, const std::wstring& body,
                          float scroll_y, float& out_max_scroll, bool hover_close, bool ja) {
    ctx->FillRectangle(D2D1::RectF(0, 0, win_w, win_h),
                       gpu.Solid(theme::IsLightMode() ? Rgba(18, 28, 46, 0.36f) : Rgba(0, 0, 0, 0.62f)));
    D2D1_ROUNDED_RECT crr = D2D1::RoundedRect(lo.card, 12.0f, 12.0f);
    ctx->FillRoundedRectangle(crr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(crr, gpu.Solid(theme::GoldDim), 1.3f);

    gpu.DrawTextEllipsis(title, gpu.Fonts().card_title.Get(),
                         D2D1::RectF(lo.card.left + 18.0f, lo.card.top + 12.0f, lo.card.right - 18.0f, lo.card.top + 40.0f),
                         theme::GoldBright);
    ctx->DrawLine(D2D1::Point2F(lo.card.left + 16.0f, lo.card.top + 44.0f),
                  D2D1::Point2F(lo.card.right - 16.0f, lo.card.top + 44.0f),
                  gpu.Solid(theme::BorderSubtle), 1.0f);

    float bw = std::max(100.0f, theme::RectW(lo.body_clip) - 12.0f);
    ComPtr<IDWriteTextLayout> tl;
    float content_h = 0.0f;
    if (SUCCEEDED(gpu.DWrite()->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()),
                                                 gpu.Fonts().ui_reg.Get(), bw, 4000.0f, tl.GetAddressOf()))) {
        DWRITE_TEXT_METRICS tm{};
        tl->GetMetrics(&tm);
        content_h = tm.height + 12.0f;
    }
    float view_h = std::max(1.0f, theme::RectH(lo.body_clip));
    out_max_scroll = std::max(0.0f, content_h - view_h);
    float sy = std::clamp(scroll_y, 0.0f, out_max_scroll);

    ctx->PushAxisAlignedClip(lo.body_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (tl) {
        ctx->DrawTextLayout(D2D1::Point2F(lo.body_clip.left, lo.body_clip.top - sy), tl.Get(), gpu.Solid(theme::TextPrimary));
    }
    ctx->PopAxisAlignedClip();

    if (out_max_scroll > 1.0f) {
        D2D1_RECT_F tr = D2D1::RectF(lo.body_clip.right - 6.0f, lo.body_clip.top, lo.body_clip.right, lo.body_clip.bottom);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.0f, 3.0f), gpu.Solid(theme::BorderSubtle));
        float th = std::max(28.0f, view_h * (view_h / std::max(view_h, content_h)));
        float ty = tr.top + (sy / out_max_scroll) * (view_h - th);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, ty, tr.right, ty + th), 3.0f, 3.0f), gpu.Solid(theme::Gold));
    }

    DrawButton(gpu, ctx, lo.close_btn, ja ? L"閉じる" : L"Close", true, hover_close, false, true);
}

inline void DrawGuideModal(GpuContext& gpu, ID2D1DeviceContext* ctx, float win_w, float win_h,
                           const ModalOverlayLayout& lo, int active_tab, int hover_tab,
                           const std::vector<std::pair<std::wstring, std::wstring>>& items,
                           float scroll_y, float& out_max_scroll, bool hover_close, bool ja) {
    ctx->FillRectangle(D2D1::RectF(0, 0, win_w, win_h),
                       gpu.Solid(theme::IsLightMode() ? Rgba(18, 28, 46, 0.36f) : Rgba(0, 0, 0, 0.62f)));
    D2D1_ROUNDED_RECT crr = D2D1::RoundedRect(lo.card, 12.0f, 12.0f);
    ctx->FillRoundedRectangle(crr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(crr, gpu.Solid(theme::GoldDim), 1.3f);

    gpu.DrawTextEllipsis(ja ? L"Aurallis Core 使い方・リファレンスガイド" : L"Aurallis Core Usage & Reference Guide",
                         gpu.Fonts().card_title.Get(),
                         D2D1::RectF(lo.card.left + 18.0f, lo.card.top + 12.0f, lo.card.right - 18.0f, lo.card.top + 40.0f),
                         theme::GoldBright);

    const std::wstring tab_labels[4] = {
        ja ? L"使い方ガイド" : L"Quick Guide",
        ja ? L"用語説明" : L"Glossary",
        ja ? L"フィルター説明" : L"Filters",
        ja ? L"モジュレーター説明" : L"Modulators"
    };
    for (int i = 0; i < 4; ++i) {
        DrawButton(gpu, ctx, lo.tab_rects[i], tab_labels[i], false, hover_tab == i, false, true, active_tab == i);
    }

    float bw = std::max(140.0f, theme::RectW(lo.body_clip) - 16.0f);
    struct MeasuredCard {
        ComPtr<IDWriteTextLayout> head;
        ComPtr<IDWriteTextLayout> body;
        float head_h = 0.0f;
        float body_h = 0.0f;
        float card_h = 0.0f;
    };
    std::vector<MeasuredCard> cards;
    cards.reserve(items.size());
    float total_h = 4.0f;
    for (const auto& kv : items) {
        MeasuredCard mc;
        if (SUCCEEDED(gpu.DWrite()->CreateTextLayout(kv.first.c_str(), static_cast<UINT32>(kv.first.size()),
                                                     gpu.Fonts().ui_bold.Get(), bw - 24.0f, 200.0f, mc.head.GetAddressOf()))) {
            DWRITE_TEXT_METRICS tm{}; mc.head->GetMetrics(&tm); mc.head_h = tm.height;
        }
        if (SUCCEEDED(gpu.DWrite()->CreateTextLayout(kv.second.c_str(), static_cast<UINT32>(kv.second.size()),
                                                     gpu.Fonts().ui_reg.Get(), bw - 24.0f, 2000.0f, mc.body.GetAddressOf()))) {
            DWRITE_TEXT_METRICS tm{}; mc.body->GetMetrics(&tm); mc.body_h = tm.height;
        }
        mc.card_h = 10.0f + mc.head_h + 6.0f + mc.body_h + 12.0f;
        total_h += mc.card_h + 8.0f;
        cards.push_back(std::move(mc));
    }

    float view_h = std::max(1.0f, theme::RectH(lo.body_clip));
    out_max_scroll = std::max(0.0f, total_h - view_h);
    float sy = std::clamp(scroll_y, 0.0f, out_max_scroll);

    ctx->PushAxisAlignedClip(lo.body_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float y = lo.body_clip.top + 2.0f - sy;
    for (const auto& mc : cards) {
        D2D1_RECT_F r = D2D1::RectF(lo.body_clip.left, y, lo.body_clip.left + bw, y + mc.card_h);
        if (r.bottom >= lo.body_clip.top - 4.0f && r.top <= lo.body_clip.bottom + 4.0f) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::BgSubCard));
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::BorderSubtle), 0.9f);
            if (mc.head) ctx->DrawTextLayout(D2D1::Point2F(r.left + 12.0f, r.top + 10.0f), mc.head.Get(), gpu.Solid(theme::GoldBright));
            if (mc.body) ctx->DrawTextLayout(D2D1::Point2F(r.left + 12.0f, r.top + 10.0f + mc.head_h + 6.0f), mc.body.Get(), gpu.Solid(theme::TextPrimary));
        }
        y += mc.card_h + 8.0f;
    }
    ctx->PopAxisAlignedClip();

    if (out_max_scroll > 1.0f) {
        D2D1_RECT_F tr = D2D1::RectF(lo.body_clip.right - 6.0f, lo.body_clip.top, lo.body_clip.right, lo.body_clip.bottom);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.0f, 3.0f), gpu.Solid(theme::BorderSubtle));
        float th = std::max(28.0f, view_h * (view_h / std::max(view_h, total_h)));
        float ty = tr.top + (sy / out_max_scroll) * (view_h - th);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, ty, tr.right, ty + th), 3.0f, 3.0f), gpu.Solid(theme::Gold));
    }

    DrawButton(gpu, ctx, lo.close_btn, ja ? L"閉じる" : L"Close", true, hover_close, false, true);
}

// Crisp GPU vector icon button for Player Transport (Prev/Play/Pause/Stop/Next/Shuffle/Repeat)
inline void DrawTransportGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx,
                               float cx, float cy, float s, TransportIcon icon, const D2D1_COLOR_F& fg) {
    auto* br = gpu.Solid(fg);

    auto draw_tri = [&](D2D1_POINT_2F p0, D2D1_POINT_2F p1, D2D1_POINT_2F p2) {
        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());
        if (!fac) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf()))) {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(p1);
                sink->AddLine(p2);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                ctx->FillGeometry(geo.Get(), br);
            }
        }
    };

    switch (icon) {
        case TransportIcon::Play:
            draw_tri(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.95f),
                     D2D1::Point2F(cx + s * 0.95f, cy),
                     D2D1::Point2F(cx - s * 0.55f, cy + s * 0.95f));
            break;
        case TransportIcon::Pause:
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.68f, cy - s * 0.85f, cx - s * 0.16f, cy + s * 0.85f), 1.2f, 1.2f), br);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + s * 0.16f, cy - s * 0.85f, cx + s * 0.68f, cy + s * 0.85f), 1.2f, 1.2f), br);
            break;
        case TransportIcon::Stop:
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.72f, cy - s * 0.72f, cx + s * 0.72f, cy + s * 0.72f), 1.6f, 1.6f), br);
            break;
        case TransportIcon::Prev:
            ctx->FillRectangle(D2D1::RectF(cx - s * 0.92f, cy - s * 0.82f, cx - s * 0.58f, cy + s * 0.82f), br);
            draw_tri(D2D1::Point2F(cx + s * 0.85f, cy - s * 0.82f),
                     D2D1::Point2F(cx - s * 0.45f, cy),
                     D2D1::Point2F(cx + s * 0.85f, cy + s * 0.82f));
            break;
        case TransportIcon::Next:
            draw_tri(D2D1::Point2F(cx - s * 0.85f, cy - s * 0.82f),
                     D2D1::Point2F(cx + s * 0.45f, cy),
                     D2D1::Point2F(cx - s * 0.85f, cy + s * 0.82f));
            ctx->FillRectangle(D2D1::RectF(cx + s * 0.58f, cy - s * 0.82f, cx + s * 0.92f, cy + s * 0.82f), br);
            break;
        case TransportIcon::Shuffle: {
            float x0 = cx - s * 1.05f, x1 = cx + s * 1.05f;
            float y0 = cy - s * 0.55f, y1 = cy + s * 0.55f;
            ctx->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(cx - s * 0.35f, y0), br, 1.6f);
            ctx->DrawLine(D2D1::Point2F(cx - s * 0.35f, y0), D2D1::Point2F(cx + s * 0.35f, y1), br, 1.6f);
            ctx->DrawLine(D2D1::Point2F(cx + s * 0.35f, y1), D2D1::Point2F(x1, y1), br, 1.6f);
            ctx->DrawLine(D2D1::Point2F(x0, y1), D2D1::Point2F(cx - s * 0.35f, y1), br, 1.6f);
            ctx->DrawLine(D2D1::Point2F(cx - s * 0.35f, y1), D2D1::Point2F(cx + s * 0.35f, y0), br, 1.6f);
            ctx->DrawLine(D2D1::Point2F(cx + s * 0.35f, y0), D2D1::Point2F(x1, y0), br, 1.6f);
            draw_tri(D2D1::Point2F(x1 - s * 0.35f, y0 - s * 0.32f), D2D1::Point2F(x1 + s * 0.15f, y0), D2D1::Point2F(x1 - s * 0.35f, y0 + s * 0.32f));
            draw_tri(D2D1::Point2F(x1 - s * 0.35f, y1 - s * 0.32f), D2D1::Point2F(x1 + s * 0.15f, y1), D2D1::Point2F(x1 - s * 0.35f, y1 + s * 0.32f));
            break;
        }
        case TransportIcon::Repeat:
        case TransportIcon::RepeatOne: {
            float rx = s * 1.0f, ry = s * 0.56f;
            D2D1_RECT_F loop = D2D1::RectF(cx - rx, cy - ry, cx + rx, cy + ry);
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(loop, ry * 0.65f, ry * 0.65f), br, 1.55f);
            draw_tri(D2D1::Point2F(cx + rx * 0.35f, cy - ry - s * 0.34f), D2D1::Point2F(cx + rx * 0.85f, cy - ry), D2D1::Point2F(cx + rx * 0.35f, cy - ry + s * 0.34f));
            draw_tri(D2D1::Point2F(cx - rx * 0.35f, cy + ry - s * 0.34f), D2D1::Point2F(cx - rx * 0.85f, cy + ry), D2D1::Point2F(cx - rx * 0.35f, cy + ry + s * 0.34f));
            if (icon == TransportIcon::RepeatOne) {
                gpu.DrawTextEllipsis(L"1", gpu.Fonts().mono_small.Get(),
                                     D2D1::RectF(cx - 6.0f, cy - 7.0f, cx + 6.0f, cy + 7.0f),
                                     fg, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
            break;
        }
    }
}

inline void DrawTransportButton(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                TransportIcon icon, bool primary, bool hovered, bool pressed, bool enabled,
                                bool active_accent = false) {
    D2D1_COLOR_F fill = theme::BgControl;
    D2D1_COLOR_F border = theme::BorderControl;
    D2D1_COLOR_F fg = theme::TextPrimary;
    if (!enabled) {
        fill = theme::BgControlDis; border = theme::BorderSubtle; fg = theme::TextDisabled;
    } else if (primary) {
        if (theme::IsLightMode()) {
            fill = pressed ? Rgba(214, 178, 96) : (hovered ? Rgba(242, 212, 138) : Rgba(232, 198, 118));
            border = Rgba(206, 168, 82); fg = Rgba(42, 33, 16);
        } else {
            fill = pressed ? Rgba(184, 148, 84) : (hovered ? theme::GoldBright : theme::Gold);
            border = theme::GoldBright; fg = Rgba(15, 19, 27);
        }
    } else if (active_accent) {
        fill = hovered ? (theme::IsLightMode() ? Rgba(252, 240, 210) : Rgba(56, 46, 28)) : theme::GoldDarkBg;
        border = theme::Gold; fg = theme::GoldBright;
    } else {
        fill = pressed ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl);
        border = hovered ? theme::GoldDim : theme::BorderControl; fg = theme::TextPrimary;
    }

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 7.0f, 7.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(border), 1.0f);

    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    float s = std::clamp(theme::RectH(r) * 0.22f, 5.5f, 9.0f);
    DrawTransportGlyph(gpu, ctx, cx, cy, s, icon, fg);
}

inline void DrawRotaryVolumeDial(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F center, float radius,
                                 double volume_db, bool muted, bool hovered, bool dragging) {
    float norm = static_cast<float>(std::clamp((volume_db + 99.0) / 99.0, 0.0, 1.0));
    constexpr float start_deg = 135.0f;
    constexpr float sweep_deg = 270.0f;

    // Outer calibrated ticks (25 ticks)
    float tick_r0 = radius + 4.0f;
    float tick_r1 = radius + 8.5f;
    for (int i = 0; i <= 24; ++i) {
        float t = static_cast<float>(i) / 24.0f;
        float ang = (start_deg + sweep_deg * t) * kPi / 180.0f;
        bool major = (i % 6 == 0);
        bool lit = (t <= norm + 0.005f);
        float r_out = major ? (tick_r1 + 2.0f) : tick_r1;
        D2D1_COLOR_F tc = lit ? (muted ? theme::Amber : theme::Gold) : theme::BorderControl;
        ctx->DrawLine(
            D2D1::Point2F(center.x + std::cos(ang) * tick_r0, center.y + std::sin(ang) * tick_r0),
            D2D1::Point2F(center.x + std::cos(ang) * r_out, center.y + std::sin(ang) * r_out),
            gpu.Solid(tc), major ? 1.8f : 1.1f);
    }

    // Arc track & value arc (drawn via crisp short segments — zero geometry allocs)
    float arc_r = radius - 3.5f;
    auto draw_arc = [&](float from_t, float to_t, const D2D1_COLOR_F& col, float stroke) {
        if (to_t <= from_t + 0.001f) return;
        int steps = std::max(8, static_cast<int>(std::ceil((to_t - from_t) * 64.0f)));
        D2D1_POINT_2F prev{};
        for (int i = 0; i <= steps; ++i) {
            float t = from_t + (to_t - from_t) * (static_cast<float>(i) / static_cast<float>(steps));
            float ang = (start_deg + sweep_deg * t) * kPi / 180.0f;
            D2D1_POINT_2F pt = D2D1::Point2F(center.x + std::cos(ang) * arc_r, center.y + std::sin(ang) * arc_r);
            if (i > 0) ctx->DrawLine(prev, pt, gpu.Solid(col), stroke);
            prev = pt;
        }
    };
    draw_arc(0.0f, 1.0f, theme::KnobTrack, 4.5f);
    draw_arc(0.0f, norm, muted ? theme::Amber : (dragging ? theme::GoldBright : theme::Gold), 4.8f);

    // Machined metallic knob body (Anodized Graphite in Dark / Brushed Pearl-Silver in Light)
    float knob_r = radius - 11.0f;
    ctx->FillEllipse(D2D1::Ellipse(center, knob_r + 2.0f, knob_r + 2.0f),
                     gpu.Solid(theme::IsLightMode() ? Rgba(40, 62, 98, 0.14f) : Rgba(6, 9, 14, 0.85f)));
    ctx->FillEllipse(D2D1::Ellipse(center, knob_r, knob_r),
                     gpu.Solid(dragging ? theme::KnobBodyDrag : (hovered ? theme::KnobBodyHov : theme::KnobBody)));
    ctx->DrawEllipse(D2D1::Ellipse(center, knob_r, knob_r),
                     gpu.Solid(dragging ? theme::Gold : (hovered ? theme::GoldDim : theme::BorderControl)), 1.4f);

    // Inner chamfer ring
    ctx->DrawEllipse(D2D1::Ellipse(center, knob_r * 0.78f, knob_r * 0.78f),
                     gpu.Solid(theme::IsLightMode() ? Rgba(140, 158, 188, 0.25f) : Rgba(255, 255, 255, 0.05f)), 1.0f);

    // Indicator pointer line
    float val_ang = (start_deg + sweep_deg * norm) * kPi / 180.0f;
    D2D1_POINT_2F p0 = D2D1::Point2F(center.x + std::cos(val_ang) * (knob_r * 0.36f),
                                     center.y + std::sin(val_ang) * (knob_r * 0.36f));
    D2D1_POINT_2F p1 = D2D1::Point2F(center.x + std::cos(val_ang) * (knob_r * 0.86f),
                                     center.y + std::sin(val_ang) * (knob_r * 0.86f));
    ctx->DrawLine(p0, p1, gpu.Solid(muted ? theme::Amber : theme::GoldBright), 2.8f);
    ctx->FillEllipse(D2D1::Ellipse(p1, 2.2f, 2.2f), gpu.Solid(muted ? theme::Amber : theme::GoldBright));
}

inline void DrawSpectrumOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const SpectrumState& spec, const std::string& state_kind, bool compact = false) {
    // OLED housing
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgOled));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderOled), 1.0f);

    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 80.0f || h < 50.0f) return;

    // Top OLED header line
    float pad = compact ? 8.0f : 12.0f;
    float header_h = compact ? 18.0f : 22.0f;
    gpu.DrawTextEllipsis(compact ? L"SPECTRUM" : L"REALTIME SPECTRUM · 32-BAND FFT", gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + pad, r.top + 4.0f, r.right - 140.0f, r.top + header_h),
                         theme::TextOnOledMuted);

    // L/R numeric dB + OVR indicator (follows peak-hold value to stay synced with L/R peak bar)
    auto fmt_db = [](float d, bool ovr) -> std::wstring {
        if (ovr) return L"OVR";
        if (d <= -99.0f) return L"-inf";
        wchar_t b[16];
        std::swprintf(b, 16, L"%+.1f", d);
        return b;
    };
    float p_dbl = spec.PeakDbL();
    float p_dbr = spec.PeakDbR();
    std::wstring lr_str = L"L " + fmt_db(p_dbl, spec.OvrL()) + L"   R " + fmt_db(p_dbr, spec.OvrR()) + L" dB";
    bool hot_l = spec.OvrL() || (p_dbl > -1.0f);
    bool hot_r = spec.OvrR() || (p_dbr > -1.0f);
    D2D1_COLOR_F lr_col = (hot_l || hot_r) ? Rgba(246, 94, 94) : (state_kind == "playing" ? theme::GoldOnOled : theme::TextOnOledMuted);
    gpu.DrawTextEllipsis(lr_str, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.right - 196.0f, r.top + 4.0f, r.right - pad, r.top + header_h),
                         lr_col, DWRITE_TEXT_ALIGNMENT_TRAILING);

    // Layout: left = 32-band spectrum, right = Stereo L/R vertical VU bars
    float vu_w = compact ? 38.0f : 48.0f;
    float axis_h = compact ? 14.0f : 16.0f;
    float plot_l = r.left + pad;
    float plot_t = r.top + header_h + 4.0f;
    float plot_r = r.right - pad - vu_w - 10.0f;
    float plot_b = r.bottom - axis_h - 4.0f;
    float plot_w = std::max(20.0f, plot_r - plot_l);
    float plot_h = std::max(20.0f, plot_b - plot_t);

    // Subtle horizontal dB reference grid
    bool lm = theme::IsLightMode();
    for (int g = 0; g <= 4; ++g) {
        float gy = plot_t + plot_h * (static_cast<float>(g) / 4.0f);
        D2D1_COLOR_F gc = lm ? Rgba(184, 200, 224, g == 4 ? 0.65f : 0.38f)
                             : Rgba(44, 52, 68, g == 4 ? 0.65f : 0.32f);
        ctx->DrawLine(D2D1::Point2F(plot_l, gy), D2D1::Point2F(plot_r, gy), gpu.Solid(gc), 0.75f);
    }

    // 32 thin-segment yellow/gold LED dot spectrum bars (sleek horizontal thin bars, unified yellow/gold)
    const auto& bands = spec.Bands();
    const auto& peaks = spec.Peaks();
    float step = plot_w / 32.0f;
    float bar_w = std::max(3.0f, step - 2.4f);
    float seg_pitch = std::clamp(plot_h / 36.0f, 3.2f, 4.4f);
    int seg_count = std::max(12, static_cast<int>(std::floor(plot_h / seg_pitch)));
    seg_pitch = plot_h / static_cast<float>(seg_count);
    float seg_h = std::clamp(seg_pitch * 0.50f, 1.5f, 2.2f);
    float seg_rad = std::min(0.8f, seg_h * 0.4f);

    for (int i = 0; i < 32; ++i) {
        float bx = plot_l + i * step + (step - bar_w) * 0.5f;
        float val = std::clamp(bands[static_cast<size_t>(i)], 0.0f, 1.0f);
        float pk = std::clamp(peaks[static_cast<size_t>(i)], 0.0f, 1.0f);
        int lit_segs = static_cast<int>(std::round(val * seg_count));

        // Base dim floor tick
        ctx->FillRectangle(D2D1::RectF(bx, plot_b - 1.4f, bx + bar_w, plot_b),
                           gpu.Solid(lm ? Rgba(214, 186, 118, 0.55f) : Rgba(78, 64, 30, 0.50f)));

        if (lit_segs > 0) {
            float col_t = plot_b - lit_segs * seg_pitch;
            ctx->FillRectangle(D2D1::RectF(bx - 0.8f, col_t, bx + bar_w + 0.8f, plot_b),
                               gpu.Solid(lm ? Rgba(246, 206, 102, 0.12f) : Rgba(248, 206, 92, 0.07f + 0.05f * val)));
        }

        for (int s = 0; s < lit_segs; ++s) {
            float frac = static_cast<float>(s + 1) / static_cast<float>(seg_count);
            D2D1_COLOR_F col;
            if (lm) {
                if (frac > 0.78f) col = Rgba(242, 194, 72);
                else if (frac > 0.42f) col = Rgba(234, 188, 78);
                else col = Rgba(222, 180, 92);
            } else {
                if (frac > 0.78f) col = Rgba(255, 236, 134);
                else if (frac > 0.42f) col = Rgba(240, 202, 86);
                else col = Rgba(198, 152, 54);
            }
            float sy = plot_b - (s + 1) * seg_pitch + (seg_pitch - seg_h) * 0.5f;
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, sy, bx + bar_w, sy + seg_h), seg_rad, seg_rad), gpu.Solid(col));
        }

        // Snappy peak hold cap
        if (pk > 0.02f) {
            float py = plot_b - pk * plot_h;
            D2D1_COLOR_F pk_col = lm ? Rgba(214, 162, 52, 0.95f) : Rgba(255, 246, 198, 0.96f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, py - seg_h * 0.5f, bx + bar_w, py + seg_h * 0.5f), seg_rad, seg_rad),
                                      gpu.Solid(pk_col));
        }
    }

    // Frequency axis labels
    static const std::pair<float, const wchar_t*> kFreqs[] = {
        { 0.03f, L"31" }, { 0.20f, L"125" }, { 0.40f, L"500" },
        { 0.60f, L"2k" }, { 0.80f, L"8k" },  { 0.96f, L"16k" }
    };
    for (auto [fx, lbl] : kFreqs) {
        float lx = plot_l + fx * plot_w - 16.0f;
        gpu.DrawTextEllipsis(lbl, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(lx, plot_b + 1.0f, lx + 32.0f, r.bottom - 1.0f),
                             theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Stereo L / R thin-segment VU bars on right side (red EXCLUSIVELY for > -1 dB or OVR)
    float vu_x0 = plot_r + 12.0f;
    float bar_gap = 6.0f;
    float single_w = std::max(8.0f, (vu_w - bar_gap) * 0.5f);
    auto draw_vu = [&](float x, float val, float pk, bool is_hot, const wchar_t* ch) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, plot_t, x + single_w, plot_b), 3.0f, 3.0f),
                                  gpu.Solid(lm ? Rgba(234, 241, 250, 0.90f) : Rgba(18, 24, 36)));
        int lit = static_cast<int>(std::round(std::clamp(val, 0.0f, 1.0f) * seg_count));
        for (int s = 0; s < lit; ++s) {
            float frac = static_cast<float>(s + 1) / static_cast<float>(seg_count);
            D2D1_COLOR_F col = (is_hot && frac > 0.93f) ? theme::CoralRed
                             : (frac > 0.68f ? (lm ? Rgba(236, 192, 82) : Rgba(242, 206, 118)) : theme::Emerald);
            float sy = plot_b - (s + 1) * seg_pitch + (seg_pitch - seg_h) * 0.5f;
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.5f, sy, x + single_w - 1.5f, sy + seg_h), seg_rad, seg_rad), gpu.Solid(col));
        }
        if (pk > 0.02f) {
            float py = plot_b - std::clamp(pk, 0.0f, 1.0f) * plot_h;
            D2D1_COLOR_F pkc = is_hot ? theme::CoralRed : (lm ? Rgba(210, 162, 58) : Rgba(255, 244, 196, 0.96f));
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 1.0f, py - seg_h * 0.5f, x + single_w - 1.0f, py + seg_h * 0.5f), seg_rad, seg_rad),
                                      gpu.Solid(pkc));
        }
        gpu.DrawTextEllipsis(ch, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(x - 2.0f, plot_b + 1.0f, x + single_w + 2.0f, r.bottom - 1.0f),
                             is_hot ? theme::CoralRed : theme::TextOnOledSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    draw_vu(vu_x0, spec.VuL(), spec.PeakL(), hot_l, L"L");
    draw_vu(vu_x0 + single_w + bar_gap, spec.VuR(), spec.PeakR(), hot_r, L"R");
}

inline void DrawSeekBar(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                        double pos_sec, double dur_sec, bool hovered, bool dragging) {
    float cy = (r.top + r.bottom) * 0.5f;
    float track_h = (hovered || dragging) ? 6.0f : 4.5f;
    D2D1_RECT_F track = D2D1::RectF(r.left, cy - track_h * 0.5f, r.right, cy + track_h * 0.5f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(track, track_h * 0.5f, track_h * 0.5f), gpu.Solid(theme::KnobTrack));

    double frac = (dur_sec > 0.05) ? std::clamp(pos_sec / dur_sec, 0.0, 1.0) : 0.0;
    float fill_x = r.left + static_cast<float>(frac) * theme::RectW(r);
    if (fill_x > r.left + 1.0f) {
        D2D1_RECT_F filled = D2D1::RectF(r.left, track.top, fill_x, track.bottom);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(filled, track_h * 0.5f, track_h * 0.5f),
                                  gpu.Solid(dragging ? theme::GoldBright : theme::Gold));
    }
    if (dur_sec > 0.05 && (hovered || dragging || frac > 0.0)) {
        float tr = (hovered || dragging) ? 6.5f : 4.5f;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fill_x, cy), tr + 2.0f, tr + 2.0f),
                         gpu.Solid(Rgba(212, 176, 108, 0.25f)));
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fill_x, cy), tr, tr), gpu.Solid(theme::GoldBright));
    }
}

inline void DrawPillToggle(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           const std::wstring& label, bool on, bool hovered, bool enabled,
                           const D2D1_COLOR_F& active_col, bool show_dot = true) {
    D2D1_COLOR_F fill = !enabled ? theme::BgControlDis
                      : on ? (theme::IsLightMode() ? D2D1::ColorF(active_col.r * 0.16f + 0.84f, active_col.g * 0.16f + 0.84f, active_col.b * 0.16f + 0.84f, 0.92f)
                                                   : D2D1::ColorF(active_col.r * 0.22f + 0.06f, active_col.g * 0.22f + 0.06f, active_col.b * 0.22f + 0.08f, 1.0f))
                      : (hovered ? theme::BgControlHov : theme::BgControl);
    D2D1_COLOR_F border = !enabled ? theme::BorderSubtle
                        : on ? active_col
                        : (hovered ? theme::GoldDim : theme::BorderControl);
    D2D1_COLOR_F fg = !enabled ? theme::TextDisabled
                    : on ? (theme::IsLightMode() ? D2D1::ColorF(active_col.r * 0.78f, active_col.g * 0.78f, active_col.b * 0.78f, 1.0f)
                                                 : (active_col.r > 0.8f ? theme::GoldBright : active_col))
                    : (hovered ? theme::TextPrimary : theme::TextSecondary);

    float rad = std::min(theme::RectH(r) * 0.48f, 12.0f);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), rad, rad);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(border), on ? 1.25f : 1.0f);

    float tx = r.left + 6.0f;
    if (show_dot) {
        float cy = (r.top + r.bottom) * 0.5f;
        float dx = r.left + 10.0f;
        D2D1_COLOR_F dot = !enabled ? Rgba(64, 72, 86) : (on ? active_col : Rgba(74, 86, 106));
        if (enabled && on) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, cy), 4.6f, 4.6f),
                             gpu.Solid(D2D1::ColorF(dot.r, dot.g, dot.b, 0.30f)));
        }
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, cy), 2.7f, 2.7f), gpu.Solid(dot));
        tx = dx + 6.0f;
    }

    float h = theme::RectH(r);
    IDWriteTextFormat* tf = (h >= 27.0f) ? gpu.Fonts().ui_small.Get() : gpu.Fonts().ui_xs.Get();
    gpu.DrawTextEllipsis(label, tf,
                         D2D1::RectF(tx, r.top, r.right - 5.0f, r.bottom), fg,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

struct MiniKnobSpec {
    D2D1_POINT_2F center{};
    float radius = 20.0f;
    double norm = 0.5;          // 0..1
    double default_norm = 0.5;  // 0..1
    bool bipolar = false;       // true = arc starts from center (0.5)
    bool active = true;
    bool enabled = true;
    bool hovered = false;
    bool dragging = false;
    double sweet_min = -1.0;    // 0..1 if >= 0
    double sweet_max = -1.0;
    D2D1_COLOR_F accent = theme::Gold;
    std::wstring value_text;
    std::wstring title_text;
    std::wstring sub_text;
};

inline void DrawMiniRotaryKnob(GpuContext& gpu, ID2D1DeviceContext* ctx, const MiniKnobSpec& k) {
    constexpr float start_deg = 135.0f;
    constexpr float sweep_deg = 270.0f;
    float outer_r = k.radius;
    float ksc = std::clamp(outer_r / 20.0f, 0.85f, 1.85f);
    float arc_r = outer_r - 2.6f * ksc;
    float knob_r = std::max(7.0f, arc_r - 4.4f * ksc);
    float norm = static_cast<float>(std::clamp(k.norm, 0.0, 1.0));

    auto draw_arc = [&](float t0, float t1, float rad, const D2D1_COLOR_F& col, float stroke) {
        if (t1 < t0) std::swap(t0, t1);
        if (t1 - t0 < 0.002f) return;
        int steps = std::max(8, static_cast<int>(std::ceil((t1 - t0) * 48.0f)));
        D2D1_POINT_2F prev{};
        for (int i = 0; i <= steps; ++i) {
            float t = t0 + (t1 - t0) * (static_cast<float>(i) / static_cast<float>(steps));
            float a = (start_deg + sweep_deg * t) * kPi / 180.0f;
            D2D1_POINT_2F pt{ k.center.x + std::cos(a) * rad, k.center.y + std::sin(a) * rad };
            if (i > 0) ctx->DrawLine(prev, pt, gpu.Solid(col), stroke);
            prev = pt;
        }
    };

    // Optional green sweet-spot arc (for Organic Engine)
    if (k.sweet_min >= 0.0 && k.sweet_max > k.sweet_min) {
        D2D1_COLOR_F sc = (k.active && k.enabled) ? D2D1::ColorF(theme::Emerald.r, theme::Emerald.g, theme::Emerald.b, 0.65f)
                                                  : Rgba(46, 74, 68, 0.55f);
        draw_arc(static_cast<float>(k.sweet_min), static_cast<float>(k.sweet_max), outer_r + 1.2f * ksc, sc, 1.7f * ksc);
        float da = (start_deg + sweep_deg * static_cast<float>(k.default_norm)) * kPi / 180.0f;
        ctx->DrawLine(
            D2D1::Point2F(k.center.x + std::cos(da) * (outer_r - 1.0f), k.center.y + std::sin(da) * (outer_r - 1.0f)),
            D2D1::Point2F(k.center.x + std::cos(da) * (outer_r + 3.2f * ksc), k.center.y + std::sin(da) * (outer_r + 3.2f * ksc)),
            gpu.Solid(k.active ? theme::GoldBright : theme::TextMuted), 1.4f * ksc);
    }

    // Track arc
    draw_arc(0.0f, 1.0f, arc_r, theme::KnobTrack, 3.3f * ksc);

    // Illuminated value arc
    D2D1_COLOR_F acol = (!k.enabled || !k.active) ? (theme::IsLightMode() ? Rgba(168, 180, 198) : Rgba(68, 80, 102))
                      : ((k.dragging || k.hovered) ? theme::GoldBright : k.accent);
    float a0 = k.bipolar ? 0.5f : 0.0f;
    if (k.active && k.enabled && std::fabs(norm - a0) > 0.005f) {
        draw_arc(a0, norm, arc_r, D2D1::ColorF(acol.r, acol.g, acol.b, 0.25f), 6.0f * ksc);
    }
    draw_arc(a0, norm, arc_r, acol, 3.1f * ksc);

    // Machined cap
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(k.center.x, k.center.y + 1.4f * ksc), knob_r + 1.2f, knob_r + 1.2f),
                     gpu.Solid(theme::IsLightMode() ? Rgba(42, 66, 102, 0.14f) : Rgba(0, 0, 0, 0.45f)));
    D2D1_COLOR_F body = !k.enabled ? theme::BgControlDis
                      : (k.dragging ? theme::KnobBodyDrag : (k.hovered ? theme::KnobBodyHov : theme::KnobBody));
    ctx->FillEllipse(D2D1::Ellipse(k.center, knob_r, knob_r), gpu.Solid(body));
    ctx->DrawEllipse(D2D1::Ellipse(k.center, knob_r, knob_r),
                     gpu.Solid((k.dragging || k.hovered) && k.enabled ? acol : theme::BorderControl), 1.2f * ksc);
    if (knob_r >= 16.0f) {
        ctx->DrawEllipse(D2D1::Ellipse(k.center, knob_r * 0.78f, knob_r * 0.78f),
                         gpu.Solid(theme::IsLightMode() ? Rgba(140, 158, 188, 0.24f) : Rgba(255, 255, 255, 0.045f)), 1.0f);
    }

    // Pointer line
    float pa = (start_deg + sweep_deg * norm) * kPi / 180.0f;
    D2D1_POINT_2F p0{ k.center.x + std::cos(pa) * (knob_r * 0.28f), k.center.y + std::sin(pa) * (knob_r * 0.28f) };
    D2D1_POINT_2F p1{ k.center.x + std::cos(pa) * (knob_r * 0.84f), k.center.y + std::sin(pa) * (knob_r * 0.84f) };
    ctx->DrawLine(p0, p1, gpu.Solid(acol), 2.1f * ksc);

    // Value / Title / Subtitle directly below knob (scales font cleanly on large fullscreen knobs!)
    bool big = (outer_r >= 25.0f);
    float line_h = big ? 16.5f : 13.5f;
    float y = k.center.y + outer_r * 0.82f + 2.0f;
    float tw = std::max(64.0f, outer_r * 3.0f);
    if (!k.value_text.empty()) {
        D2D1_COLOR_F vc = (!k.enabled || !k.active) ? theme::TextMuted : ((k.dragging || k.hovered) ? theme::GoldBright : theme::TextPrimary);
        gpu.DrawTextEllipsis(k.value_text, big ? gpu.Fonts().mono_reg.Get() : gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(k.center.x - tw * 0.5f, y, k.center.x + tw * 0.5f, y + line_h),
                             vc, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += line_h;
    }
    if (!k.title_text.empty()) {
        gpu.DrawTextEllipsis(k.title_text, big ? gpu.Fonts().ui_small.Get() : gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(k.center.x - tw * 0.5f, y, k.center.x + tw * 0.5f, y + line_h),
                             (k.active && k.enabled) ? k.accent : theme::TextSecondary, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += line_h - 1.0f;
    }
    if (!k.sub_text.empty()) {
        gpu.DrawTextEllipsis(k.sub_text, gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(k.center.x - tw * 0.55f, y, k.center.x + tw * 0.55f, y + 14.0f),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

inline void DrawNavTab(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                       const std::wstring& label, NavIcon icon, bool active, bool hovered) {
    D2D1_COLOR_F bg = active ? theme::GoldDarkBg : (hovered ? theme::BgControl : Rgba(0, 0, 0, 0));
    D2D1_COLOR_F bdr = active ? theme::GoldDim : (hovered ? theme::BorderSubtle : Rgba(0, 0, 0, 0));
    if (bg.a > 0.01f) {
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
        ctx->FillRoundedRectangle(rr, gpu.Solid(bg));
        ctx->DrawRoundedRectangle(rr, gpu.Solid(bdr), 1.0f);
    }
    if (active) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(r.left + 14.0f, r.bottom - 3.5f, r.right - 14.0f, r.bottom - 1.0f), 1.2f, 1.2f),
            gpu.Solid(theme::GoldBright));
    }

    D2D1_COLOR_F fg = active ? theme::GoldBright : (hovered ? theme::TextPrimary : theme::TextSecondary);
    float cy = (r.top + r.bottom) * 0.5f;
    float ix = r.left + 18.0f;

    if (icon == NavIcon::Home) {
        // Minimal house / core chassis icon
        auto* br = gpu.Solid(fg);
        ctx->DrawLine(D2D1::Point2F(ix - 6.5f, cy), D2D1::Point2F(ix, cy - 6.0f), br, 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix, cy - 6.0f), D2D1::Point2F(ix + 6.5f, cy), br, 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix - 4.5f, cy - 1.0f), D2D1::Point2F(ix - 4.5f, cy + 5.5f), br, 1.5f);
        ctx->DrawLine(D2D1::Point2F(ix + 4.5f, cy - 1.0f), D2D1::Point2F(ix + 4.5f, cy + 5.5f), br, 1.5f);
        ctx->DrawLine(D2D1::Point2F(ix - 4.5f, cy + 5.5f), D2D1::Point2F(ix + 4.5f, cy + 5.5f), br, 1.5f);
    } else if (icon == NavIcon::Waveform) {
        // Parametric EQ / DSP curve icon
        auto* br = gpu.Solid(fg);
        ctx->DrawLine(D2D1::Point2F(ix - 7.0f, cy + 1.0f), D2D1::Point2F(ix - 3.5f, cy - 5.0f), br, 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix - 3.5f, cy - 5.0f), D2D1::Point2F(ix + 1.0f, cy + 5.0f), br, 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix + 1.0f, cy + 5.0f), D2D1::Point2F(ix + 4.5f, cy - 2.5f), br, 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix + 4.5f, cy - 2.5f), D2D1::Point2F(ix + 7.5f, cy), br, 1.6f);
    } else if (icon == NavIcon::Player) {
        // Play triangle inside circle
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(ix, cy), 7.0f, 7.0f), gpu.Solid(fg), 1.4f);
        ctx->DrawLine(D2D1::Point2F(ix - 2.0f, cy - 3.5f), D2D1::Point2F(ix + 3.5f, cy), gpu.Solid(fg), 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix + 3.5f, cy), D2D1::Point2F(ix - 2.0f, cy + 3.5f), gpu.Solid(fg), 1.6f);
        ctx->DrawLine(D2D1::Point2F(ix - 2.0f, cy + 3.5f), D2D1::Point2F(ix - 2.0f, cy - 3.5f), gpu.Solid(fg), 1.6f);
    } else {
        // Minimal gear circle + spokes
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(ix, cy), 4.2f, 4.2f), gpu.Solid(fg), 1.5f);
        for (int k = 0; k < 6; ++k) {
            float a = k * (kPi / 3.0f);
            ctx->DrawLine(
                D2D1::Point2F(ix + std::cos(a) * 4.8f, cy + std::sin(a) * 4.8f),
                D2D1::Point2F(ix + std::cos(a) * 7.2f, cy + std::sin(a) * 7.2f),
                gpu.Solid(fg), 1.5f);
        }
    }

    gpu.DrawTextEllipsis(label, active ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                         D2D1::RectF(r.left + 32.0f, r.top, r.right - 8.0f, r.bottom),
                         fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

// iPhone / iOS-style toggle switch row for Settings (label left, sliding pill switch right)
inline void DrawIosToggleRow(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const std::wstring& label, bool on, bool hovered, bool enabled,
                             const D2D1_COLOR_F& active_col = theme::Gold) {
    D2D1_COLOR_F row_bg = !enabled ? theme::ToggleRowDis
                        : (hovered ? theme::BgControlHov : theme::ToggleRowBg);
    D2D1_COLOR_F row_bdr = !enabled ? theme::BorderSubtle
                         : (hovered ? theme::GoldDim : theme::BorderControl);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(row_bg));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(row_bdr), 1.0f);

    float cy = (r.top + r.bottom) * 0.5f;
    float sw_h = std::clamp(theme::RectH(r) * 0.58f, 20.0f, 26.0f);
    float sw_w = sw_h * 1.82f;
    D2D1_RECT_F tr = D2D1::RectF(r.right - 12.0f - sw_w, cy - sw_h * 0.5f, r.right - 12.0f, cy + sw_h * 0.5f);

    // Label on the left
    D2D1_COLOR_F txt_col = !enabled ? theme::TextDisabled : (on ? theme::TextPrimary : theme::TextSecondary);
    gpu.DrawTextEllipsis(label, gpu.Fonts().ui_med.Get(),
                         D2D1::RectF(r.left + 12.0f, r.top, tr.left - 12.0f, r.bottom),
                         txt_col, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    // iOS pill switch track
    D2D1_COLOR_F track_fill = !enabled
        ? (on ? D2D1::ColorF(active_col.r * 0.45f, active_col.g * 0.45f, active_col.b * 0.45f, 0.70f) : theme::ToggleOffTrk)
        : (on ? active_col : theme::ToggleOffTrk);
    D2D1_COLOR_F track_bdr = !enabled ? theme::BorderSubtle
                           : (on ? D2D1::ColorF(std::min(1.0f, active_col.r + 0.14f), std::min(1.0f, active_col.g + 0.14f), std::min(1.0f, active_col.b + 0.14f), 0.9f)
                                 : theme::BorderControl);
    D2D1_ROUNDED_RECT trr = D2D1::RoundedRect(tr, sw_h * 0.5f, sw_h * 0.5f);
    if (enabled && on) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left - 1.5f, tr.top - 1.5f, tr.right + 1.5f, tr.bottom + 1.5f),
                                                    sw_h * 0.5f + 1.5f, sw_h * 0.5f + 1.5f),
                                  gpu.Solid(D2D1::ColorF(active_col.r, active_col.g, active_col.b, 0.22f)));
    }
    ctx->FillRoundedRectangle(trr, gpu.Solid(track_fill));
    ctx->DrawRoundedRectangle(trr, gpu.Solid(track_bdr), 1.0f);

    // Circular white/ivory sliding knob thumb
    float thumb_r = sw_h * 0.5f - 2.6f;
    float thumb_x = on ? (tr.right - sw_h * 0.5f) : (tr.left + sw_h * 0.5f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy + 1.0f), thumb_r + 0.6f, thumb_r + 0.6f),
                     gpu.Solid(Rgba(0, 0, 0, theme::IsLightMode() ? 0.16f : 0.32f)));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy), thumb_r, thumb_r),
                     gpu.Solid(enabled ? Rgba(252, 253, 255) : Rgba(184, 192, 206)));
}

// Crisp GPU vector heart icon (filled when favorited, outlined when not)
inline void DrawHeartIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F c, float s,
                          bool filled, bool hovered, bool with_backdrop = false) {
    if (with_backdrop) {
        float br = s * 1.55f;
        ctx->FillEllipse(D2D1::Ellipse(c, br, br), gpu.Solid(hovered ? Rgba(18, 24, 36, 0.88f) : Rgba(10, 14, 22, 0.72f)));
        ctx->DrawEllipse(D2D1::Ellipse(c, br, br), gpu.Solid(filled ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.65f) : Rgba(255, 255, 255, hovered ? 0.35f : 0.16f)), 1.0f);
    }
    ComPtr<ID2D1Factory> fac;
    ctx->GetFactory(fac.GetAddressOf());
    if (!fac) return;
    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(fac->CreatePathGeometry(geo.GetAddressOf()))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(sink.GetAddressOf()))) return;

    float x = c.x, y = c.y;
    sink->BeginFigure(D2D1::Point2F(x, y + s * 0.82f), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddBezier(D2D1::BezierSegment(
        D2D1::Point2F(x - s * 1.25f, y + s * 0.12f),
        D2D1::Point2F(x - s * 1.10f, y - s * 0.92f),
        D2D1::Point2F(x, y - s * 0.30f)));
    sink->AddBezier(D2D1::BezierSegment(
        D2D1::Point2F(x + s * 1.10f, y - s * 0.92f),
        D2D1::Point2F(x + s * 1.25f, y + s * 0.12f),
        D2D1::Point2F(x, y + s * 0.82f)));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();

    if (filled) {
        D2D1_COLOR_F col = hovered ? Rgba(255, 118, 128) : Rgba(238, 92, 108);
        ctx->FillGeometry(geo.Get(), gpu.Solid(col));
    } else {
        D2D1_COLOR_F col = hovered ? theme::GoldBright
                         : (with_backdrop ? Rgba(220, 228, 240, 0.88f)
                                          : (theme::IsLightMode() ? Rgba(110, 124, 148, 0.90f) : Rgba(210, 218, 232, 0.85f)));
        ctx->DrawGeometry(geo.Get(), gpu.Solid(col), 1.45f);
    }
}

// Crisp GPU vector vertical 3-dots menu button (⋮)
inline void DrawVerticalDotsIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F c, float r,
                                 bool hovered, bool with_backdrop = true) {
    if (with_backdrop) {
        ctx->FillEllipse(D2D1::Ellipse(c, r, r), gpu.Solid(hovered ? Rgba(24, 32, 48, 0.92f) : Rgba(10, 14, 22, 0.72f)));
        ctx->DrawEllipse(D2D1::Ellipse(c, r, r), gpu.Solid(hovered ? theme::GoldOnOled : Rgba(255, 255, 255, 0.18f)), 1.0f);
    }
    D2D1_COLOR_F dc = hovered ? (with_backdrop ? theme::GoldOnOled : theme::GoldBright)
                    : (with_backdrop ? Rgba(224, 230, 240, 0.92f) : theme::TextSecondary);
    float sp = r * 0.38f;
    float dr = std::max(1.35f, r * 0.13f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y - sp), dr, dr), gpu.Solid(dc));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y),      dr, dr), gpu.Solid(dc));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y + sp), dr, dr), gpu.Solid(dc));
}

// Sleek Obsidian + Champagne Gold "Hi-Res" badge (matches Android Aurallis Core)
inline void DrawHiResBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 4.0f, 4.0f);
    if (theme::IsLightMode()) {
        ctx->FillRoundedRectangle(rr, gpu.Solid(Rgba(255, 255, 255, 0.92f)));
        ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(218, 178, 92, 0.90f)), 1.0f);
        gpu.DrawTextEllipsis(L"Hi-Res", gpu.Fonts().mono_small.Get(), r, theme::GoldBright,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    } else {
        ctx->FillRoundedRectangle(rr, gpu.Solid(Rgba(12, 16, 26, 0.88f)));
        ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(226, 188, 112, 0.85f)), 1.0f);
        gpu.DrawTextEllipsis(L"Hi-Res", gpu.Fonts().mono_small.Get(), r, theme::GoldOnOled,
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

// Crisp Emerald Green "DSD" badge (#34D399 dark / #2EAD7F light) to distinguish 1-bit DSD (DSF/DFF) from PCM Hi-Res
inline void DrawDsdBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 4.0f, 4.0f);
    if (theme::IsLightMode()) {
        ctx->FillRoundedRectangle(rr, gpu.Solid(Rgba(255, 255, 255, 0.94f)));
        ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(46, 173, 127, 0.92f)), 1.0f);
        gpu.DrawTextEllipsis(L"DSD", gpu.Fonts().mono_small.Get(), r, Rgba(46, 173, 127),
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    } else {
        ctx->FillRoundedRectangle(rr, gpu.Solid(Rgba(10, 20, 18, 0.90f)));
        ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(52, 211, 153, 0.88f)), 1.0f);
        gpu.DrawTextEllipsis(L"DSD", gpu.Fonts().mono_small.Get(), r, Rgba(52, 211, 153),
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

inline void DrawQualityBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r, bool is_dsd) {
    if (is_dsd) DrawDsdBadge(gpu, ctx, r);
    else DrawHiResBadge(gpu, ctx, r);
}

} // namespace widgets
} // namespace aurallis
