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

enum class NavIcon { Settings, Waveform, Home, Player, NowPlaying };

enum class TransportIcon { Prev, Play, Pause, Stop, Next, Shuffle, Repeat, RepeatOne };

// Google Material Symbols (24x24 Rounded/Outlined) semantic icon set
enum class MsIcon {
    PlayCircle, LibraryMusic, Equalizer, Tune, Settings,
    Cable, Memory, Palette, Info, MenuBook, CheckCircle,
    Description, Refresh, Folder, CreateNewFolder, Delete,
    Lyrics, QueueMusic, ExpandMore, CloudDone, ZoomOut, ZoomIn, Add, GraphicEq, VuMeter, Search, Close
};

// Shared rounded cap/join stroke style for crisp Material Symbols Rounded geometry
inline ComPtr<ID2D1StrokeStyle> MakeRoundStroke(ID2D1DeviceContext* ctx) {
    ComPtr<ID2D1Factory> fac;
    ctx->GetFactory(fac.GetAddressOf());
    ComPtr<ID2D1StrokeStyle> ss;
    if (fac) {
        D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND);
        fac->CreateStrokeStyle(props, nullptr, 0, ss.GetAddressOf());
    }
    return ss;
}

// Render Material Symbols Rounded 24x24 vector icon centered at (cx, cy) with size `sz`
inline void DrawMsIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, float cx, float cy, float sz,
                       MsIcon icon, const D2D1_COLOR_F& col, bool filled_accent = false) {
    auto* br = gpu.Solid(col);
    auto ss_sp = MakeRoundStroke(ctx);
    ID2D1StrokeStyle* ss = ss_sp.Get();
    float k = sz / 24.0f;
    float x0 = cx - sz * 0.5f;
    float y0 = cy - sz * 0.5f;
    auto pt = [&](float x, float y) { return D2D1::Point2F(x0 + x * k, y0 + y * k); };
    auto rc = [&](float l, float t, float r, float b) { return D2D1::RectF(x0 + l * k, y0 + t * k, x0 + r * k, y0 + b * k); };
    float sw = std::max(1.25f, 1.75f * k);

    auto draw_poly = [&](std::initializer_list<D2D1_POINT_2F> pts, bool closed, bool fill) {
        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());
        if (!fac || pts.size() < 2) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(fac->CreatePathGeometry(geo.GetAddressOf()))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(sink.GetAddressOf()))) return;
        auto it = pts.begin();
        sink->BeginFigure(*it, fill ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (++it; it != pts.end(); ++it) sink->AddLine(*it);
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        sink->Close();
        if (fill) ctx->FillGeometry(geo.Get(), br);
        else ctx->DrawGeometry(geo.Get(), br, sw, ss);
    };

    switch (icon) {
        case MsIcon::PlayCircle:
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 9.0f * k, 9.0f * k), br, sw, ss);
            draw_poly({ pt(10.0f, 8.4f), pt(16.2f, 12.0f), pt(10.0f, 15.6f) }, true, true);
            break;
        case MsIcon::LibraryMusic:
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc(6, 3.2f, 20, 17.2f), 2.2f * k, 2.2f * k), br, sw, ss);
            draw_poly({ pt(3.8f, 7.4f), pt(3.8f, 19.0f), pt(5.0f, 20.4f), pt(16.8f, 20.4f) }, false, false);
            ctx->DrawEllipse(D2D1::Ellipse(pt(12.2f, 13.0f), 1.6f * k, 1.6f * k), br, sw, ss);
            if (filled_accent) ctx->FillEllipse(D2D1::Ellipse(pt(12.2f, 13.0f), 1.6f * k, 1.6f * k), br);
            draw_poly({ pt(13.8f, 13.0f), pt(13.8f, 7.6f), pt(16.8f, 7.0f) }, false, false);
            break;
        case MsIcon::Equalizer:
            ctx->DrawLine(pt(5.2f, 19.0f), pt(5.2f, 12.0f), br, sw * 1.28f, ss);
            ctx->DrawLine(pt(10.0f, 19.0f), pt(10.0f, 5.0f), br, sw * 1.28f, ss);
            ctx->DrawLine(pt(14.8f, 19.0f), pt(14.8f, 9.8f), br, sw * 1.28f, ss);
            ctx->DrawLine(pt(19.4f, 19.0f), pt(19.4f, 14.0f), br, sw * 1.28f, ss);
            break;
        case MsIcon::Tune: {
            // Material Symbols `tune`: 3 horizontal slider tracks with crisp circular handles
            auto slider = [&](float y, float hx) {
                ctx->DrawLine(pt(4.0f, y), pt(hx - 2.4f, y), br, sw, ss);
                ctx->DrawLine(pt(hx + 2.4f, y), pt(20.0f, y), br, sw, ss);
                if (filled_accent) ctx->FillEllipse(D2D1::Ellipse(pt(hx, y), 2.2f * k, 2.2f * k), br);
                else ctx->DrawEllipse(D2D1::Ellipse(pt(hx, y), 2.2f * k, 2.2f * k), br, sw, ss);
            };
            slider(6.2f, 9.2f);
            slider(12.0f, 15.2f);
            slider(17.8f, 10.2f);
            break;
        }
        case MsIcon::Settings: {
            // Material Symbols `settings`: 8-tooth precision ring + center aperture
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 3.1f * k, 3.1f * k), br, sw, ss);
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 6.8f * k, 6.8f * k), br, sw, ss);
            for (int i = 0; i < 8; ++i) {
                float a = i * (kPi * 0.25f);
                ctx->DrawLine(
                    D2D1::Point2F(cx + std::cos(a) * 6.8f * k, cy + std::sin(a) * 6.8f * k),
                    D2D1::Point2F(cx + std::cos(a) * 9.5f * k, cy + std::sin(a) * 9.5f * k),
                    br, sw * 1.12f, ss);
            }
            break;
        }
        case MsIcon::Cable:
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc(4.5f, 9.5f, 8.8f, 15.5f), 1.4f * k, 1.4f * k), br, sw, ss);
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc(15.2f, 8.5f, 19.5f, 14.5f), 1.4f * k, 1.4f * k), br, sw, ss);
            ctx->DrawLine(pt(6.6f, 9.5f), pt(6.6f, 6.2f), br, sw, ss);
            ctx->DrawLine(pt(17.4f, 8.5f), pt(17.4f, 5.2f), br, sw, ss);
            draw_poly({ pt(6.6f, 15.5f), pt(6.6f, 18.6f), pt(12.0f, 18.6f), pt(12.0f, 5.8f), pt(17.4f, 5.8f) }, false, false);
            break;
        case MsIcon::Memory:
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc(6.0f, 6.0f, 18.0f, 18.0f), 2.0f * k, 2.0f * k), br, sw, ss);
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(rc(9.6f, 9.6f, 14.4f, 14.4f), 0.9f * k, 0.9f * k), br, sw, ss);
            for (float p : { 9.2f, 14.8f }) {
                ctx->DrawLine(pt(p, 3.2f), pt(p, 6.0f), br, sw, ss);
                ctx->DrawLine(pt(p, 18.0f), pt(p, 20.8f), br, sw, ss);
                ctx->DrawLine(pt(3.2f, p), pt(6.0f, p), br, sw, ss);
                ctx->DrawLine(pt(18.0f, p), pt(20.8f, p), br, sw, ss);
            }
            break;
        case MsIcon::Palette:
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 8.6f * k, 8.6f * k), br, sw, ss);
            ctx->FillEllipse(D2D1::Ellipse(pt(8.2f, 10.4f), 1.25f * k, 1.25f * k), br);
            ctx->FillEllipse(D2D1::Ellipse(pt(11.4f, 7.6f), 1.25f * k, 1.25f * k), br);
            ctx->FillEllipse(D2D1::Ellipse(pt(15.4f, 8.6f), 1.25f * k, 1.25f * k), br);
            ctx->FillEllipse(D2D1::Ellipse(pt(16.0f, 13.0f), 1.25f * k, 1.25f * k), br);
            break;
        case MsIcon::Info:
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 8.8f * k, 8.8f * k), br, sw, ss);
            ctx->FillEllipse(D2D1::Ellipse(pt(12.0f, 8.2f), 1.0f * k, 1.0f * k), br);
            ctx->DrawLine(pt(12.0f, 11.2f), pt(12.0f, 16.4f), br, sw, ss);
            break;
        case MsIcon::MenuBook:
            draw_poly({ pt(3.2f, 6.0f), pt(10.5f, 6.0f), pt(12.0f, 7.6f), pt(12.0f, 19.2f), pt(10.5f, 17.8f), pt(3.2f, 17.8f) }, true, false);
            draw_poly({ pt(20.8f, 6.0f), pt(13.5f, 6.0f), pt(12.0f, 7.6f), pt(12.0f, 19.2f), pt(13.5f, 17.8f), pt(20.8f, 17.8f) }, true, false);
            break;
        case MsIcon::CheckCircle:
            ctx->DrawEllipse(D2D1::Ellipse(pt(12, 12), 8.8f * k, 8.8f * k), br, sw, ss);
            draw_poly({ pt(8.2f, 12.2f), pt(10.8f, 14.8f), pt(16.0f, 9.4f) }, false, false);
            break;
        case MsIcon::Description:
            draw_poly({ pt(6.0f, 3.4f), pt(14.0f, 3.4f), pt(18.2f, 7.6f), pt(18.2f, 20.6f), pt(6.0f, 20.6f) }, true, false);
            draw_poly({ pt(14.0f, 3.4f), pt(14.0f, 7.6f), pt(18.2f, 7.6f) }, false, false);
            ctx->DrawLine(pt(9.0f, 12.4f), pt(15.0f, 12.4f), br, sw, ss);
            ctx->DrawLine(pt(9.0f, 16.2f), pt(13.2f, 16.2f), br, sw, ss);
            break;
        case MsIcon::Refresh: {
            ComPtr<ID2D1Factory> fac;
            ctx->GetFactory(fac.GetAddressOf());
            if (fac) {
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf()))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                        sink->BeginFigure(pt(19.0f, 9.6f), D2D1_FIGURE_BEGIN_HOLLOW);
                        sink->AddArc(D2D1::ArcSegment(pt(18.4f, 15.8f), D2D1::SizeF(7.4f * k, 7.4f * k), 0.0f,
                                                      D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                        sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        sink->Close();
                        ctx->DrawGeometry(geo.Get(), br, sw, ss);
                    }
                }
            }
            draw_poly({ pt(19.4f, 5.2f), pt(19.4f, 10.2f), pt(14.4f, 10.2f) }, false, false);
            break;
        }
        case MsIcon::Folder:
            draw_poly({ pt(3.2f, 6.2f), pt(9.8f, 6.2f), pt(11.6f, 8.2f), pt(20.8f, 8.2f), pt(20.8f, 18.6f), pt(3.2f, 18.6f) }, true, false);
            break;
        case MsIcon::CreateNewFolder:
            draw_poly({ pt(3.2f, 6.2f), pt(9.8f, 6.2f), pt(11.6f, 8.2f), pt(20.8f, 8.2f), pt(20.8f, 18.6f), pt(3.2f, 18.6f) }, true, false);
            ctx->DrawLine(pt(12.0f, 10.8f), pt(12.0f, 15.8f), br, sw, ss);
            ctx->DrawLine(pt(9.5f, 13.3f), pt(14.5f, 13.3f), br, sw, ss);
            break;
        case MsIcon::Delete:
            ctx->DrawLine(pt(4.5f, 7.0f), pt(19.5f, 7.0f), br, sw, ss);
            draw_poly({ pt(9.2f, 7.0f), pt(9.2f, 4.6f), pt(14.8f, 4.6f), pt(14.8f, 7.0f) }, false, false);
            draw_poly({ pt(6.5f, 7.0f), pt(7.5f, 19.6f), pt(16.5f, 19.6f), pt(17.5f, 7.0f) }, false, false);
            break;
        case MsIcon::Lyrics:
        case MsIcon::QueueMusic:
            ctx->DrawLine(pt(4.0f, 6.5f), pt(14.2f, 6.5f), br, sw, ss);
            ctx->DrawLine(pt(4.0f, 10.8f), pt(14.2f, 10.8f), br, sw, ss);
            ctx->DrawLine(pt(4.0f, 15.0f), pt(10.2f, 15.0f), br, sw, ss);
            ctx->DrawEllipse(D2D1::Ellipse(pt(16.2f, 16.8f), 1.8f * k, 1.8f * k), br, sw, ss);
            draw_poly({ pt(18.0f, 16.8f), pt(18.0f, 9.0f), pt(21.0f, 8.2f) }, false, false);
            break;
        case MsIcon::ExpandMore:
            draw_poly({ pt(6.5f, 9.5f), pt(12.0f, 15.0f), pt(17.5f, 9.5f) }, false, false);
            break;
        case MsIcon::CloudDone:
            draw_poly({ pt(7.5f, 13.2f), pt(10.6f, 16.2f), pt(16.8f, 9.8f) }, false, false);
            ctx->DrawEllipse(D2D1::Ellipse(pt(12.0f, 12.5f), 8.2f * k, 7.4f * k), br, sw * 0.85f, ss);
            break;
        case MsIcon::ZoomOut:
            ctx->DrawEllipse(D2D1::Ellipse(pt(10.5f, 10.5f), 6.2f * k, 6.2f * k), br, sw, ss);
            ctx->DrawLine(pt(15.2f, 15.2f), pt(20.0f, 20.0f), br, sw, ss);
            ctx->DrawLine(pt(8.0f, 10.5f), pt(13.0f, 10.5f), br, sw, ss);
            break;
        case MsIcon::ZoomIn:
            ctx->DrawEllipse(D2D1::Ellipse(pt(10.5f, 10.5f), 6.2f * k, 6.2f * k), br, sw, ss);
            ctx->DrawLine(pt(15.2f, 15.2f), pt(20.0f, 20.0f), br, sw, ss);
            ctx->DrawLine(pt(8.0f, 10.5f), pt(13.0f, 10.5f), br, sw, ss);
            ctx->DrawLine(pt(10.5f, 8.0f), pt(10.5f, 13.0f), br, sw, ss);
            break;
        case MsIcon::Add:
            ctx->DrawLine(pt(12.0f, 5.2f), pt(12.0f, 18.8f), br, sw, ss);
            ctx->DrawLine(pt(5.2f, 12.0f), pt(18.8f, 12.0f), br, sw, ss);
            break;
        case MsIcon::GraphicEq:
            ctx->DrawLine(pt(4.5f, 10.2f), pt(4.5f, 13.8f), br, sw * 1.18f, ss);
            ctx->DrawLine(pt(8.2f, 7.2f), pt(8.2f, 16.8f), br, sw * 1.18f, ss);
            ctx->DrawLine(pt(12.0f, 4.4f), pt(12.0f, 19.6f), br, sw * 1.18f, ss);
            ctx->DrawLine(pt(15.8f, 7.2f), pt(15.8f, 16.8f), br, sw * 1.18f, ss);
            ctx->DrawLine(pt(19.5f, 10.2f), pt(19.5f, 13.8f), br, sw * 1.18f, ss);
            break;
        case MsIcon::VuMeter: {
            // Material Symbols `speed` / analog VU dial arc + needle + pivot
            ComPtr<ID2D1Factory> fac;
            ctx->GetFactory(fac.GetAddressOf());
            if (fac) {
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf()))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                        float rx = 8.4f * k, ry = 8.4f * k;
                        D2D1_POINT_2F c = pt(12.0f, 16.4f);
                        float a0 = -kPi * 0.88f, a1 = -kPi * 0.12f;
                        sink->BeginFigure(D2D1::Point2F(c.x + std::cos(a0) * rx, c.y + std::sin(a0) * ry), D2D1_FIGURE_BEGIN_HOLLOW);
                        sink->AddArc(D2D1::ArcSegment(
                            D2D1::Point2F(c.x + std::cos(a1) * rx, c.y + std::sin(a1) * ry),
                            D2D1::SizeF(rx, ry), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                        sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        sink->Close();
                        ctx->DrawGeometry(geo.Get(), br, sw, ss);
                    }
                }
            }
            ctx->DrawLine(pt(12.0f, 16.4f), pt(16.0f, 10.6f), br, sw, ss);
            ctx->FillEllipse(D2D1::Ellipse(pt(12.0f, 16.4f), 1.6f * k, 1.6f * k), br);
            break;
        }
        case MsIcon::Search:
            ctx->DrawEllipse(D2D1::Ellipse(pt(10.6f, 10.6f), 6.2f * k, 6.2f * k), br, sw, ss);
            ctx->DrawLine(pt(15.3f, 15.3f), pt(19.8f, 19.8f), br, sw * 1.08f, ss);
            break;
        case MsIcon::Close:
            ctx->DrawLine(pt(6.2f, 6.2f), pt(17.8f, 17.8f), br, sw, ss);
            ctx->DrawLine(pt(17.8f, 6.2f), pt(6.2f, 17.8f), br, sw, ss);
            break;
    }
}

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
        return D2D1::RectF(popup_rect.right - 13.0f, popup_rect.top + 4.0f, popup_rect.right - 3.0f, popup_rect.bottom - 4.0f);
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

