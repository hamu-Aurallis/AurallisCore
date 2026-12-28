#pragma once

#include <d2d1_1.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include "gpu_context.hpp"
#include "preferences.hpp"
#include "theme.hpp"
#include "widgets.hpp"

namespace aurallis {
namespace organic {

struct TopologyProfile {
    int def_drive = 45, def_iron = 40, def_harm = 45;
    int sw_d0 = 30, sw_d1 = 65;
    int sw_i0 = 25, sw_i1 = 60;
    int sw_h0 = 35, sw_h1 = 55;
    int visual_kind = 0; // 0 = SET 300B, 1 = KT88 Power, 2 = Pure Class-A
};

inline TopologyProfile GetProfile(const std::string& mode) {
    if (mode == "aura-tube-rich") {
        return { 50, 55, 55, 35, 70, 35, 75, 45, 65, 1 };
    }
    if (mode == "aura-classa-pure") {
        return { 50, 35, 45, 35, 70, 20, 55, 35, 55, 2 };
    }
    return { 45, 40, 45, 30, 65, 25, 60, 35, 55, 0 };
}

// GPU-rendered showcase viewport for 300B SET / KT88 Power / Pure Class-A topologies.
// Aspect-ratio locked to a classic vertical portrait tube proportion so fullscreen never distorts it!
inline void DrawOrganicVisual(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                              int visual_kind, bool active_glow, float intensity, bool hovered) {
    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 28.0f || h < 50.0f) return;

    float g_fac = active_glow ? (0.42f + 0.58f * std::clamp(intensity, 0.0f, 1.0f)) : 0.0f;
    bool lm = theme::IsLightMode();
    D2D1_ROUNDED_RECT frame = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    D2D1_COLOR_F fbg = lm ? (active_glow ? Rgba(255, 253, 248, 0.94f) : theme::BgOled)
                          : (active_glow ? Rgba(16, 15, 15) : theme::BgOled);
    ctx->FillRoundedRectangle(frame, gpu.Solid(fbg));

    ctx->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // Aspect-locked drawing space (never stretches horizontally at 4K/ultrawide fullscreen!)
    float cx = (r.left + r.right) * 0.5f;
    float eff_h = std::min(h, w * 2.45f);
    float eff_w = std::min(w, eff_h * 0.58f);
    float cy_box = (r.top + r.bottom) * 0.5f;
    float box_top = cy_box - eff_h * 0.5f;

    float top_y    = box_top + eff_h * 0.06f;
    float base_top = box_top + eff_h * 0.68f;
    float base_bot = box_top + eff_h * 0.78f;
    float pin_bot  = box_top + eff_h * 0.83f;
    float bulb_h   = base_top - top_y;