// Obsidian Studio Dark / Airy Sky-Mist Luminous Backdrop (matching Android AurallisBackdrop!)
inline void DrawWindowBackdrop(GpuContext& gpu, ID2D1DeviceContext* ctx, float w, float h) {
    if (!theme::IsLightMode()) {
        ctx->FillRectangle(D2D1::RectF(0, 0, w, h), gpu.Solid(theme::BgChassis));
        return;
    }

    // 1. Subtle morning sky-pearl base linear gradient (#F2F7FF -> #FAFCFF -> #F0F6FD)
    {
        ComPtr<ID2D1LinearGradientBrush> base_grad;
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, Rgba(241, 247, 255) },
            { 0.48f, Rgba(250, 252, 255) },
            { 1.00f, Rgba(239, 246, 253) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(w * 0.25f, h)),
                coll.Get(), base_grad.GetAddressOf());
        }
        ctx->FillRectangle(D2D1::RectF(0, 0, w, h),
                           base_grad ? static_cast<ID2D1Brush*>(base_grad.Get())
                                     : static_cast<ID2D1Brush*>(gpu.Solid(theme::BgChassis)));
    }

    // 2. Four delicate, airy radial sky-mist bokeh clouds (lighter pastel tint)
    auto draw_cloud = [&](float cx, float cy, float radius, const D2D1_COLOR_F& c0, const D2D1_COLOR_F& c1) {
        if (radius <= 1.0f) return;
        D2D1_COLOR_F c2 = c1; c2.a = 0.0f;
        D2D1_GRADIENT_STOP stops[3] = { { 0.00f, c0 }, { 0.48f, c1 }, { 1.00f, c2 } };
        ComPtr<ID2D1GradientStopCollection> coll;
        ComPtr<ID2D1RadialGradientBrush> rbr;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            if (SUCCEEDED(ctx->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), radius, radius),
                    coll.Get(), rbr.GetAddressOf()))) {
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), rbr.Get());
            }
        }
    };
    float ref = std::max(w, h);
    draw_cloud(w * 0.12f, h * 0.12f, ref * 0.56f, Rgba(114, 192, 255, 0.24f), Rgba(142, 208, 255, 0.09f));
    draw_cloud(w * 0.88f, h * 0.16f, ref * 0.52f, Rgba(255, 208, 152, 0.19f), Rgba(255, 226, 184, 0.07f));
    draw_cloud(w * 0.18f, h * 0.84f, ref * 0.54f, Rgba(182, 168, 255, 0.13f), Rgba(204, 194, 255, 0.05f));
    draw_cloud(w * 0.84f, h * 0.86f, ref * 0.54f, Rgba(114, 222, 214, 0.16f), Rgba(150, 234, 226, 0.06f));
}

// Borderless Tonal Surface Card with Apple-Style Top Specular Hairline (DESIGN.md Surface 1)
inline void DrawCardFrame(GpuContext& gpu, ID2D1DeviceContext* ctx, float w, float h,
                          const std::wstring& title, const std::wstring& subtitle = L"",
                          const std::wstring& right_badge = L"", const D2D1_COLOR_F* badge_color = nullptr) {
    constexpr float kRad = 14.0f;
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), kRad, kRad);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgCard));

    // Ultra-subtle outer rim + crisp 1px top specular highlight (no heavy dark 1px box)
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderHairline), 0.9f);
    ctx->DrawLine(D2D1::Point2F(kRad, 1.0f), D2D1::Point2F(w - kRad, 1.0f),
                  gpu.Solid(theme::BorderHairlineTop), 1.0f);

    if (!title.empty()) {
        float title_right = right_badge.empty() ? (w - 20.0f) : (w - 144.0f);
        gpu.DrawTextEllipsis(title, gpu.Fonts().card_title.Get(),
                             D2D1::RectF(18.0f, 10.0f, std::max(80.0f, title_right), 36.0f),
                             theme::TextPrimary);
        if (!subtitle.empty() && right_badge.empty()) {
            gpu.DrawTextEllipsis(subtitle, gpu.Fonts().card_sub.Get(),
                                 D2D1::RectF(18.0f, 10.0f, w - 18.0f, 36.0f),
                                 theme::TextMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        if (!right_badge.empty()) {
            D2D1_COLOR_F bc = badge_color ? *badge_color : theme::Gold;
            D2D1_RECT_F br = D2D1::RectF(w - 138.0f, 12.0f, w - 16.0f, 34.0f);
            D2D1_ROUNDED_RECT brr = D2D1::RoundedRect(br, 7.0f, 7.0f);
            ctx->FillRoundedRectangle(brr, gpu.Solid(D2D1::ColorF(bc.r, bc.g, bc.b, 0.13f)));
            gpu.DrawTextEllipsis(right_badge, gpu.Fonts().mono_small.Get(), br, bc,
                                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        ctx->DrawLine(D2D1::Point2F(18.0f, 40.0f), D2D1::Point2F(w - 18.0f, 40.0f),
                      gpu.Solid(theme::BorderHairline), 0.8f);
    }
}

// Apple HIG Segmented Control Track (Borderless Surface 2 pill container)
inline void DrawSegmentedContainer(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r, float radius = 9.0f) {
    ctx->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), gpu.Solid(theme::BgSubCard));
}

// Apple HIG Segmented Control Item (Floating Surface 3 / White thumb when active)
inline void DrawSegmentedItem(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                              const std::wstring& label, bool active, bool hovered, bool enabled = true,
                              bool gold_tint = false) {
    D2D1_COLOR_F fg = !enabled ? theme::TextDisabled
                    : (active ? (gold_tint ? theme::GoldBright : theme::TextPrimary)
                              : (hovered ? theme::TextPrimary : theme::TextSecondary));
    if (active) {
        D2D1_RECT_F thumb = D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f);
        if (theme::IsLightMode() && !gold_tint) {
            D2D1_RECT_F sh = D2D1::RectF(thumb.left, thumb.top + 1.0f, thumb.right, thumb.bottom + 1.5f);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 7.0f, 7.0f), gpu.Solid(Rgba(0, 0, 0, 0.08f)));
        }
        D2D1_COLOR_F bg = gold_tint ? theme::GoldDarkBg
                        : (theme::IsLightMode() ? Rgba(255, 255, 255) : theme::BgControl);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(thumb, 7.0f, 7.0f), gpu.Solid(bg));
        if (gold_tint) {
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(thumb, 7.0f, 7.0f), gpu.Solid(theme::BorderFocus), 0.9f);
        } else if (!theme::IsLightMode()) {
            ctx->DrawLine(D2D1::Point2F(thumb.left + 6.0f, thumb.top + 0.5f),
                          D2D1::Point2F(thumb.right - 6.0f, thumb.top + 0.5f),
                          gpu.Solid(Rgba(255, 255, 255, 0.08f)), 0.8f);
        }
    } else if (hovered && enabled) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f),
                                  gpu.Solid(theme::IsLightMode() ? Rgba(0, 0, 0, 0.035f) : Rgba(255, 255, 255, 0.04f)));
    }
    float hpad = (theme::RectW(r) < 52.0f) ? 1.5f : 4.0f;
    IDWriteTextFormat* tf = (theme::RectH(r) < 25.0f || theme::RectW(r) < 52.0f)
        ? gpu.Fonts().ui_xs.Get()
        : (active ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_small.Get());
    gpu.DrawTextEllipsis(label, tf, theme::PadRect(r, hpad, 0.0f, hpad, 0.0f), fg,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawButton(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                       const std::wstring& label, bool primary, bool hovered, bool pressed, bool enabled,
                       bool active_accent = false) {
    D2D1_COLOR_F fill = theme::BgControl;
    D2D1_COLOR_F border = Rgba(0, 0, 0, 0);
    D2D1_COLOR_F text = theme::TextPrimary;

    if (!enabled) {
        fill = theme::BgControlDis;
        text = theme::TextDisabled;
    } else if (primary) {
        if (theme::IsLightMode()) {
            fill = pressed ? Rgba(146, 110, 38) : (hovered ? Rgba(184, 144, 62) : theme::Gold);
            text = Rgba(255, 255, 255);
        } else {
            fill = pressed ? Rgba(188, 154, 86) : (hovered ? theme::GoldBright : theme::Gold);
            text = Rgba(13, 13, 15);
        }
    } else if (active_accent) {
        fill = hovered ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.22f) : theme::GoldDarkBg;
        border = theme::BorderFocus;
        text = theme::GoldBright;
    } else {
        fill = pressed ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl);
        if (hovered) border = theme::BorderControl;
        text = theme::TextPrimary;
    }

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    if (border.a > 0.01f) {
        ctx->DrawRoundedRectangle(rr, gpu.Solid(border), 0.9f);
    }
    gpu.DrawTextEllipsis(label, primary ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                         theme::PadRect(r, 8.0f, 0.0f, 8.0f, 0.0f), text,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawStatusPill(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           const std::wstring& label, const std::string& kind) {
    D2D1_COLOR_F bg = theme::BgControl;
    D2D1_COLOR_F dot = theme::TextMuted;
    D2D1_COLOR_F text = theme::TextSecondary;

    if (kind == "playing") {
        bg = theme::EmeraldBg; dot = theme::Emerald; text = theme::Emerald;
    } else if (kind == "waiting" || kind == "buffering" || kind == "reconnecting") {
        bg = theme::AmberBg; dot = theme::Amber; text = theme::Amber;
    } else if (kind == "error") {
        bg = theme::CoralRedBg; dot = theme::CoralRed; text = theme::CoralRed;
    }

    float rad = theme::RectH(r) * 0.5f;
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, rad, rad);
    ctx->FillRoundedRectangle(rr, gpu.Solid(bg));

    float cy = (r.top + r.bottom) * 0.5f;
    if (kind == "playing") {
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 13.0f, cy), 6.0f, 6.0f),
                         gpu.Solid(D2D1::ColorF(dot.r, dot.g, dot.b, 0.25f)));
    }
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 13.0f, cy), 3.6f, 3.6f), gpu.Solid(dot));
    gpu.DrawTextEllipsis(label, gpu.Fonts().ui_bold.Get(),
                         D2D1::RectF(r.left + 23.0f, r.top, r.right - 10.0f, r.bottom),
                         text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawComboBox(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& field_rect,
                         const std::wstring& caption, const std::wstring& value_label,
                         bool hovered, bool open, bool enabled) {
    gpu.DrawTextEllipsis(caption, gpu.Fonts().ui_small.Get(),
                         D2D1::RectF(field_rect.left, field_rect.top, field_rect.right, field_rect.top + 20.0f),
                         enabled ? theme::TextSecondary : theme::TextDisabled);

    D2D1_RECT_F box = D2D1::RectF(field_rect.left, field_rect.top + 22.0f, field_rect.right, field_rect.bottom);
    D2D1_COLOR_F fill = !enabled ? theme::BgControlDis : (open ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl));
    D2D1_COLOR_F text = !enabled ? theme::TextDisabled : theme::TextPrimary;

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(box.left + 0.5f, box.top + 0.5f, box.right - 0.5f, box.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    if (open) {
        ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderFocus), 1.3f);
    } else if (hovered && enabled) {
        ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderControl), 0.9f);
    }

    gpu.DrawTextEllipsis(value_label, gpu.Fonts().ui_reg.Get(),
                         D2D1::RectF(box.left + 11.0f, box.top, box.right - 30.0f, box.bottom),
                         text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float cx = box.right - 16.0f;
    float cy = (box.top + box.bottom) * 0.5f;
    float dir = open ? -1.0f : 1.0f;
    auto* br = gpu.Solid(enabled ? theme::TextSecondary : theme::TextDisabled);
    ctx->DrawLine(D2D1::Point2F(cx - 4.2f, cy - 2.0f * dir), D2D1::Point2F(cx, cy + 2.2f * dir), br, 1.4f);
    ctx->DrawLine(D2D1::Point2F(cx, cy + 2.2f * dir), D2D1::Point2F(cx + 4.2f, cy - 2.0f * dir), br, 1.4f);
}

inline void DrawDropdownPopup(GpuContext& gpu, ID2D1DeviceContext* ctx, const DropdownPopup& pop) {
    if (!pop.open) return;
    D2D1_RECT_F sh = D2D1::RectF(pop.popup_rect.left + 1.0f, pop.popup_rect.top + 6.0f,
                                 pop.popup_rect.right + 3.0f, pop.popup_rect.bottom + 10.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(sh, 11.0f, 11.0f),
                              gpu.Solid(theme::IsLightMode() ? Rgba(0, 0, 0, 0.14f) : Rgba(0, 0, 0, 0.58f)));

    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(pop.popup_rect, 10.0f, 10.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderControl), 1.0f);

    D2D1_RECT_F clip = theme::PadRect(pop.popup_rect, 4.0f, 4.0f, 4.0f, 4.0f);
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
            ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 6.0f, 6.0f), gpu.Solid(theme::GoldDarkBg));
        } else if (hov) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 6.0f, 6.0f), gpu.Solid(theme::BgControlHov));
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

    if (has_scroll) {
        D2D1_RECT_F th = pop.ScrollbarThumbRect();
        D2D1_COLOR_F tc = pop.dragging_scrollbar ? theme::GoldBright
                        : (pop.hover_scrollbar ? theme::Gold : Rgba(140, 140, 150, 0.30f));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(th, 3.0f, 3.0f), gpu.Solid(tc));
    }
}

// Monochrome circular "i" info button
inline void DrawInfoButton(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           bool hovered, bool pressed = false) {
    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    float rad = std::min(theme::RectW(r), theme::RectH(r)) * 0.44f;
    D2D1_COLOR_F fg = pressed ? theme::GoldBright : (hovered ? theme::Gold : theme::TextMuted);
    if (hovered || pressed) {
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad + 1.5f, rad + 1.5f),
                         gpu.Solid(theme::GoldDarkBg));
    }
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(fg), 1.2f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - rad * 0.36f), rad * 0.13f, rad * 0.13f), gpu.Solid(fg));
    ctx->DrawLine(D2D1::Point2F(cx, cy - rad * 0.08f), D2D1::Point2F(cx, cy + rad * 0.46f), gpu.Solid(fg), 1.4f);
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
    lo.close_btn = D2D1::RectF(lo.card.right - 96.0f, lo.card.bottom - 46.0f, lo.card.right - 18.0f, lo.card.bottom - 14.0f);
    if (is_guide) {
        float tx0 = lo.card.left + 18.0f;
        float tx1 = lo.card.right - 18.0f;
        float gap = 4.0f;
        float tw = (tx1 - tx0 - gap * 3.0f) * 0.25f;
        float ty = lo.card.top + 52.0f;
        for (int i = 0; i < 4; ++i) {
            lo.tab_rects[i] = D2D1::RectF(tx0 + i * (tw + gap), ty, tx0 + i * (tw + gap) + tw, ty + 30.0f);
        }
        lo.body_clip = D2D1::RectF(lo.card.left + 18.0f, ty + 40.0f, lo.card.right - 18.0f, lo.close_btn.top - 12.0f);
    } else {
        lo.body_clip = D2D1::RectF(lo.card.left + 20.0f, lo.card.top + 54.0f, lo.card.right - 20.0f, lo.close_btn.top - 12.0f);
    }
    return lo;
}

inline void DrawInfoModal(GpuContext& gpu, ID2D1DeviceContext* ctx, float win_w, float win_h,
                          const ModalOverlayLayout& lo, const std::wstring& title, const std::wstring& body,
                          float scroll_y, float& out_max_scroll, bool hover_close, bool ja) {
    ctx->FillRectangle(D2D1::RectF(0, 0, win_w, win_h),
                       gpu.Solid(theme::IsLightMode() ? Rgba(0, 0, 0, 0.32f) : Rgba(0, 0, 0, 0.65f)));
    D2D1_ROUNDED_RECT crr = D2D1::RoundedRect(lo.card, 14.0f, 14.0f);
    ctx->FillRoundedRectangle(crr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(crr, gpu.Solid(theme::BorderControl), 1.0f);

    gpu.DrawTextEllipsis(title, gpu.Fonts().card_title.Get(),
                         D2D1::RectF(lo.card.left + 20.0f, lo.card.top + 14.0f, lo.card.right - 20.0f, lo.card.top + 42.0f),
                         theme::GoldBright);
    ctx->DrawLine(D2D1::Point2F(lo.card.left + 18.0f, lo.card.top + 46.0f),
                  D2D1::Point2F(lo.card.right - 18.0f, lo.card.top + 46.0f),
                  gpu.Solid(theme::BorderHairline), 1.0f);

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
        D2D1_RECT_F tr = D2D1::RectF(lo.body_clip.right - 5.0f, lo.body_clip.top, lo.body_clip.right, lo.body_clip.bottom);
        float th = std::max(28.0f, view_h * (view_h / std::max(view_h, content_h)));
        float ty = tr.top + (sy / out_max_scroll) * (view_h - th);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, ty, tr.right, ty + th), 2.5f, 2.5f),
                                  gpu.Solid(Rgba(140, 140, 150, 0.35f)));
    }

    DrawButton(gpu, ctx, lo.close_btn, ja ? L"閉じる" : L"Close", true, hover_close, false, true);
}

inline void DrawGuideModal(GpuContext& gpu, ID2D1DeviceContext* ctx, float win_w, float win_h,
                           const ModalOverlayLayout& lo, int active_tab, int hover_tab,
                           const std::vector<std::pair<std::wstring, std::wstring>>& items,
                           float scroll_y, float& out_max_scroll, bool hover_close, bool ja) {
    ctx->FillRectangle(D2D1::RectF(0, 0, win_w, win_h),
                       gpu.Solid(theme::IsLightMode() ? Rgba(0, 0, 0, 0.32f) : Rgba(0, 0, 0, 0.65f)));
    D2D1_ROUNDED_RECT crr = D2D1::RoundedRect(lo.card, 14.0f, 14.0f);
    ctx->FillRoundedRectangle(crr, gpu.Solid(theme::BgPopup));
    ctx->DrawRoundedRectangle(crr, gpu.Solid(theme::BorderControl), 1.0f);

    gpu.DrawTextEllipsis(ja ? L"Aurallis Core 使い方・リファレンスガイド" : L"Aurallis Core Usage & Reference Guide",
                         gpu.Fonts().card_title.Get(),
                         D2D1::RectF(lo.card.left + 20.0f, lo.card.top + 14.0f, lo.card.right - 20.0f, lo.card.top + 42.0f),
                         theme::GoldBright);

    D2D1_RECT_F seg_bg = D2D1::RectF(lo.tab_rects[0].left - 3.0f, lo.tab_rects[0].top - 3.0f,
                                     lo.tab_rects[3].right + 3.0f, lo.tab_rects[0].bottom + 3.0f);
    DrawSegmentedContainer(gpu, ctx, seg_bg, 9.0f);
    const std::wstring tab_labels[4] = {
        ja ? L"使い方ガイド" : L"Quick Guide",
        ja ? L"用語説明" : L"Glossary",
        ja ? L"フィルター説明" : L"Filters",
        ja ? L"モジュレーター説明" : L"Modulators"
    };
    for (int i = 0; i < 4; ++i) {
        DrawSegmentedItem(gpu, ctx, lo.tab_rects[i], tab_labels[i], active_tab == i, hover_tab == i, true, false);
    }

    float bw = std::max(140.0f, theme::RectW(lo.body_clip) - 14.0f);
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
                                                     gpu.Fonts().ui_bold.Get(), bw - 28.0f, 200.0f, mc.head.GetAddressOf()))) {
            DWRITE_TEXT_METRICS tm{}; mc.head->GetMetrics(&tm); mc.head_h = tm.height;
        }
        if (SUCCEEDED(gpu.DWrite()->CreateTextLayout(kv.second.c_str(), static_cast<UINT32>(kv.second.size()),
                                                     gpu.Fonts().ui_reg.Get(), bw - 28.0f, 2000.0f, mc.body.GetAddressOf()))) {
            DWRITE_TEXT_METRICS tm{}; mc.body->GetMetrics(&tm); mc.body_h = tm.height;
        }
        mc.card_h = 12.0f + mc.head_h + 6.0f + mc.body_h + 14.0f;
        total_h += mc.card_h + 10.0f;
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
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 10.0f, 10.0f), gpu.Solid(theme::BgSubCard));
            if (mc.head) ctx->DrawTextLayout(D2D1::Point2F(r.left + 14.0f, r.top + 12.0f), mc.head.Get(), gpu.Solid(theme::GoldBright));
            if (mc.body) ctx->DrawTextLayout(D2D1::Point2F(r.left + 14.0f, r.top + 12.0f + mc.head_h + 6.0f), mc.body.Get(), gpu.Solid(theme::TextPrimary));
        }
        y += mc.card_h + 10.0f;
    }
    ctx->PopAxisAlignedClip();

    if (out_max_scroll > 1.0f) {
        D2D1_RECT_F tr = D2D1::RectF(lo.body_clip.right - 5.0f, lo.body_clip.top, lo.body_clip.right, lo.body_clip.bottom);
        float th = std::max(28.0f, view_h * (view_h / std::max(view_h, total_h)));
        float ty = tr.top + (sy / out_max_scroll) * (view_h - th);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(tr.left, ty, tr.right, ty + th), 2.5f, 2.5f),
                                  gpu.Solid(Rgba(140, 140, 150, 0.35f)));
    }

    DrawButton(gpu, ctx, lo.close_btn, ja ? L"閉じる" : L"Close", true, hover_close, false, true);
}