    // Warm ambient bloom behind the tube/die when ON
    if (active_glow) {
        D2D1_COLOR_F bloom = (visual_kind == 2) ? Rgba(212, 176, 108, 0.14f * g_fac)
                                                : Rgba(255, 148, 52, 0.24f * g_fac);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, box_top + eff_h * 0.44f), eff_w * 0.62f, eff_h * 0.34f), gpu.Solid(bloom));
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, box_top + eff_h * 0.44f), eff_w * 0.36f, eff_h * 0.20f),
                         gpu.Solid(D2D1::ColorF(bloom.r, bloom.g, bloom.b, bloom.a * 1.4f)));
    }

    if (visual_kind == 2) {
        // Pure Class-A Discrete Semiconductor Heatsink (faithful to legacy TubeAmpPanel.PaintClassASemiconductor)
        float hs_w = std::min(eff_w * 0.86f, eff_h * 0.46f);
        float hs_top = box_top + eff_h * 0.08f;
        float hs_bot = box_top + eff_h * 0.79f;
        float hs_h = std::max(40.0f, hs_bot - hs_top);
        float sc = std::clamp(hs_h / 120.0f, 0.75f, 1.85f);
        D2D1_RECT_F hs = D2D1::RectF(cx - hs_w * 0.5f, hs_top, cx + hs_w * 0.5f, hs_bot);
        D2D1_ROUNDED_RECT hs_rr = D2D1::RoundedRect(hs, 4.5f * sc, 4.5f * sc);

        // Machined heatsink chassis block (Dark Anodized in Dark Mode / Brushed Pearl-Silver in Light Mode)
        ComPtr<ID2D1LinearGradientBrush> sink_bg;
        {
            D2D1_GRADIENT_STOP stops[2] = {
                { 0.0f, lm ? Rgba(236, 242, 250) : Rgba(36, 44, 58) },
                { 1.0f, lm ? Rgba(216, 226, 240) : Rgba(14, 18, 26) }
            };
            ComPtr<ID2D1GradientStopCollection> coll;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 2, coll.GetAddressOf()))) {
                ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx, hs_top), D2D1::Point2F(cx, hs_bot)),
                    coll.Get(), sink_bg.GetAddressOf());
            }
        }
        ctx->FillRoundedRectangle(hs_rr, sink_bg ? static_cast<ID2D1Brush*>(sink_bg.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(lm ? Rgba(226, 234, 246) : Rgba(24, 30, 42))));
        ctx->DrawRoundedRectangle(hs_rr,
                                  gpu.Solid(active_glow ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, lm ? 0.78f : 0.57f) : (lm ? Rgba(178, 192, 214) : Rgba(64, 78, 98))), 1.0f);

        // Left & right precision vertical heatsink fins (6 slots per side with metallic top edge)
        float fin_margin = 3.2f * sc;
        float fin_w = std::max(2.6f * sc, hs_w * 0.17f);
        constexpr int kFinCount = 6;
        float fin_step = (hs_h - fin_margin * 2.0f) / static_cast<float>(kFinCount);
        D2D1_COLOR_F fin_fill = lm ? Rgba(202, 214, 232) : Rgba(17, 22, 32);
        D2D1_COLOR_F fin_hi = active_glow ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, lm ? 0.60f : 0.38f) : (lm ? Rgba(168, 184, 206) : Rgba(72, 86, 108));
        for (int i = 0; i < kFinCount; ++i) {
            float fy = hs_top + fin_margin + i * fin_step + 1.2f * sc;
            float fh = std::max(2.0f, fin_step - 3.0f * sc);
            float lx = hs.left + 2.2f * sc;
            float rx = hs.right - 2.2f * sc - fin_w;
            ctx->FillRectangle(D2D1::RectF(lx, fy, lx + fin_w, fy + fh), gpu.Solid(fin_fill));
            ctx->DrawLine(D2D1::Point2F(lx, fy), D2D1::Point2F(lx + fin_w, fy), gpu.Solid(fin_hi), 0.9f);
            ctx->FillRectangle(D2D1::RectF(rx, fy, rx + fin_w, fy + fh), gpu.Solid(fin_fill));
            ctx->DrawLine(D2D1::Point2F(rx, fy), D2D1::Point2F(rx + fin_w, fy), gpu.Solid(fin_hi), 0.9f);
        }

        // Gold discrete PCB bus traces running vertically into the central transistor die
        float die_sz = std::min(hs_w * 0.58f, hs_h * 0.36f);
        float die_x = cx - die_sz * 0.5f;
        float die_y = hs_top + (hs_h - die_sz) * 0.44f;
        D2D1_COLOR_F trace_col = active_glow
            ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, lm ? (0.85f * g_fac) : (0.76f * g_fac))
            : (lm ? Rgba(166, 180, 202) : Rgba(64, 76, 94));
        float trace_w = std::max(1.2f, 1.35f * sc);
        for (int leg = -1; leg <= 1; ++leg) {
            float lx = cx + leg * (die_sz * 0.28f);
            ctx->DrawLine(D2D1::Point2F(lx, hs_top + 3.0f * sc), D2D1::Point2F(lx, die_y), gpu.Solid(trace_col), trace_w);
            ctx->DrawLine(D2D1::Point2F(lx, die_y + die_sz), D2D1::Point2F(lx, hs_bot - 3.0f * sc), gpu.Solid(trace_col), trace_w);
        }

        // Warm champagne-gold radial Class-A idle-bias halo around the central die
        float die_cy = die_y + die_sz * 0.5f;
        if (active_glow) {
            float r_halo = die_sz * 1.25f;
            ComPtr<ID2D1RadialGradientBrush> halo_br;
            D2D1_GRADIENT_STOP hstops[3] = {
                { 0.0f, Rgba(248, 206, 118, (lm ? 0.58f : 0.64f) * g_fac) },
                { 0.5f, Rgba(236, 190, 96,  (lm ? 0.24f : 0.26f) * g_fac) },
                { 1.0f, Rgba(220, 174, 82,  0.00f) }
            };
            ComPtr<ID2D1GradientStopCollection> coll;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(hstops, 3, coll.GetAddressOf()))) {
                ctx->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, die_cy), D2D1::Point2F(0, 0), r_halo, r_halo),
                    coll.Get(), halo_br.GetAddressOf());
            }
            if (halo_br) {
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), r_halo, r_halo), halo_br.Get());
            }
        }

        // Central discrete Class-A transistor package
        D2D1_RECT_F dr = D2D1::RectF(die_x, die_y, die_x + die_sz, die_y + die_sz);
        D2D1_ROUNDED_RECT drr = D2D1::RoundedRect(dr, 4.0f * sc, 4.0f * sc);
        ComPtr<ID2D1LinearGradientBrush> die_fill;
        {
            D2D1_GRADIENT_STOP dstops[2] = {
                { 0.0f, lm ? (active_glow ? Rgba(255, 252, 244) : Rgba(244, 248, 254)) : (active_glow ? Rgba(52, 48, 42) : Rgba(30, 37, 49)) },
                { 1.0f, lm ? Rgba(232, 238, 248) : Rgba(14, 18, 26) }
            };
            ComPtr<ID2D1GradientStopCollection> coll;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(dstops, 2, coll.GetAddressOf()))) {
                ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(dr.left, dr.top), D2D1::Point2F(dr.right, dr.bottom)),
                    coll.Get(), die_fill.GetAddressOf());
            }
        }
        ctx->FillRoundedRectangle(drr, die_fill ? static_cast<ID2D1Brush*>(die_fill.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(lm ? Rgba(248, 250, 254) : Rgba(18, 22, 30))));
        ctx->DrawRoundedRectangle(drr, gpu.Solid(active_glow ? theme::Gold : (lm ? Rgba(168, 182, 206) : Rgba(92, 108, 132))), std::max(1.25f, 1.4f * sc));

        // Glowing micro-bias LED jewel inside transistor cap
        float jewel_r = std::max(3.0f, die_sz * 0.165f);
        if (active_glow) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r * 2.0f, jewel_r * 2.0f),
                             gpu.Solid(Rgba(238, 194, 102, (lm ? 0.38f : 0.48f) * g_fac)));
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r, jewel_r),
                             gpu.Solid(lm ? Rgba(234, 184, 72) : Rgba(255, 240, 192)));
        } else {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r, jewel_r),
                             gpu.Solid(lm ? Rgba(188, 200, 220) : Rgba(58, 70, 88)));
        }

        // Crisp "CLASS A" engraved badge below heatsink
        float lbl_top = hs_bot + 4.0f * sc;
        gpu.DrawTextEllipsis(L"CLASS A", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, lbl_top, r.right - 2.0f, std::min(r.bottom - 2.0f, lbl_top + 22.0f)),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else if (visual_kind == 1) {
        // KT88 Muscular Straight-Walled Power Pentode Tube + Silver Getter Crown + Dual Heaters
        float half_w = std::min(eff_w * 0.42f, bulb_h * 0.35f);
        D2D1_RECT_F bulb = D2D1::RectF(cx - half_w, top_y, cx + half_w, base_top);
        D2D1_ROUNDED_RECT brr = D2D1::RoundedRect(bulb, half_w * 0.52f, half_w * 0.52f);
        ctx->FillRoundedRectangle(brr, gpu.Solid(active_glow ? Rgba(245, 152, 82, 0.18f) : Rgba(120, 148, 188, 0.10f)));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - half_w * 0.65f, top_y + 2.0f, cx + half_w * 0.65f, top_y + bulb_h * 0.16f), 4.0f, 4.0f),
                                  gpu.Solid(Rgba(175, 190, 215, 0.25f)));
        float pw = half_w * 0.44f;
        float ph = bulb_h * 0.52f;
        float py = top_y + bulb_h * 0.28f;
        for (int s : { -1, 1 }) {
            D2D1_RECT_F pl = D2D1::RectF(cx + s * (half_w * 0.28f) - pw * 0.5f, py, cx + s * (half_w * 0.28f) + pw * 0.5f, py + ph);
            ctx->FillRectangle(pl, gpu.Solid(lm ? Rgba(214, 222, 236) : Rgba(34, 41, 54)));
            ctx->DrawRectangle(pl, gpu.Solid(active_glow ? Rgba(218, 166, 86, 0.80f) : (lm ? Rgba(168, 182, 204) : Rgba(74, 88, 110))), 1.0f);
            float hx = (pl.left + pl.right) * 0.5f;
            if (active_glow) {
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(255, 150, 52, 0.55f * g_fac)), 4.0f);
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(255, 224, 158, 0.95f * g_fac)), 1.6f);
            } else {
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(82, 96, 118)), 1.1f);
            }
        }
        ctx->DrawLine(D2D1::Point2F(bulb.left + 4.0f, top_y + half_w * 0.55f), D2D1::Point2F(bulb.left + 4.0f, base_top - 6.0f),
                      gpu.Solid(Rgba(235, 245, 255, active_glow ? 0.38f : 0.22f)), 1.3f);
        ctx->DrawRoundedRectangle(brr, gpu.Solid(active_glow ? Rgba(238, 185, 125, 0.75f) : Rgba(125, 148, 180, 0.45f)), 1.2f);
        D2D1_RECT_F base = D2D1::RectF(cx - half_w * 1.04f, base_top, cx + half_w * 1.04f, base_bot);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(base, 2.5f, 2.5f), gpu.Solid(lm ? Rgba(210, 220, 234) : Rgba(38, 46, 60)));
        ctx->DrawLine(D2D1::Point2F(base.left + 2.0f, base_top + 2.5f), D2D1::Point2F(base.right - 2.0f, base_top + 2.5f),
                      gpu.Solid(active_glow ? theme::Gold : theme::GoldDim), 1.4f);
        for (int p = -1; p <= 1; ++p) {
            float px = cx + p * (half_w * 0.52f);
            ctx->DrawLine(D2D1::Point2F(px, base_bot), D2D1::Point2F(px, pin_bot),
                          gpu.Solid(active_glow ? theme::GoldDim : Rgba(64, 76, 94)), 1.5f);
        }
        gpu.DrawTextEllipsis(L"POWER", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, pin_bot + 4.0f, r.right - 2.0f, pin_bot + 22.0f),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        // Exact ST-300B "Coke-Bottle" Direct-Heated Triode Tube via true cubic Bezier ID2D1PathGeometry!
        float max_hw   = std::min(eff_w * 0.42f, bulb_h * 0.34f);
        float dome_hw  = max_hw * 0.54f;
        float waist_hw = max_hw * 0.82f;

        ComPtr<ID2D1Factory> fac;
        ctx->GetFactory(fac.GetAddressOf());
        ComPtr<ID2D1PathGeometry> glass_geo;
        ComPtr<ID2D1PathGeometry> spec_geo;
        if (fac) {
            if (SUCCEEDED(fac->CreatePathGeometry(glass_geo.GetAddressOf()))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(glass_geo->Open(sink.GetAddressOf()))) {
                    sink->BeginFigure(D2D1::Point2F(cx - waist_hw, base_top), D2D1_FIGURE_BEGIN_FILLED);
                    // Left ST bottle curve up to dome shoulder
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx - max_hw * 1.08f, base_top - bulb_h * 0.25f),
                        D2D1::Point2F(cx - max_hw * 1.05f, top_y + bulb_h * 0.38f),
                        D2D1::Point2F(cx - dome_hw,        top_y + bulb_h * 0.20f)));
                    // Top dome curve
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx - dome_hw * 0.85f, top_y),
                        D2D1::Point2F(cx + dome_hw * 0.85f, top_y),
                        D2D1::Point2F(cx + dome_hw,         top_y + bulb_h * 0.20f)));
                    // Right ST bottle curve down to base collar
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx + max_hw * 1.05f, top_y + bulb_h * 0.38f),
                        D2D1::Point2F(cx + max_hw * 1.08f, base_top - bulb_h * 0.25f),
                        D2D1::Point2F(cx + waist_hw,       base_top)));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                }
            }
            if (SUCCEEDED(fac->CreatePathGeometry(spec_geo.GetAddressOf()))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(spec_geo->Open(sink.GetAddressOf()))) {
                    sink->BeginFigure(D2D1::Point2F(cx - max_hw * 0.78f, base_top - bulb_h * 0.14f), D2D1_FIGURE_BEGIN_HOLLOW);
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx - max_hw * 0.88f, base_top - bulb_h * 0.36f),
                        D2D1::Point2F(cx - max_hw * 0.84f, top_y + bulb_h * 0.36f),
                        D2D1::Point2F(cx - dome_hw * 0.65f, top_y + bulb_h * 0.18f)));
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                    sink->Close();
                }
            }
        }

        // Glass body tint
        if (glass_geo) {
            ctx->FillGeometry(glass_geo.Get(), gpu.Solid(active_glow ? Rgba(240, 175, 105, 0.16f) : Rgba(120, 148, 188, 0.10f)));
        }

        // Internal anode plate cylinder
        float pw = max_hw * 0.96f;
        float ph = bulb_h * 0.44f;
        float py = top_y + bulb_h * 0.32f;
        D2D1_RECT_F pl = D2D1::RectF(cx - pw * 0.5f, py, cx + pw * 0.5f, py + ph);
        ctx->FillRectangle(pl, gpu.Solid(lm ? Rgba(214, 222, 236) : Rgba(34, 41, 54)));
        ctx->DrawRectangle(pl, gpu.Solid(active_glow ? Rgba(218, 166, 86, 0.75f) : (lm ? Rgba(168, 182, 204) : Rgba(74, 88, 110))), 1.0f);

        // Mica top & bottom spacer discs + support rods
        ctx->DrawLine(D2D1::Point2F(cx - max_hw * 0.66f, py - 2.0f), D2D1::Point2F(cx + max_hw * 0.66f, py - 2.0f),
                      gpu.Solid(Rgba(155, 170, 195, 0.42f)), 1.1f);
        ctx->DrawLine(D2D1::Point2F(cx - max_hw * 0.66f, py + ph + 2.0f), D2D1::Point2F(cx + max_hw * 0.66f, py + ph + 2.0f),
                      gpu.Solid(Rgba(155, 170, 195, 0.42f)), 1.1f);
        ctx->DrawLine(D2D1::Point2F(cx - pw * 0.28f, py + ph), D2D1::Point2F(cx - pw * 0.28f, base_top),
                      gpu.Solid(Rgba(130, 145, 168, 0.36f)), 1.0f);
        ctx->DrawLine(D2D1::Point2F(cx + pw * 0.28f, py + ph), D2D1::Point2F(cx + pw * 0.28f, base_top),
                      gpu.Solid(Rgba(130, 145, 168, 0.36f)), 1.0f);

        // Tungsten filament core
        float cy0 = py + ph * 0.14f;
        float cy1 = py + ph * 0.86f;
        if (active_glow) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, (cy0 + cy1) * 0.5f), max_hw * 0.86f, ph * 0.72f),
                             gpu.Solid(Rgba(255, 155, 55, 0.36f * g_fac)));
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(255, 172, 74, 0.65f * g_fac)), 4.0f);
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(255, 228, 168, 0.96f * g_fac)), 1.6f);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, py - 1.0f), 2.4f, 1.9f),
                             gpu.Solid(Rgba(255, 196, 98, 0.9f * g_fac)));
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, py + ph + 1.0f), 2.1f, 1.7f),
                             gpu.Solid(Rgba(255, 196, 98, 0.85f * g_fac)));
        } else {
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(92, 108, 130, 0.55f)), 1.2f);
        }

        // Specular highlight arc & crisp outer ST-300B glass outline
        if (spec_geo) {
            ctx->DrawGeometry(spec_geo.Get(), gpu.Solid(Rgba(235, 245, 255, active_glow ? 0.42f : 0.26f)), 1.3f);
        }
        if (glass_geo) {
            D2D1_COLOR_F rim = active_glow ? Rgba(235, 195, 138, 0.76f) : Rgba(130, 156, 188, 0.48f);
            ctx->DrawGeometry(glass_geo.Get(), gpu.Solid(rim), 1.2f);
        }

        // Machined anodized base collar + gold ring trim + pins
        float base_w = waist_hw * 2.08f;
        D2D1_RECT_F base = D2D1::RectF(cx - base_w * 0.5f, base_top, cx + base_w * 0.5f, base_bot);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(base, 2.5f, 2.5f), gpu.Solid(lm ? Rgba(210, 220, 234) : Rgba(38, 46, 60)));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(base, 2.5f, 2.5f), gpu.Solid(lm ? Rgba(172, 186, 208) : Rgba(78, 92, 114)), 1.0f);
        ctx->DrawLine(D2D1::Point2F(base.left + 2.0f, base_top + 2.5f), D2D1::Point2F(base.right - 2.0f, base_top + 2.5f),
                      gpu.Solid(active_glow ? theme::Gold : theme::GoldDim), 1.4f);
        for (int p = -1; p <= 1; ++p) {
            float px = cx + p * (base_w * 0.25f);
            ctx->DrawLine(D2D1::Point2F(px, base_bot), D2D1::Point2F(px, pin_bot),
                          gpu.Solid(active_glow ? theme::GoldDim : Rgba(64, 76, 94)), 1.5f);
        }
        gpu.DrawTextEllipsis(L"SET", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, pin_bot + 4.0f, r.right - 2.0f, pin_bot + 22.0f),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    ctx->PopAxisAlignedClip();
    D2D1_COLOR_F bcol = active_glow
        ? (hovered ? theme::GoldBright : D2D1::ColorF(theme::Amber.r, theme::Amber.g, theme::Amber.b, 0.55f))
        : (hovered ? theme::BorderControl : theme::BorderOled);
    ctx->DrawRoundedRectangle(frame, gpu.Solid(bcol), 1.0f);
}

} // namespace organic
} // namespace aurallis