// Crisp GPU vector icon for Player Transport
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
            draw_tri(D2D1::Point2F(cx - s * 0.50f, cy - s * 0.92f),
                     D2D1::Point2F(cx + s * 0.96f, cy),
                     D2D1::Point2F(cx - s * 0.50f, cy + s * 0.92f));
            break;
        case TransportIcon::Pause:
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.66f, cy - s * 0.85f, cx - s * 0.16f, cy + s * 0.85f), 1.3f, 1.3f), br);
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + s * 0.16f, cy - s * 0.85f, cx + s * 0.66f, cy + s * 0.85f), 1.3f, 1.3f), br);
            break;
        case TransportIcon::Stop:
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.72f, cy - s * 0.72f, cx + s * 0.72f, cy + s * 0.72f), 1.6f, 1.6f), br);
            break;
        case TransportIcon::Prev:
            ctx->FillRectangle(D2D1::RectF(cx - s * 0.92f, cy - s * 0.80f, cx - s * 0.58f, cy + s * 0.80f), br);
            draw_tri(D2D1::Point2F(cx + s * 0.85f, cy - s * 0.80f),
                     D2D1::Point2F(cx - s * 0.45f, cy),
                     D2D1::Point2F(cx + s * 0.85f, cy + s * 0.80f));
            break;
        case TransportIcon::Next:
            draw_tri(D2D1::Point2F(cx - s * 0.85f, cy - s * 0.80f),
                     D2D1::Point2F(cx + s * 0.45f, cy),
                     D2D1::Point2F(cx - s * 0.85f, cy + s * 0.80f));
            ctx->FillRectangle(D2D1::RectF(cx + s * 0.58f, cy - s * 0.80f, cx + s * 0.92f, cy + s * 0.80f), br);
            break;
        case TransportIcon::Shuffle: {
            float x0 = cx - s * 1.02f, x1 = cx + s * 1.02f;
            float y0 = cy - s * 0.54f, y1 = cy + s * 0.54f;
            ctx->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(cx - s * 0.34f, y0), br, 1.55f);
            ctx->DrawLine(D2D1::Point2F(cx - s * 0.34f, y0), D2D1::Point2F(cx + s * 0.34f, y1), br, 1.55f);
            ctx->DrawLine(D2D1::Point2F(cx + s * 0.34f, y1), D2D1::Point2F(x1, y1), br, 1.55f);
            ctx->DrawLine(D2D1::Point2F(x0, y1), D2D1::Point2F(cx - s * 0.34f, y1), br, 1.55f);
            ctx->DrawLine(D2D1::Point2F(cx - s * 0.34f, y1), D2D1::Point2F(cx + s * 0.34f, y0), br, 1.55f);
            ctx->DrawLine(D2D1::Point2F(cx + s * 0.34f, y0), D2D1::Point2F(x1, y0), br, 1.55f);
            draw_tri(D2D1::Point2F(x1 - s * 0.35f, y0 - s * 0.32f), D2D1::Point2F(x1 + s * 0.15f, y0), D2D1::Point2F(x1 - s * 0.35f, y0 + s * 0.32f));
            draw_tri(D2D1::Point2F(x1 - s * 0.35f, y1 - s * 0.32f), D2D1::Point2F(x1 + s * 0.15f, y1), D2D1::Point2F(x1 - s * 0.35f, y1 + s * 0.32f));
            break;
        }
        case TransportIcon::Repeat:
        case TransportIcon::RepeatOne: {
            float rx = s * 0.98f, ry = s * 0.55f;
            D2D1_RECT_F loop = D2D1::RectF(cx - rx, cy - ry, cx + rx, cy + ry);
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(loop, ry * 0.65f, ry * 0.65f), br, 1.5f);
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
    D2D1_COLOR_F fill = Rgba(0, 0, 0, 0);
    D2D1_COLOR_F fg = theme::TextPrimary;
    if (!enabled) {
        fg = theme::TextDisabled;
    } else if (primary) {
        fill = pressed ? theme::TextSecondary : (hovered ? theme::GoldBright : theme::TextPrimary);
        fg = theme::BgChassis;
    } else if (active_accent) {
        fill = hovered ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.22f) : theme::GoldDarkBg;
        fg = theme::GoldBright;
    } else {
        fill = pressed ? theme::BgControlAct : (hovered ? theme::BgControl : Rgba(0, 0, 0, 0));
        fg = hovered ? theme::TextPrimary : theme::TextSecondary;
    }

    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    if (primary) {
        float rad = std::min(theme::RectW(r), theme::RectH(r)) * 0.48f;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), gpu.Solid(fill));
    } else if (fill.a > 0.01f) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(fill));
    }

    float s = std::clamp(theme::RectH(r) * 0.22f, 5.5f, 8.8f);
    DrawTransportGlyph(gpu, ctx, cx, cy, s, icon, fg);
}

// Material Symbols Rounded Speaker Icon (volume_up / volume_off) with true curved soundwave arcs
inline void DrawSpeakerIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, float cx, float cy, float s, bool muted, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    auto ss_sp = MakeRoundStroke(ctx);
    ID2D1StrokeStyle* ss = ss_sp.Get();
    ComPtr<ID2D1Factory> fac;
    ctx->GetFactory(fac.GetAddressOf());
    if (fac) {
        ComPtr<ID2D1PathGeometry> geo;
        if (SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf()))) {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(D2D1::Point2F(cx - s * 0.88f, cy - s * 0.34f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(cx - s * 0.40f, cy - s * 0.34f));
                sink->AddLine(D2D1::Point2F(cx + s * 0.12f, cy - s * 0.80f));
                sink->AddLine(D2D1::Point2F(cx + s * 0.12f, cy + s * 0.80f));
                sink->AddLine(D2D1::Point2F(cx - s * 0.40f, cy + s * 0.34f));
                sink->AddLine(D2D1::Point2F(cx - s * 0.88f, cy + s * 0.34f));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                ctx->FillGeometry(geo.Get(), br);
            }
        }
    }
    if (muted) {
        ctx->DrawLine(D2D1::Point2F(cx + s * 0.40f, cy - s * 0.34f), D2D1::Point2F(cx + s * 0.96f, cy + s * 0.34f), br, 1.55f, ss);
        ctx->DrawLine(D2D1::Point2F(cx + s * 0.96f, cy - s * 0.34f), D2D1::Point2F(cx + s * 0.40f, cy + s * 0.34f), br, 1.55f, ss);
    } else if (fac) {
        auto draw_wave = [&](float rx, float ry, float sw) {
            ComPtr<ID2D1PathGeometry> wgeo;
            if (SUCCEEDED(fac->CreatePathGeometry(wgeo.GetAddressOf()))) {
                ComPtr<ID2D1GeometrySink> wsink;
                if (SUCCEEDED(wgeo->Open(wsink.GetAddressOf()))) {
                    wsink->BeginFigure(D2D1::Point2F(cx + rx * 0.65f, cy - ry), D2D1_FIGURE_BEGIN_HOLLOW);
                    wsink->AddArc(D2D1::ArcSegment(
                        D2D1::Point2F(cx + rx * 0.65f, cy + ry), D2D1::SizeF(rx, ry), 0.0f,
                        D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                    wsink->EndFigure(D2D1_FIGURE_END_OPEN);
                    wsink->Close();
                    ctx->DrawGeometry(wgeo.Get(), br, sw, ss);
                }
            }
        };
        draw_wave(s * 0.56f, s * 0.38f, 1.4f);
        draw_wave(s * 0.96f, s * 0.66f, 1.4f);
    }
}

// Material Symbols Rounded Sun / Moon Icon (light_mode / dark_mode) — clean without noisy stars
inline void DrawThemeGlyph(GpuContext& gpu, ID2D1DeviceContext* ctx, float cx, float cy, float r, bool is_light, const D2D1_COLOR_F& col) {
    auto* br = gpu.Solid(col);
    auto ss_sp = MakeRoundStroke(ctx);
    ID2D1StrokeStyle* ss = ss_sp.Get();
    if (!is_light) {
        // Dark mode active -> show clean Material Symbols `light_mode` sun (click to switch to Light)
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.44f, r * 0.44f), br, 1.45f, ss);
        for (int i = 0; i < 8; ++i) {
            float a = i * (kPi * 0.25f);
            ctx->DrawLine(
                D2D1::Point2F(cx + std::cos(a) * (r * 0.72f), cy + std::sin(a) * (r * 0.72f)),
                D2D1::Point2F(cx + std::cos(a) * (r * 0.98f), cy + std::sin(a) * (r * 0.98f)),
                br, 1.4f, ss);
        }
    } else {
        // Light mode active -> show clean Material Symbols `dark_mode` crescent moon (click to switch to Dark)
        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());
        if (fac) {
            ComPtr<ID2D1PathGeometry> geo;
            if (SUCCEEDED(fac->CreatePathGeometry(geo.GetAddressOf()))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(geo->Open(sink.GetAddressOf()))) {
                    float R = r * 0.86f;
                    float a0 = -82.0f * kPi / 180.0f;
                    float a1 =  28.0f * kPi / 180.0f;
                    D2D1_POINT_2F p0{ cx + std::cos(a0) * R, cy + std::sin(a0) * R };
                    D2D1_POINT_2F p1{ cx + std::cos(a1) * R, cy + std::sin(a1) * R };
                    sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                    sink->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(R, R), 0.0f,
                                                  D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                    sink->AddArc(D2D1::ArcSegment(p0, D2D1::SizeF(R * 0.78f, R * 0.78f), 0.0f,
                                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    ctx->DrawGeometry(geo.Get(), br, 1.5f, ss);
                }
            }
        }
    }
}

// Brand Emblem (Golden Audio Wave Square matching aurallis_ui_prototype.html)
inline void DrawBrandEmblem(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r) {
    ComPtr<ID2D1LinearGradientBrush> grad;
    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, Rgba(234, 208, 150) },
        { 1.0f, Rgba(158, 123, 52) }
    };
    ComPtr<ID2D1GradientStopCollection> coll;
    if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 2, coll.GetAddressOf()))) {
        ctx->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom)),
            coll.Get(), grad.GetAddressOf());
    }
    ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f),
                              grad ? static_cast<ID2D1Brush*>(grad.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(theme::Gold)));

    float cx = (r.left + r.right) * 0.5f;
    float cy = (r.top + r.bottom) * 0.5f;
    float s = theme::RectW(r) * 0.34f;
    auto* ink = gpu.Solid(Rgba(13, 13, 15));
    static constexpr float kBars[5] = { 0.34f, 0.72f, 1.0f, 0.72f, 0.34f };
    float step = s * 0.52f;
    float x0 = cx - step * 2.0f;
    for (int i = 0; i < 5; ++i) {
        float x = x0 + i * step;
        float hh = s * kBars[i];
        ctx->DrawLine(D2D1::Point2F(x, cy - hh), D2D1::Point2F(x, cy + hh), ink, 1.75f);
    }
}

// Machined Radial-Gradient Rotary Volume Dial (DESIGN.md Section 5.3)
inline void DrawRotaryVolumeDial(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F center, float radius,
                                 double volume_db, bool muted, bool hovered, bool dragging) {
    float norm = static_cast<float>(std::clamp((volume_db + 99.0) / 99.0, 0.0, 1.0));
    constexpr float start_deg = 135.0f;
    constexpr float sweep_deg = 270.0f;
    bool lm = theme::IsLightMode();

    float arc_r = radius - 3.5f;
    auto draw_arc = [&](float from_t, float to_t, const D2D1_COLOR_F& col, float stroke) {
        if (to_t <= from_t + 0.001f) return;
        int steps = std::max(10, static_cast<int>(std::ceil((to_t - from_t) * 68.0f)));
        D2D1_POINT_2F prev{};
        for (int i = 0; i <= steps; ++i) {
            float t = from_t + (to_t - from_t) * (static_cast<float>(i) / static_cast<float>(steps));
            float ang = (start_deg + sweep_deg * t) * kPi / 180.0f;
            D2D1_POINT_2F pt = D2D1::Point2F(center.x + std::cos(ang) * arc_r, center.y + std::sin(ang) * arc_r);
            if (i > 0) ctx->DrawLine(prev, pt, gpu.Solid(col), stroke);
            prev = pt;
        }
    };

    // Clean calibrated track + champagne gold value arc (zero noisy ticks)
    draw_arc(0.0f, 1.0f, theme::KnobTrack, 4.4f);
    D2D1_COLOR_F arc_col = muted ? theme::Amber : (dragging || hovered ? theme::GoldBright : theme::Gold);
    draw_arc(0.0f, norm, arc_col, 4.6f);

    // Subtle elevation shadow under dial cap
    float knob_r = radius - 12.0f;
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x, center.y + 4.0f), knob_r + 1.5f, knob_r + 1.5f),
                     gpu.Solid(lm ? Rgba(0, 0, 0, 0.12f) : Rgba(0, 0, 0, 0.50f)));

    // Radial machined metallic gradient cap (5-8% tonal depth)
    ComPtr<ID2D1RadialGradientBrush> cap_br;
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, lm ? Rgba(255, 255, 255) : (dragging ? Rgba(56, 56, 64) : (hovered ? Rgba(50, 50, 58) : Rgba(44, 44, 50))) },
            { 0.68f, lm ? Rgba(240, 240, 244) : Rgba(27, 27, 31) },
            { 1.00f, lm ? Rgba(226, 226, 232) : Rgba(20, 20, 23) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            D2D1_POINT_2F off{ -knob_r * 0.28f, -knob_r * 0.32f };
            ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(center, off, knob_r * 1.18f, knob_r * 1.18f),
                coll.Get(), cap_br.GetAddressOf());
        }
    }
    ctx->FillEllipse(D2D1::Ellipse(center, knob_r, knob_r),
                     cap_br ? static_cast<ID2D1Brush*>(cap_br.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(theme::KnobBody)));
    ctx->DrawEllipse(D2D1::Ellipse(center, knob_r, knob_r),
                     gpu.Solid(dragging ? theme::BorderFocus : (lm ? Rgba(0, 0, 0, 0.08f) : Rgba(255, 255, 255, 0.08f))), 1.0f);

    // Crisp indicator bar
    float val_ang = (start_deg + sweep_deg * norm) * kPi / 180.0f;
    D2D1_POINT_2F p0 = D2D1::Point2F(center.x + std::cos(val_ang) * (knob_r * 0.42f),
                                     center.y + std::sin(val_ang) * (knob_r * 0.42f));
    D2D1_POINT_2F p1 = D2D1::Point2F(center.x + std::cos(val_ang) * (knob_r * 0.84f),
                                     center.y + std::sin(val_ang) * (knob_r * 0.84f));
    ctx->DrawLine(p0, p1, gpu.Solid(muted ? theme::Amber : theme::GoldBright), 2.8f);
    ctx->FillEllipse(D2D1::Ellipse(p1, 1.6f, 1.6f), gpu.Solid(muted ? theme::Amber : theme::GoldBright));
}

// Recessed Dark Obsidian OLED 32-Band FFT Spectrum + L/R Semantic VU Meters
inline void DrawSpectrumOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const SpectrumState& spec, const std::string& state_kind, bool compact = false, int max_khz = 20) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 12.0f, 12.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgOled));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(255, 255, 255, 0.055f)), 0.9f);

    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 80.0f || h < 50.0f) return;

    const bool wide50 = (max_khz >= 50);
    float pad = compact ? 10.0f : 14.0f;
    float header_h = compact ? 18.0f : 22.0f;
    std::wstring hdr_lbl = wide50
        ? (compact ? L"32-BAND · 50kHz" : L"SPECTRUM · 32-BAND FFT · 50kHz")
        : (compact ? L"32-BAND FFT" : L"SPECTRUM · 32-BAND FFT");
    gpu.DrawTextEllipsis(hdr_lbl, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + pad, r.top + 6.0f, r.right - 144.0f, r.top + header_h + 2.0f),
                         theme::TextOnOledMuted);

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
    D2D1_COLOR_F lr_col = (hot_l || hot_r) ? theme::CoralRed
                        : (state_kind == "playing" ? theme::TextOnOledPrimary : theme::TextOnOledMuted);
    gpu.DrawTextEllipsis(lr_str, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.right - 196.0f, r.top + 6.0f, r.right - pad, r.top + header_h + 2.0f),
                         lr_col, DWRITE_TEXT_ALIGNMENT_TRAILING);

    float vu_w = compact ? 30.0f : 38.0f;
    float axis_h = compact ? 13.0f : 16.0f;
    float plot_l = r.left + pad;
    float plot_t = r.top + header_h + 8.0f;
    float plot_r = r.right - pad - vu_w - 10.0f;
    float plot_b = r.bottom - axis_h - 6.0f;
    float plot_w = std::max(20.0f, plot_r - plot_l);
    float plot_h = std::max(20.0f, plot_b - plot_t);

    // Restrained horizontal hairline grid
    for (int g = 0; g <= 4; ++g) {
        float gy = plot_t + plot_h * (static_cast<float>(g) / 4.0f);
        ctx->DrawLine(D2D1::Point2F(plot_l, gy), D2D1::Point2F(plot_r, gy),
                      gpu.Solid(Rgba(255, 255, 255, g == 4 ? 0.09f : 0.045f)), 0.75f);
    }

    // Smooth champagne-gold vertical gradient brush for all 32 spectrum bars
    ComPtr<ID2D1LinearGradientBrush> bar_grad;
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, Rgba(245, 228, 184) },
            { 0.35f, Rgba(214, 180, 108) },
            { 1.00f, Rgba(138, 109, 50) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(plot_l, plot_t), D2D1::Point2F(plot_l, plot_b)),
                coll.Get(), bar_grad.GetAddressOf());
        }
    }
    ID2D1Brush* fill_br = bar_grad ? static_cast<ID2D1Brush*>(bar_grad.Get())
                                   : static_cast<ID2D1Brush*>(gpu.Solid(theme::GoldOnOled));

    const auto& bands = spec.Bands();
    const auto& peaks = spec.Peaks();
    float step = plot_w / 32.0f;
    float bar_w = std::max(2.5f, step - 2.6f);

    for (int i = 0; i < 32; ++i) {
        float bx = plot_l + i * step + (step - bar_w) * 0.5f;
        float val = std::clamp(bands[static_cast<size_t>(i)], 0.0f, 1.0f);
        float pk = std::clamp(peaks[static_cast<size_t>(i)], 0.0f, 1.0f);
        float bh = std::max(2.0f, val * plot_h);
        float by = plot_b - bh;

        if (val > 0.01f) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bar_w, plot_b), 2.0f, 2.0f), fill_br);
        } else {
            ctx->FillRectangle(D2D1::RectF(bx, plot_b - 1.5f, bx + bar_w, plot_b),
                               gpu.Solid(Rgba(214, 180, 108, 0.28f)));
        }

        if (pk > 0.02f) {
            float py = plot_b - std::max(3.0f, pk * plot_h);
            ctx->FillRectangle(D2D1::RectF(bx, py - 1.8f, bx + bar_w, py),
                               gpu.Solid(Rgba(245, 245, 247, 0.76f)));
        }
    }

    auto freq_to_norm = [&](double hz) -> float {
        if (wide50) {
            constexpr double split_frac = 21.0 / 32.0; // Left 2/3: 24 Hz..20 kHz, Right 1/3: 20 kHz..50 kHz
            if (hz <= 20000.0) {
                return static_cast<float>(split_frac * std::log(hz / 24.0) / std::log(20000.0 / 24.0));
            }
            return static_cast<float>(split_frac + (1.0 - split_frac) * std::log(hz / 20000.0) / std::log(50000.0 / 20000.0));
        }
        return static_cast<float>(std::log(hz / 24.0) / std::log(20000.0 / 24.0));
    };

    auto draw_freq_ticks = [&](std::initializer_list<std::pair<double, const wchar_t*>> ticks) {
        for (auto [hz, lbl] : ticks) {
            float fx = std::clamp(freq_to_norm(hz), 0.025f, 0.975f);
            float lx = plot_l + fx * plot_w - 16.0f;
            gpu.DrawTextEllipsis(lbl, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(lx, plot_b + 2.0f, lx + 32.0f, r.bottom - 2.0f),
                                 theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    };
    if (wide50) {
        if (plot_w >= 340.0f) {
            draw_freq_ticks({ { 31.0, L"31" }, { 125.0, L"125" }, { 500.0, L"500" },
                              { 2000.0, L"2k" }, { 8000.0, L"8k" }, { 20000.0, L"20k" },
                              { 30000.0, L"30k" }, { 50000.0, L"50k" } });
        } else {
            draw_freq_ticks({ { 31.0, L"31" }, { 250.0, L"250" }, { 2000.0, L"2k" },
                              { 20000.0, L"20k" }, { 35000.0, L"35k" }, { 50000.0, L"50k" } });
        }
    } else {
        draw_freq_ticks({ { 31.0, L"31" }, { 125.0, L"125" }, { 500.0, L"500" },
                          { 2000.0, L"2k" }, { 8000.0, L"8k" }, { 20000.0, L"20k" } });
    }

    // Semantic Stereo L / R VU bars (Emerald safe -> Amber warn -> CoralRed clip)
    ComPtr<ID2D1LinearGradientBrush> vu_grad;
    {
        D2D1_GRADIENT_STOP stops[4] = {
            { 0.00f, Rgba(240, 82, 82) },
            { 0.12f, Rgba(245, 158, 11) },
            { 0.28f, Rgba(52, 211, 153) },
            { 1.00f, Rgba(16, 185, 129) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 4, coll.GetAddressOf()))) {
            ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, plot_t), D2D1::Point2F(0, plot_b)),
                coll.Get(), vu_grad.GetAddressOf());
        }
    }
    ID2D1Brush* vubr = vu_grad ? static_cast<ID2D1Brush*>(vu_grad.Get())
                               : static_cast<ID2D1Brush*>(gpu.Solid(theme::Emerald));

    float vu_x0 = plot_r + 12.0f;
    float bar_gap = 5.0f;
    float single_w = std::max(7.0f, (vu_w - bar_gap) * 0.5f);
    auto draw_vu = [&](float x, float val, float pk, bool is_hot, const wchar_t* ch) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, plot_t, x + single_w, plot_b), 2.5f, 2.5f),
                                  gpu.Solid(Rgba(255, 255, 255, 0.07f)));
        float mh = std::clamp(val, 0.0f, 1.0f) * plot_h;
        if (mh > 1.5f) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, plot_b - mh, x + single_w, plot_b), 2.5f, 2.5f), vubr);
        }
        if (pk > 0.02f) {
            float py = plot_b - std::clamp(pk, 0.0f, 1.0f) * plot_h;
            ctx->FillRectangle(D2D1::RectF(x, py - 1.8f, x + single_w, py),
                               gpu.Solid(is_hot ? theme::CoralRed : Rgba(245, 245, 247, 0.85f)));
        }
        gpu.DrawTextEllipsis(ch, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(x - 2.0f, plot_b + 2.0f, x + single_w + 2.0f, r.bottom - 2.0f),
                             is_hot ? theme::CoralRed : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    draw_vu(vu_x0, spec.VuL(), spec.PeakL(), hot_l, L"L");
    draw_vu(vu_x0 + single_w + bar_gap, spec.VuR(), spec.PeakR(), hot_r, L"R");
}

// =========================================================================
// Precision Twin Analog VU Meter (Design A: Obsidian Dark / Warm Ivory Dial)
// =========================================================================
inline float VuDbToScaleNorm(float db) {
    if (db <= -120.0f) return 0.0f;
    float lin = std::pow(10.0f, db / 20.0f);
    return std::clamp(std::pow(lin / 1.4125375f, 0.52f), 0.0f, 1.0f);
}

inline void DrawSingleAnalogVuMeter(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                    const wchar_t* ch_label, float vu_pos, float hold_pos, float clip_glow, bool warm_dial) {
    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 60.0f || h < 50.0f) return;

    D2D1_ROUNDED_RECT outer_rr = D2D1::RoundedRect(
        D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 9.0f, 9.0f);

    // Dial face radial gradient (Obsidian Dark vs Warm Champagne Ivory)
    ComPtr<ID2D1RadialGradientBrush> face_grad;
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.00f, warm_dial ? Rgba(255, 244, 220) : Rgba(27, 25, 22) },
            { 0.55f, warm_dial ? Rgba(239, 224, 190) : Rgba(17, 17, 20) },
            { 1.00f, warm_dial ? Rgba(206, 188, 148) : Rgba(8, 8, 10) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 3, coll.GetAddressOf()))) {
            ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(
                    D2D1::Point2F(r.left + w * 0.5f, r.top + h * (warm_dial ? 0.92f : 1.05f)),
                    D2D1::Point2F(0, 0), std::max(w, h) * 0.85f, std::max(w, h) * 0.85f),
                coll.Get(), face_grad.GetAddressOf());
        }
    }
    ctx->FillRoundedRectangle(outer_rr, face_grad ? static_cast<ID2D1Brush*>(face_grad.Get())
                                                  : static_cast<ID2D1Brush*>(gpu.Solid(warm_dial ? Rgba(239, 224, 190) : Rgba(14, 14, 17))));

    // Clip all interior details to the rounded dial window
    ComPtr<ID2D1Factory> fac;
    ctx->GetFactory(fac.GetAddressOf());
    ComPtr<ID2D1RoundedRectangleGeometry> clip_geo;
    bool pushed_layer = false;
    if (fac && SUCCEEDED(fac->CreateRoundedRectangleGeometry(
            D2D1::RoundedRect(D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f), 8.5f, 8.5f),
            clip_geo.GetAddressOf()))) {
        ctx->PushLayer(D2D1::LayerParameters(r, clip_geo.Get()), nullptr);
        pushed_layer = true;
    } else {
        ctx->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }

    // Subtle warm top instrument lamp glow in Obsidian Dark mode
    if (!warm_dial) {
        ComPtr<ID2D1RadialGradientBrush> lamp;
        D2D1_GRADIENT_STOP ls[2] = {
            { 0.0f, Rgba(214, 180, 108, 0.12f) },
            { 1.0f, Rgba(214, 180, 108, 0.00f) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(ls, 2, coll.GetAddressOf()))) {
            ctx->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(r.left + w * 0.5f, r.top),
                                                    D2D1::Point2F(0, 0), w * 0.72f, h * 0.78f),
                coll.Get(), lamp.GetAddressOf());
        }
        if (lamp) ctx->FillRectangle(r, lamp.Get());
    }

    // Pivot sits below dial bottom so the arc sweeps gracefully across the window
    float cx = r.left + w * 0.5f;
    float radius = std::min(w * 0.55f, h * 1.14f);
    float cy = r.top + h * 0.94f + radius * 0.38f;
    float a_start = -kPi * 0.5f - 0.66f;
    float a_end   = -kPi * 0.5f + 0.66f;
    float a_zero  = a_start + (a_end - a_start) * VuDbToScaleNorm(0.0f);

    D2D1_COLOR_F ink_main   = warm_dial ? Rgba(38, 32, 24) : Rgba(232, 228, 220);
    D2D1_COLOR_F ink_muted  = warm_dial ? Rgba(46, 38, 28, 0.62f) : Rgba(182, 178, 170, 0.56f);
    D2D1_COLOR_F red_zone   = warm_dial ? Rgba(201, 56, 56) : Rgba(240, 82, 82);
    D2D1_COLOR_F gold_acc   = warm_dial ? Rgba(152, 114, 40) : Rgba(214, 180, 108);

    auto draw_arc = [&](float rad, float a0, float a1, const D2D1_COLOR_F& col, float stroke_w) {
        if (!fac || a1 <= a0 + 0.002f) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(fac->CreatePathGeometry(geo.GetAddressOf()))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(sink.GetAddressOf()))) return;
        D2D1_POINT_2F p0 = D2D1::Point2F(cx + std::cos(a0) * rad, cy + std::sin(a0) * rad);
        D2D1_POINT_2F p1 = D2D1::Point2F(cx + std::cos(a1) * rad, cy + std::sin(a1) * rad);
        sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(rad, rad), 0.0f,
                                      D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        ctx->DrawGeometry(geo.Get(), gpu.Solid(col), stroke_w);
    };

    // Main scale arc (-20..0) + Red zone (0..+3) + Fine inner hairline arc
    draw_arc(radius, a_start, a_zero, warm_dial ? Rgba(40, 32, 22, 0.48f) : Rgba(232, 228, 220, 0.36f), 1.3f);
    draw_arc(radius, a_zero, a_end, red_zone, 2.6f);
    draw_arc(radius - std::max(3.5f, h * 0.044f), a_start, a_zero,
             warm_dial ? Rgba(40, 32, 22, 0.18f) : Rgba(214, 180, 108, 0.20f), 0.8f);

    // Graduated ticks & numeric labels
    struct VuMark { float db; const wchar_t* lbl; bool major; };
    static constexpr VuMark kMarks[] = {
        { -20.0f, L"20", true }, { -10.0f, L"10", true }, { -7.0f, L"7", true },
        { -5.0f,  L"5",  true }, { -3.0f,  L"3",  true }, { -2.0f, L"",  false },
        { -1.0f,  L"",   false }, { 0.0f,  L"0",  true }, { 1.0f,  L"",  false },
        { 2.0f,   L"",   false }, { 3.0f,  L"+3", true }
    };
    D2D1_MATRIX_3X2_F saved_xf{};
    ctx->GetTransform(&saved_xf);
    float lbl_scale = std::clamp(h / 118.0f, 0.72f, 0.96f);

    for (const auto& m : kMarks) {
        float a = a_start + (a_end - a_start) * VuDbToScaleNorm(m.db);
        bool is_red = (m.db > 0.0f);
        float tlen = m.major ? std::max(5.5f, h * 0.072f) : std::max(3.2f, h * 0.042f);
        float r0 = radius - 0.8f;
        float r1 = radius + tlen;
        D2D1_COLOR_F tcol = is_red ? red_zone : (std::fabs(m.db) < 0.1f ? gold_acc : ink_main);
        ctx->DrawLine(D2D1::Point2F(cx + std::cos(a) * r0, cy + std::sin(a) * r0),
                      D2D1::Point2F(cx + std::cos(a) * r1, cy + std::sin(a) * r1),
                      gpu.Solid(tcol), m.major ? 1.3f : 0.85f);

        if (m.lbl[0] != L'\0' && (w >= 145.0f || std::fabs(m.db + 5.0f) > 0.2f)) {
            float rt = radius + tlen + std::max(6.8f, h * 0.082f);
            float lx = cx + std::cos(a) * rt;
            float ly = cy + std::sin(a) * rt;
            D2D1_COLOR_F lcol = is_red ? red_zone : (std::fabs(m.db) < 0.1f ? gold_acc : ink_muted);
            ctx->SetTransform(D2D1::Matrix3x2F::Scale(lbl_scale, lbl_scale, D2D1::Point2F(lx, ly)) * saved_xf);
            gpu.DrawTextEllipsis(m.lbl, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(lx - 14.0f, ly - 7.0f, lx + 14.0f, ly + 7.0f),
                                 lcol, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ctx->SetTransform(saved_xf);
        }
    }

    // Center VU stamp & top-left channel label
    gpu.DrawTextEllipsis(L"VU", gpu.Fonts().card_title.Get(),
                         D2D1::RectF(cx - 26.0f, r.top + h * 0.56f, cx + 26.0f, r.top + h * 0.78f),
                         warm_dial ? Rgba(38, 32, 24, 0.68f) : Rgba(214, 180, 108, 0.62f),
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    gpu.DrawTextEllipsis(ch_label, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + 8.0f, r.top + 5.0f, r.left + 58.0f, r.top + 19.0f),
                         ink_muted);

    // Top-right Peak LED indicator
    D2D1_POINT_2F led_c = D2D1::Point2F(r.right - 12.0f, r.top + 11.5f);
    if (clip_glow > 0.04f) {
        ctx->FillEllipse(D2D1::Ellipse(led_c, 6.0f, 6.0f),
                         gpu.Solid(Rgba(240, 82, 82, 0.28f * clip_glow)));
        ctx->FillEllipse(D2D1::Ellipse(led_c, 2.9f, 2.9f),
                         gpu.Solid(Rgba(240, 82, 82, 0.45f + 0.55f * clip_glow)));
    } else {
        ctx->FillEllipse(D2D1::Ellipse(led_c, 2.7f, 2.7f),
                         gpu.Solid(warm_dial ? Rgba(40, 32, 22, 0.16f) : Rgba(255, 255, 255, 0.13f)));
    }

    // Subtle Peak-Hold marker dot on inner arc
    const float zero_pos = VuDbToScaleNorm(0.0f);
    if (hold_pos > 0.04f) {
        float ah = a_start + (a_end - a_start) * std::clamp(hold_pos, 0.0f, 1.0f);
        float hr = radius - 3.6f;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + std::cos(ah) * hr, cy + std::sin(ah) * hr), 2.0f, 2.0f),
                         gpu.Solid(hold_pos > zero_pos ? red_zone : gold_acc));
    }

    // Damped Precision Needle + Soft Cast Shadow (smooth continuous angle 0.0 .. 1.0)
    float clamped_pos = std::clamp(vu_pos, 0.0f, 1.0f);
    float ang = a_start + (a_end - a_start) * clamped_pos;
    float tip_r = radius + std::max(4.5f, h * 0.052f);
    float base_r = radius * 0.42f;
    D2D1_POINT_2F nb = D2D1::Point2F(cx + std::cos(ang) * base_r, cy + std::sin(ang) * base_r);
    D2D1_POINT_2F nt = D2D1::Point2F(cx + std::cos(ang) * tip_r,  cy + std::sin(ang) * tip_r);
    auto round_ss = MakeRoundStroke(ctx);

    ctx->DrawLine(D2D1::Point2F(nb.x + 1.8f, nb.y + 2.2f), D2D1::Point2F(nt.x + 1.8f, nt.y + 2.2f),
                  gpu.Solid(Rgba(0, 0, 0, 0.28f)), 2.0f, round_ss.Get());
    D2D1_COLOR_F ncol = warm_dial ? Rgba(30, 26, 22) : (clamped_pos > zero_pos + 0.015f ? Rgba(248, 113, 113) : Rgba(243, 220, 155));
    ctx->DrawLine(nb, nt, gpu.Solid(ncol), 1.65f, round_ss.Get());

    // Lower pivot shroud cap
    float cap_r = std::max(15.0f, h * 0.20f);
    D2D1_POINT_2F cap_c = D2D1::Point2F(cx, r.bottom + 8.0f);
    ctx->FillEllipse(D2D1::Ellipse(cap_c, cap_r, cap_r), gpu.Solid(warm_dial ? Rgba(34, 30, 26) : Rgba(25, 25, 30)));
    ctx->DrawEllipse(D2D1::Ellipse(cap_c, cap_r, cap_r), gpu.Solid(Rgba(214, 180, 108, 0.24f)), 0.9f);

    // Top-edge glass reflection sheen
    ComPtr<ID2D1LinearGradientBrush> glass;
    {
        D2D1_GRADIENT_STOP gs[2] = {
            { 0.0f, Rgba(255, 255, 255, warm_dial ? 0.26f : 0.055f) },
            { 1.0f, Rgba(255, 255, 255, 0.0f) }
        };
        ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(ctx->CreateGradientStopCollection(gs, 2, coll.GetAddressOf()))) {
            ctx->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.left, r.top + h * 0.36f)),
                coll.Get(), glass.GetAddressOf());
        }
    }
    if (glass) ctx->FillRectangle(D2D1::RectF(r.left, r.top, r.right, r.top + h * 0.36f), glass.Get());

    if (pushed_layer) ctx->PopLayer();
    else ctx->PopAxisAlignedClip();

    // Crisp outer dial bezel hairline
    ctx->DrawRoundedRectangle(outer_rr,
                              gpu.Solid(warm_dial ? Rgba(90, 68, 36, 0.36f) : Rgba(255, 255, 255, 0.075f)), 1.0f);
}

inline void DrawAnalogVuMeterPair(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                  const SpectrumState& spec, bool warm_dial) {
    D2D1_ROUNDED_RECT dock_rr = D2D1::RoundedRect(
        D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 12.0f, 12.0f);
    bool light_housing = theme::IsLightMode() && warm_dial;
    ctx->FillRoundedRectangle(dock_rr, gpu.Solid(light_housing ? Rgba(238, 243, 250, 0.84f) : theme::BgOled));
    ctx->DrawRoundedRectangle(dock_rr, gpu.Solid(light_housing ? Rgba(20, 32, 52, 0.11f) : Rgba(255, 255, 255, 0.06f)), 0.9f);

    float pad = 7.0f;
    float gap = 8.0f;
    float avail_w = theme::RectW(r) - pad * 2.0f - gap;
    if (avail_w < 120.0f || theme::RectH(r) < 60.0f) return;
    float mw = avail_w * 0.5f;
    D2D1_RECT_F lr = D2D1::RectF(r.left + pad, r.top + pad, r.left + pad + mw, r.bottom - pad);
    D2D1_RECT_F rr = D2D1::RectF(lr.right + gap, r.top + pad, r.right - pad, r.bottom - pad);
    DrawSingleAnalogVuMeter(gpu, ctx, lr, L"LEFT",  spec.AnalogVuPosL(), spec.AnalogVuHoldPosL(), spec.AnalogVuClipGlowL(), warm_dial);
    DrawSingleAnalogVuMeter(gpu, ctx, rr, L"RIGHT", spec.AnalogVuPosR(), spec.AnalogVuHoldPosR(), spec.AnalogVuClipGlowR(), warm_dial);
}

inline void DrawSeekBar(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                        double pos_sec, double dur_sec, bool hovered, bool dragging) {
    float cy = (r.top + r.bottom) * 0.5f;
    float track_h = (hovered || dragging) ? 5.0f : 4.0f;
    D2D1_RECT_F track = D2D1::RectF(r.left, cy - track_h * 0.5f, r.right, cy + track_h * 0.5f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(track, track_h * 0.5f, track_h * 0.5f), gpu.Solid(theme::KnobTrack));

    double frac = (dur_sec > 0.05) ? std::clamp(pos_sec / dur_sec, 0.0, 1.0) : 0.0;
    float fill_x = r.left + static_cast<float>(frac) * theme::RectW(r);
    if (fill_x > r.left + 1.0f) {
        D2D1_RECT_F filled = D2D1::RectF(r.left, track.top, fill_x, track.bottom);
        D2D1_COLOR_F fc = (hovered || dragging) ? theme::GoldBright : theme::TextPrimary;
        ctx->FillRoundedRectangle(D2D1::RoundedRect(filled, track_h * 0.5f, track_h * 0.5f), gpu.Solid(fc));
    }
    if (dur_sec > 0.05 && (hovered || dragging)) {
        float tr = dragging ? 6.0f : 5.5f;
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fill_x, cy), tr, tr), gpu.Solid(theme::GoldBright));
    }
}

inline void DrawPillToggle(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                           const std::wstring& label, bool on, bool hovered, bool enabled,
                           const D2D1_COLOR_F& active_col, bool show_dot = true) {
    // Enforce single-accent restraint: active pills use Champagne Gold tint unless semantic/explicit
    D2D1_COLOR_F fill = !enabled ? theme::BgControlDis
                      : on ? D2D1::ColorF(active_col.r, active_col.g, active_col.b, theme::IsLightMode() ? 0.14f : 0.15f)
                      : (hovered ? theme::BgControlHov : theme::BgSubCard);
    D2D1_COLOR_F border = !enabled ? Rgba(0, 0, 0, 0)
                        : on ? D2D1::ColorF(active_col.r, active_col.g, active_col.b, 0.45f)
                        : (hovered ? theme::BorderControl : Rgba(0, 0, 0, 0));
    D2D1_COLOR_F fg = !enabled ? theme::TextDisabled
                    : on ? (theme::IsLightMode() ? theme::GoldBright : theme::GoldBright)
                    : (hovered ? theme::TextPrimary : theme::TextSecondary);
    if (on && enabled && (active_col.r < 0.7f || active_col.g < 0.5f)) {
        fg = active_col;
    }

    float rad = std::min(theme::RectH(r) * 0.48f, 12.0f);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), rad, rad);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    if (border.a > 0.01f) {
        ctx->DrawRoundedRectangle(rr, gpu.Solid(border), 0.95f);
    }

    float tx = r.left + 6.0f;
    if (show_dot) {
        float cy = (r.top + r.bottom) * 0.5f;
        float dx = r.left + 10.0f;
        D2D1_COLOR_F dot = !enabled ? theme::TextDisabled : (on ? active_col : theme::TextMuted);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, cy), 2.5f, 2.5f), gpu.Solid(dot));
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
    bool highlight_accent = false; // true = Champagne Gold arc (DESIGN.md single-accent rule)
    double sweet_min = -1.0;    // 0..1 if >= 0
    double sweet_max = -1.0;
    D2D1_COLOR_F accent = theme::Gold;
    std::wstring value_text;
    std::wstring title_text;
    std::wstring sub_text;
};

// Single-Accent Monochrome Precision Rotary Knob (DESIGN.md Section 2.2 & 5.3)
inline void DrawMiniRotaryKnob(GpuContext& gpu, ID2D1DeviceContext* ctx, const MiniKnobSpec& k) {
    constexpr float start_deg = 135.0f;
    constexpr float sweep_deg = 270.0f;
    bool lm = theme::IsLightMode();
    float outer_r = k.radius;
    float ksc = std::clamp(outer_r / 20.0f, 0.85f, 1.85f);
    float arc_r = outer_r - 2.4f * ksc;
    float knob_r = std::max(7.0f, arc_r - 4.2f * ksc);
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

    // Subtle sweet-spot marker for Organic Engine (restrained neutral-gold instead of bright neon)
    if (k.sweet_min >= 0.0 && k.sweet_max > k.sweet_min) {
        D2D1_COLOR_F sc = (k.active && k.enabled) ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.32f)
                                                  : Rgba(120, 120, 130, 0.16f);
        draw_arc(static_cast<float>(k.sweet_min), static_cast<float>(k.sweet_max), outer_r + 1.0f * ksc, sc, 1.3f * ksc);
    }

    // Track arc
    draw_arc(0.0f, 1.0f, arc_r, theme::KnobTrack, 2.5f * ksc);

    // Single-Accent Rule: Neutral white/graphite arc normally; Champagne Gold when hovered, dragged, or highlight_accent
    bool is_gold = k.enabled && (k.dragging || k.hovered || (k.active && k.highlight_accent));
    D2D1_COLOR_F acol = (!k.enabled || !k.active)
                      ? (lm ? Rgba(176, 176, 184, 0.48f) : Rgba(100, 100, 110, 0.36f))
                      : (is_gold ? ((k.dragging || k.hovered) ? theme::GoldBright : theme::Gold)
                                 : theme::KnobArcNeutral);
    float a0 = k.bipolar ? 0.5f : 0.0f;
    draw_arc(a0, norm, arc_r, acol, 2.6f * ksc);

    // Machined cap with subtle radial gradient
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(k.center.x, k.center.y + 1.2f * ksc), knob_r + 0.6f, knob_r + 0.6f),
                     gpu.Solid(lm ? Rgba(0, 0, 0, 0.09f) : Rgba(0, 0, 0, 0.38f)));
    D2D1_COLOR_F body = !k.enabled ? theme::BgControlDis
                      : (k.dragging ? theme::KnobBodyDrag : (k.hovered ? theme::KnobBodyHov : theme::BgSubCard));
    ctx->FillEllipse(D2D1::Ellipse(k.center, knob_r, knob_r), gpu.Solid(body));
    if ((k.dragging || k.hovered) && k.enabled) {
        ctx->DrawEllipse(D2D1::Ellipse(k.center, knob_r, knob_r), gpu.Solid(theme::BorderFocus), 1.0f);
    }

    // Pointer line
    float pa = (start_deg + sweep_deg * norm) * kPi / 180.0f;
    D2D1_POINT_2F p0{ k.center.x + std::cos(pa) * (knob_r * 0.25f), k.center.y + std::sin(pa) * (knob_r * 0.25f) };
    D2D1_POINT_2F p1{ k.center.x + std::cos(pa) * (knob_r * 0.82f), k.center.y + std::sin(pa) * (knob_r * 0.82f) };
    D2D1_COLOR_F ptr_c = (!k.enabled || !k.active) ? theme::TextMuted
                       : (is_gold ? theme::GoldBright : theme::TextPrimary);
    ctx->DrawLine(p0, p1, gpu.Solid(ptr_c), 1.85f * ksc);

    // Value / Title / Subtitle below knob
    bool big = (outer_r >= 25.0f);
    float line_h = big ? 16.0f : 13.0f;
    float y = k.center.y + outer_r * 0.82f + 2.0f;
    float tw = std::max(64.0f, outer_r * 3.0f);
    if (!k.value_text.empty()) {
        D2D1_COLOR_F vc = (!k.enabled || !k.active) ? theme::TextMuted
                        : (is_gold ? theme::GoldBright : theme::TextPrimary);
        gpu.DrawTextEllipsis(k.value_text, big ? gpu.Fonts().mono_reg.Get() : gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(k.center.x - tw * 0.5f, y, k.center.x + tw * 0.5f, y + line_h),
                             vc, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += line_h;
    }
    if (!k.title_text.empty()) {
        gpu.DrawTextEllipsis(k.title_text, big ? gpu.Fonts().ui_small.Get() : gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(k.center.x - tw * 0.5f, y, k.center.x + tw * 0.5f, y + line_h),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += line_h - 1.0f;
    }
    if (!k.sub_text.empty()) {
        gpu.DrawTextEllipsis(k.sub_text, gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(k.center.x - tw * 0.55f, y, k.center.x + tw * 0.55f, y + 14.0f),
                             theme::TextMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}

// Fluent 2 + Material Symbols Left Sidebar Navigation Item (with crisp left active pill & disabled state)
inline void DrawSidebarNavItem(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                               const std::wstring& label, NavIcon icon, bool active, bool hovered, bool enabled = true) {
    if (enabled && active) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::GoldDarkBg));
        // Fluent 2 left active indicator pill (3px wide)
        ctx->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(r.left, r.top + 8.0f, r.left + 3.0f, r.bottom - 8.0f), 1.5f, 1.5f),
            gpu.Solid(theme::Gold));
    } else if (enabled && hovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::BgSubCard));
    }

    D2D1_COLOR_F fg = !enabled ? theme::TextDisabled
                    : (active ? theme::TextPrimary : (hovered ? theme::TextPrimary : theme::TextSecondary));
    D2D1_COLOR_F ic_col = !enabled ? theme::TextDisabled : (active ? theme::GoldBright : fg);
    float cy = (r.top + r.bottom) * 0.5f;
    float ix = r.left + 20.0f;

    MsIcon ms = MsIcon::Settings;
    if (icon == NavIcon::NowPlaying)    ms = MsIcon::PlayCircle;
    else if (icon == NavIcon::Player)   ms = MsIcon::LibraryMusic;
    else if (icon == NavIcon::Home)     ms = MsIcon::Equalizer;
    else if (icon == NavIcon::Waveform) ms = MsIcon::Tune;
    DrawMsIcon(gpu, ctx, ix, cy, 18.0f, ms, ic_col, active && enabled);

    gpu.DrawTextEllipsis(label, (active && enabled) ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                         D2D1::RectF(r.left + 37.0f, r.top, r.right - 10.0f, r.bottom),
                         fg, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

// Fluent 2 Horizontal Settings Row: Left label+caption, Right compact dropdown box
inline void DrawSettingComboRow(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& row_r,
                                const D2D1_RECT_F& combo_r, const std::wstring& title, const std::wstring& desc,
                                const std::wstring& value_label, bool hovered, bool open, bool enabled, bool draw_divider) {
    if (hovered && enabled) {
        ctx->FillRectangle(row_r, gpu.Solid(theme::IsLightMode() ? Rgba(52, 114, 206, 0.055f) : Rgba(255, 255, 255, 0.03f)));
    }
    float tx0 = row_r.left + 18.0f;
    float tx1 = combo_r.left - 16.0f;
    if (!desc.empty()) {
        float mid = (row_r.top + row_r.bottom) * 0.5f;
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top + 8.0f, tx1, mid + 2.0f),
                             enabled ? theme::TextPrimary : theme::TextDisabled);
        gpu.DrawTextEllipsis(desc, gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(tx0, mid + 1.0f, tx1, row_r.bottom - 7.0f),
                             enabled ? theme::TextMuted : theme::TextDisabled);
    } else {
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top, tx1, row_r.bottom),
                             enabled ? theme::TextPrimary : theme::TextDisabled,
                             DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    D2D1_COLOR_F fill = !enabled ? theme::BgControlDis : (open ? theme::BgControlAct : (hovered ? theme::BgControlHov : theme::BgControl));
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(combo_r.left + 0.5f, combo_r.top + 0.5f, combo_r.right - 0.5f, combo_r.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(fill));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(open ? theme::BorderFocus : theme::BorderControl), open ? 1.25f : 0.9f);

    gpu.DrawTextEllipsis(value_label, gpu.Fonts().ui_small.Get(),
                         D2D1::RectF(combo_r.left + 11.0f, combo_r.top, combo_r.right - 28.0f, combo_r.bottom),
                         enabled ? theme::TextPrimary : theme::TextDisabled,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float cx = combo_r.right - 15.0f;
    float cy = (combo_r.top + combo_r.bottom) * 0.5f;
    float dir = open ? -1.0f : 1.0f;
    auto* br = gpu.Solid(enabled ? theme::TextSecondary : theme::TextDisabled);
    ctx->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 1.8f * dir), D2D1::Point2F(cx, cy + 2.0f * dir), br, 1.35f);
    ctx->DrawLine(D2D1::Point2F(cx, cy + 2.0f * dir), D2D1::Point2F(cx + 4.0f, cy - 1.8f * dir), br, 1.35f);

    if (draw_divider) {
        ctx->DrawLine(D2D1::Point2F(row_r.left, row_r.bottom - 0.5f), D2D1::Point2F(row_r.right, row_r.bottom - 0.5f),
                      gpu.Solid(theme::BorderHairline), 0.9f);
    }
}

// Fluent 2 Horizontal Settings Toggle Row (inside unified grouped Settings card)
inline void DrawSettingToggleRow(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& row_r,
                                 const std::wstring& title, const std::wstring& desc,
                                 bool on, bool hovered, bool enabled, bool draw_divider,
                                 const D2D1_COLOR_F& active_col = theme::Gold) {
    if (hovered && enabled) {
        ctx->FillRectangle(row_r, gpu.Solid(theme::IsLightMode() ? Rgba(52, 114, 206, 0.055f) : Rgba(255, 255, 255, 0.03f)));
    }
    float cy = (row_r.top + row_r.bottom) * 0.5f;
    float sw_h = 22.0f;
    float sw_w = 40.0f;
    D2D1_RECT_F tr = D2D1::RectF(row_r.right - 18.0f - sw_w, cy - sw_h * 0.5f, row_r.right - 18.0f, cy + sw_h * 0.5f);

    float tx0 = row_r.left + 18.0f;
    float tx1 = tr.left - 16.0f;
    if (!desc.empty()) {
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top + 8.0f, tx1, cy + 2.0f),
                             enabled ? theme::TextPrimary : theme::TextDisabled);
        gpu.DrawTextEllipsis(desc, gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(tx0, cy + 1.0f, tx1, row_r.bottom - 7.0f),
                             enabled ? theme::TextMuted : theme::TextDisabled);
    } else {
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top, tx1, row_r.bottom),
                             enabled ? theme::TextPrimary : theme::TextDisabled,
                             DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    D2D1_COLOR_F track_fill = !enabled
        ? (on ? D2D1::ColorF(active_col.r * 0.45f, active_col.g * 0.45f, active_col.b * 0.45f, 0.65f) : theme::ToggleOffTrk)
        : (on ? active_col : theme::ToggleOffTrk);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(tr, sw_h * 0.5f, sw_h * 0.5f), gpu.Solid(track_fill));
    float thumb_r = sw_h * 0.5f - 2.6f;
    float thumb_x = on ? (tr.right - sw_h * 0.5f) : (tr.left + sw_h * 0.5f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy + 0.7f), thumb_r + 0.4f, thumb_r + 0.4f),
                     gpu.Solid(Rgba(0, 0, 0, theme::IsLightMode() ? 0.14f : 0.30f)));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy), thumb_r, thumb_r),
                     gpu.Solid(enabled ? Rgba(252, 252, 254) : Rgba(184, 184, 194)));

    if (draw_divider) {
        ctx->DrawLine(D2D1::Point2F(row_r.left, row_r.bottom - 0.5f), D2D1::Point2F(row_r.right, row_r.bottom - 0.5f),
                      gpu.Solid(theme::BorderHairline), 0.9f);
    }
}

// Fluent 2 Horizontal Settings Segmented Row (e.g. Theme Dark/Light, Language JP/EN)
inline void DrawSettingSegmentedRow(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& row_r,
                                    const D2D1_RECT_F& seg_bg, const D2D1_RECT_F& seg0, const D2D1_RECT_F& seg1,
                                    const std::wstring& title, const std::wstring& desc,
                                    const std::wstring& opt0, const std::wstring& opt1,
                                    bool active_is_1, bool hov0, bool hov1, bool draw_divider) {
    float cy = (row_r.top + row_r.bottom) * 0.5f;
    float tx0 = row_r.left + 18.0f;
    float tx1 = seg_bg.left - 16.0f;
    if (!desc.empty()) {
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top + 8.0f, tx1, cy + 2.0f), theme::TextPrimary);
        gpu.DrawTextEllipsis(desc, gpu.Fonts().ui_xs.Get(),
                             D2D1::RectF(tx0, cy + 1.0f, tx1, row_r.bottom - 7.0f), theme::TextMuted);
    } else {
        gpu.DrawTextEllipsis(title, gpu.Fonts().ui_med.Get(),
                             D2D1::RectF(tx0, row_r.top, tx1, row_r.bottom), theme::TextPrimary,
                             DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    DrawSegmentedContainer(gpu, ctx, seg_bg, 8.0f);
    DrawSegmentedItem(gpu, ctx, seg0, opt0, !active_is_1, hov0, true, false);
    DrawSegmentedItem(gpu, ctx, seg1, opt1, active_is_1, hov1, true, false);
    if (draw_divider) {
        ctx->DrawLine(D2D1::Point2F(row_r.left, row_r.bottom - 0.5f), D2D1::Point2F(row_r.right, row_r.bottom - 0.5f),
                      gpu.Solid(theme::BorderHairline), 0.9f);
    }
}

// Settings Category Rail Item (Material 3 List-Detail)
inline void DrawSettingsCatItem(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                const std::wstring& label, MsIcon icon, bool active, bool hovered) {
    if (active) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::BgCardHover));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), gpu.Solid(theme::BorderHairline), 0.9f);
    } else if (hovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f),
                                  gpu.Solid(theme::IsLightMode() ? Rgba(52, 114, 206, 0.06f) : Rgba(255, 255, 255, 0.04f)));
    }
    float cy = (r.top + r.bottom) * 0.5f;
    DrawMsIcon(gpu, ctx, r.left + 18.0f, cy, 16.5f, icon,
               active ? theme::GoldBright : (hovered ? theme::TextPrimary : theme::TextSecondary), active);
    gpu.DrawTextEllipsis(label, active ? gpu.Fonts().ui_bold.Get() : gpu.Fonts().ui_med.Get(),
                         D2D1::RectF(r.left + 34.0f, r.top, r.right - 8.0f, r.bottom),
                         active ? theme::TextPrimary : (hovered ? theme::TextPrimary : theme::TextSecondary),
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawNavTab(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                       const std::wstring& label, NavIcon icon, bool active, bool hovered) {
    DrawSidebarNavItem(gpu, ctx, r, label, icon, active, hovered);
}

// Borderless iOS-style toggle switch row for Settings
inline void DrawIosToggleRow(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const std::wstring& label, bool on, bool hovered, bool enabled,
                             const D2D1_COLOR_F& active_col = theme::Gold) {
    D2D1_COLOR_F row_bg = !enabled ? theme::ToggleRowDis
                        : (hovered ? theme::BgControl : theme::ToggleRowBg);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 9.0f, 9.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(row_bg));

    float cy = (r.top + r.bottom) * 0.5f;
    float sw_h = std::clamp(theme::RectH(r) * 0.56f, 20.0f, 24.0f);
    float sw_w = sw_h * 1.82f;
    D2D1_RECT_F tr = D2D1::RectF(r.right - 12.0f - sw_w, cy - sw_h * 0.5f, r.right - 12.0f, cy + sw_h * 0.5f);

    D2D1_COLOR_F txt_col = !enabled ? theme::TextDisabled : (on ? theme::TextPrimary : theme::TextSecondary);
    gpu.DrawTextEllipsis(label, gpu.Fonts().ui_med.Get(),
                         D2D1::RectF(r.left + 12.0f, r.top, tr.left - 12.0f, r.bottom),
                         txt_col, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    D2D1_COLOR_F track_fill = !enabled
        ? (on ? D2D1::ColorF(active_col.r * 0.45f, active_col.g * 0.45f, active_col.b * 0.45f, 0.65f) : theme::ToggleOffTrk)
        : (on ? active_col : theme::ToggleOffTrk);
    D2D1_ROUNDED_RECT trr = D2D1::RoundedRect(tr, sw_h * 0.5f, sw_h * 0.5f);
    ctx->FillRoundedRectangle(trr, gpu.Solid(track_fill));

    float thumb_r = sw_h * 0.5f - 2.5f;
    float thumb_x = on ? (tr.right - sw_h * 0.5f) : (tr.left + sw_h * 0.5f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy + 0.8f), thumb_r + 0.5f, thumb_r + 0.5f),
                     gpu.Solid(Rgba(0, 0, 0, theme::IsLightMode() ? 0.14f : 0.30f)));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb_x, cy), thumb_r, thumb_r),
                     gpu.Solid(enabled ? Rgba(252, 252, 254) : Rgba(184, 184, 194)));
}

// Crisp GPU vector heart icon
inline void DrawHeartIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F c, float s,
                          bool filled, bool hovered, bool with_backdrop = false) {
    if (with_backdrop) {
        float br = s * 1.55f;
        ctx->FillEllipse(D2D1::Ellipse(c, br, br), gpu.Solid(hovered ? Rgba(18, 18, 22, 0.88f) : Rgba(13, 13, 15, 0.68f)));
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
        D2D1_COLOR_F col = hovered ? theme::GoldBright : theme::Gold;
        ctx->FillGeometry(geo.Get(), gpu.Solid(col));
    } else {
        D2D1_COLOR_F col = hovered ? theme::GoldBright
                         : (with_backdrop ? Rgba(240, 240, 244, 0.88f) : theme::TextMuted);
        ctx->DrawGeometry(geo.Get(), gpu.Solid(col), 1.4f);
    }
}

// Crisp GPU vector vertical 3-dots menu button (⋮)
inline void DrawVerticalDotsIcon(GpuContext& gpu, ID2D1DeviceContext* ctx, D2D1_POINT_2F c, float r,
                                 bool hovered, bool with_backdrop = true) {
    if (with_backdrop) {
        ctx->FillEllipse(D2D1::Ellipse(c, r, r), gpu.Solid(hovered ? Rgba(22, 22, 26, 0.92f) : Rgba(13, 13, 15, 0.68f)));
    }
    D2D1_COLOR_F dc = hovered ? theme::GoldBright
                    : (with_backdrop ? Rgba(242, 242, 246, 0.92f) : theme::TextSecondary);
    float sp = r * 0.38f;
    float dr = std::max(1.35f, r * 0.13f);
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y - sp), dr, dr), gpu.Solid(dc));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y),      dr, dr), gpu.Solid(dc));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x, c.y + sp), dr, dr), gpu.Solid(dc));
}

// Restrained Tinted Hi-Res & DSD Quality Badges (no heavy bordered boxes)
inline void DrawHiResBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 4.0f, 4.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::GoldDarkBg));
    gpu.DrawTextEllipsis(L"Hi-Res", gpu.Fonts().mono_small.Get(), r, theme::GoldBright,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawDsdBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 4.0f, 4.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::EmeraldBg));
    gpu.DrawTextEllipsis(L"DSD", gpu.Fonts().mono_small.Get(), r, theme::Emerald,
                         DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

inline void DrawQualityBadge(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r, bool is_dsd) {
    if (is_dsd) DrawDsdBadge(gpu, ctx, r);
    else DrawHiResBadge(gpu, ctx, r);
}

} // namespace widgets
} // namespace aurallis
