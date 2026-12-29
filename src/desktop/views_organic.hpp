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

// Recessed Obsidian Hardware Showcase for 300B SET / KT88 Power / Pure Class-A
// Always rendered on deep obsidian BgOled with restrained champagne-gold / warm tungsten glow
inline void DrawOrganicVisual(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                              int visual_kind, bool active_glow, float intensity, bool hovered) {
    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 28.0f || h < 50.0f) return;

    float g_fac = active_glow ? (0.45f + 0.55f * std::clamp(intensity, 0.0f, 1.0f)) : 0.0f;
    D2D1_ROUNDED_RECT frame = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 10.0f, 10.0f);
    ctx->FillRoundedRectangle(frame, gpu.Solid(theme::BgOled));

    ctx->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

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

    // Subtle warm ambient halo behind active hardware element
    if (active_glow) {
        D2D1_COLOR_F bloom = (visual_kind == 2) ? Rgba(214, 180, 108, 0.16f * g_fac)
                                                : Rgba(245, 168, 78, 0.22f * g_fac);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, box_top + eff_h * 0.44f), eff_w * 0.62f, eff_h * 0.34f), gpu.Solid(bloom));
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, box_top + eff_h * 0.44f), eff_w * 0.34f, eff_h * 0.18f),
                         gpu.Solid(D2D1::ColorF(bloom.r, bloom.g, bloom.b, bloom.a * 1.4f)));
    }

    if (visual_kind == 2) {
        // Pure Class-A Discrete Semiconductor Heatsink (neutral obsidian anodized)
        float hs_w = std::min(eff_w * 0.86f, eff_h * 0.46f);
        float hs_top = box_top + eff_h * 0.08f;
        float hs_bot = box_top + eff_h * 0.79f;
        float hs_h = std::max(40.0f, hs_bot - hs_top);
        float sc = std::clamp(hs_h / 120.0f, 0.75f, 1.85f);
        D2D1_RECT_F hs = D2D1::RectF(cx - hs_w * 0.5f, hs_top, cx + hs_w * 0.5f, hs_bot);
        D2D1_ROUNDED_RECT hs_rr = D2D1::RoundedRect(hs, 5.0f * sc, 5.0f * sc);

        ComPtr<ID2D1LinearGradientBrush> sink_bg;
        {
            D2D1_GRADIENT_STOP stops[2] = {
                { 0.0f, Rgba(42, 42, 48) },
                { 1.0f, Rgba(20, 20, 23) }
            };
            ComPtr<ID2D1GradientStopCollection> coll;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(stops, 2, coll.GetAddressOf()))) {
                ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx, hs_top), D2D1::Point2F(cx, hs_bot)),
                    coll.Get(), sink_bg.GetAddressOf());
            }
        }
        ctx->FillRoundedRectangle(hs_rr, sink_bg ? static_cast<ID2D1Brush*>(sink_bg.Get()) : static_cast<ID2D1Brush*>(gpu.Solid(Rgba(28, 28, 32))));
        ctx->DrawRoundedRectangle(hs_rr,
                                  gpu.Solid(active_glow ? Rgba(214, 180, 108, 0.45f) : Rgba(255, 255, 255, 0.09f)), 0.9f);

        float fin_margin = 3.2f * sc;
        float fin_w = std::max(2.6f * sc, hs_w * 0.17f);
        constexpr int kFinCount = 6;
        float fin_step = (hs_h - fin_margin * 2.0f) / static_cast<float>(kFinCount);
        D2D1_COLOR_F fin_fill = Rgba(18, 18, 21);
        D2D1_COLOR_F fin_hi = active_glow ? Rgba(214, 180, 108, 0.34f) : Rgba(255, 255, 255, 0.08f);
        for (int i = 0; i < kFinCount; ++i) {
            float fy = hs_top + fin_margin + i * fin_step + 1.2f * sc;
            float fh = std::max(2.0f, fin_step - 3.0f * sc);
            float lx = hs.left + 2.2f * sc;
            float rx = hs.right - 2.2f * sc - fin_w;
            ctx->FillRectangle(D2D1::RectF(lx, fy, lx + fin_w, fy + fh), gpu.Solid(fin_fill));
            ctx->DrawLine(D2D1::Point2F(lx, fy), D2D1::Point2F(lx + fin_w, fy), gpu.Solid(fin_hi), 0.85f);
            ctx->FillRectangle(D2D1::RectF(rx, fy, rx + fin_w, fy + fh), gpu.Solid(fin_fill));
            ctx->DrawLine(D2D1::Point2F(rx, fy), D2D1::Point2F(rx + fin_w, fy), gpu.Solid(fin_hi), 0.85f);
        }

        float die_sz = std::min(hs_w * 0.58f, hs_h * 0.36f);
        float die_x = cx - die_sz * 0.5f;
        float die_y = hs_top + (hs_h - die_sz) * 0.44f;
        D2D1_COLOR_F trace_col = active_glow ? Rgba(214, 180, 108, 0.65f * g_fac) : Rgba(90, 90, 98, 0.55f);
        float trace_w = std::max(1.2f, 1.3f * sc);
        for (int leg = -1; leg <= 1; ++leg) {
            float lx = cx + leg * (die_sz * 0.28f);
            ctx->DrawLine(D2D1::Point2F(lx, hs_top + 3.0f * sc), D2D1::Point2F(lx, die_y), gpu.Solid(trace_col), trace_w);
            ctx->DrawLine(D2D1::Point2F(lx, die_y + die_sz), D2D1::Point2F(lx, hs_bot - 3.0f * sc), gpu.Solid(trace_col), trace_w);
        }

        float die_cy = die_y + die_sz * 0.5f;
        if (active_glow) {
            float r_halo = die_sz * 1.25f;
            ComPtr<ID2D1RadialGradientBrush> halo_br;
            D2D1_GRADIENT_STOP hstops[3] = {
                { 0.0f, Rgba(248, 212, 132, 0.58f * g_fac) },
                { 0.5f, Rgba(214, 180, 108, 0.22f * g_fac) },
                { 1.0f, Rgba(214, 180, 108, 0.00f) }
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

        D2D1_RECT_F dr = D2D1::RectF(die_x, die_y, die_x + die_sz, die_y + die_sz);
        D2D1_ROUNDED_RECT drr = D2D1::RoundedRect(dr, 4.0f * sc, 4.0f * sc);
        ctx->FillRoundedRectangle(drr, gpu.Solid(active_glow ? Rgba(42, 38, 32) : Rgba(26, 26, 30)));
        ctx->DrawRoundedRectangle(drr, gpu.Solid(active_glow ? theme::GoldOnOled : Rgba(92, 92, 100)), std::max(1.2f, 1.3f * sc));

        float jewel_r = std::max(3.0f, die_sz * 0.165f);
        if (active_glow) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r * 2.0f, jewel_r * 2.0f),
                             gpu.Solid(Rgba(234, 208, 150, 0.45f * g_fac)));
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r, jewel_r),
                             gpu.Solid(Rgba(255, 244, 210)));
        } else {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, die_cy), jewel_r, jewel_r),
                             gpu.Solid(Rgba(68, 68, 76)));
        }

        float lbl_top = hs_bot + 4.0f * sc;
        gpu.DrawTextEllipsis(L"CLASS A", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, lbl_top, r.right - 2.0f, std::min(r.bottom - 2.0f, lbl_top + 22.0f)),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else if (visual_kind == 1) {
        // KT88 Muscular Power Pentode Tube
        float half_w = std::min(eff_w * 0.42f, bulb_h * 0.35f);
        D2D1_RECT_F bulb = D2D1::RectF(cx - half_w, top_y, cx + half_w, base_top);
        D2D1_ROUNDED_RECT brr = D2D1::RoundedRect(bulb, half_w * 0.52f, half_w * 0.52f);
        ctx->FillRoundedRectangle(brr, gpu.Solid(active_glow ? Rgba(234, 180, 108, 0.14f) : Rgba(255, 255, 255, 0.05f)));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - half_w * 0.65f, top_y + 2.0f, cx + half_w * 0.65f, top_y + bulb_h * 0.16f), 4.0f, 4.0f),
                                  gpu.Solid(Rgba(210, 210, 218, 0.18f)));
        float pw = half_w * 0.44f;
        float ph = bulb_h * 0.52f;
        float py = top_y + bulb_h * 0.28f;
        for (int s : { -1, 1 }) {
            D2D1_RECT_F pl = D2D1::RectF(cx + s * (half_w * 0.28f) - pw * 0.5f, py, cx + s * (half_w * 0.28f) + pw * 0.5f, py + ph);
            ctx->FillRectangle(pl, gpu.Solid(Rgba(34, 34, 39)));
            ctx->DrawRectangle(pl, gpu.Solid(active_glow ? Rgba(214, 180, 108, 0.68f) : Rgba(92, 92, 100)), 0.9f);
            float hx = (pl.left + pl.right) * 0.5f;
            if (active_glow) {
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(245, 165, 72, 0.52f * g_fac)), 3.8f);
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(255, 234, 182, 0.95f * g_fac)), 1.5f);
            } else {
                ctx->DrawLine(D2D1::Point2F(hx, py + 4.0f), D2D1::Point2F(hx, py + ph - 4.0f),
                              gpu.Solid(Rgba(86, 86, 94)), 1.1f);
            }
        }
        ctx->DrawLine(D2D1::Point2F(bulb.left + 4.0f, top_y + half_w * 0.55f), D2D1::Point2F(bulb.left + 4.0f, base_top - 6.0f),
                      gpu.Solid(Rgba(255, 255, 255, active_glow ? 0.30f : 0.16f)), 1.2f);
        ctx->DrawRoundedRectangle(brr, gpu.Solid(active_glow ? Rgba(234, 200, 146, 0.65f) : Rgba(160, 160, 170, 0.35f)), 1.1f);
        D2D1_RECT_F base = D2D1::RectF(cx - half_w * 1.04f, base_top, cx + half_w * 1.04f, base_bot);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(base, 2.5f, 2.5f), gpu.Solid(Rgba(38, 38, 44)));
        ctx->DrawLine(D2D1::Point2F(base.left + 2.0f, base_top + 2.5f), D2D1::Point2F(base.right - 2.0f, base_top + 2.5f),
                      gpu.Solid(active_glow ? theme::GoldOnOled : Rgba(120, 120, 130, 0.5f)), 1.3f);
        for (int p = -1; p <= 1; ++p) {
            float px = cx + p * (half_w * 0.52f);
            ctx->DrawLine(D2D1::Point2F(px, base_bot), D2D1::Point2F(px, pin_bot),
                          gpu.Solid(active_glow ? Rgba(214, 180, 108, 0.65f) : Rgba(78, 78, 86)), 1.4f);
        }
        gpu.DrawTextEllipsis(L"POWER", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, pin_bot + 4.0f, r.right - 2.0f, pin_bot + 22.0f),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        // ST-300B Direct-Heated Triode Tube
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
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx - max_hw * 1.08f, base_top - bulb_h * 0.25f),
                        D2D1::Point2F(cx - max_hw * 1.05f, top_y + bulb_h * 0.38f),
                        D2D1::Point2F(cx - dome_hw,        top_y + bulb_h * 0.20f)));
                    sink->AddBezier(D2D1::BezierSegment(
                        D2D1::Point2F(cx - dome_hw * 0.85f, top_y),
                        D2D1::Point2F(cx + dome_hw * 0.85f, top_y),
                        D2D1::Point2F(cx + dome_hw,         top_y + bulb_h * 0.20f)));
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

        if (glass_geo) {
            ctx->FillGeometry(glass_geo.Get(), gpu.Solid(active_glow ? Rgba(234, 188, 120, 0.13f) : Rgba(255, 255, 255, 0.05f)));
        }

        float pw = max_hw * 0.96f;
        float ph = bulb_h * 0.44f;
        float py = top_y + bulb_h * 0.32f;
        D2D1_RECT_F pl = D2D1::RectF(cx - pw * 0.5f, py, cx + pw * 0.5f, py + ph);
        ctx->FillRectangle(pl, gpu.Solid(Rgba(34, 34, 39)));
        ctx->DrawRectangle(pl, gpu.Solid(active_glow ? Rgba(214, 180, 108, 0.68f) : Rgba(92, 92, 100)), 0.9f);

        ctx->DrawLine(D2D1::Point2F(cx - max_hw * 0.66f, py - 2.0f), D2D1::Point2F(cx + max_hw * 0.66f, py - 2.0f),
                      gpu.Solid(Rgba(180, 180, 190, 0.32f)), 1.0f);
        ctx->DrawLine(D2D1::Point2F(cx - max_hw * 0.66f, py + ph + 2.0f), D2D1::Point2F(cx + max_hw * 0.66f, py + ph + 2.0f),
                      gpu.Solid(Rgba(180, 180, 190, 0.32f)), 1.0f);
        ctx->DrawLine(D2D1::Point2F(cx - pw * 0.28f, py + ph), D2D1::Point2F(cx - pw * 0.28f, base_top),
                      gpu.Solid(Rgba(150, 150, 160, 0.30f)), 1.0f);
        ctx->DrawLine(D2D1::Point2F(cx + pw * 0.28f, py + ph), D2D1::Point2F(cx + pw * 0.28f, base_top),
                      gpu.Solid(Rgba(150, 150, 160, 0.30f)), 1.0f);

        float cy0 = py + ph * 0.14f;
        float cy1 = py + ph * 0.86f;
        if (active_glow) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, (cy0 + cy1) * 0.5f), max_hw * 0.86f, ph * 0.72f),
                             gpu.Solid(Rgba(245, 168, 74, 0.32f * g_fac)));
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(248, 178, 86, 0.62f * g_fac)), 3.8f);
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(255, 236, 184, 0.96f * g_fac)), 1.5f);
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, py - 1.0f), 2.3f, 1.8f),
                             gpu.Solid(Rgba(255, 206, 118, 0.88f * g_fac)));
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, py + ph + 1.0f), 2.0f, 1.6f),
                             gpu.Solid(Rgba(255, 206, 118, 0.82f * g_fac)));
        } else {
            ctx->DrawLine(D2D1::Point2F(cx, cy0), D2D1::Point2F(cx, cy1),
                          gpu.Solid(Rgba(96, 96, 104, 0.55f)), 1.2f);
        }

        if (spec_geo) {
            ctx->DrawGeometry(spec_geo.Get(), gpu.Solid(Rgba(255, 255, 255, active_glow ? 0.32f : 0.18f)), 1.2f);
        }
        if (glass_geo) {
            D2D1_COLOR_F rim = active_glow ? Rgba(234, 202, 148, 0.65f) : Rgba(160, 160, 170, 0.36f);
            ctx->DrawGeometry(glass_geo.Get(), gpu.Solid(rim), 1.1f);
        }

        float base_w = waist_hw * 2.08f;
        D2D1_RECT_F base = D2D1::RectF(cx - base_w * 0.5f, base_top, cx + base_w * 0.5f, base_bot);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(base, 2.5f, 2.5f), gpu.Solid(Rgba(38, 38, 44)));
        ctx->DrawLine(D2D1::Point2F(base.left + 2.0f, base_top + 2.5f), D2D1::Point2F(base.right - 2.0f, base_top + 2.5f),
                      gpu.Solid(active_glow ? theme::GoldOnOled : Rgba(120, 120, 130, 0.5f)), 1.3f);
        for (int p = -1; p <= 1; ++p) {
            float px = cx + p * (base_w * 0.25f);
            ctx->DrawLine(D2D1::Point2F(px, base_bot), D2D1::Point2F(px, pin_bot),
                          gpu.Solid(active_glow ? Rgba(214, 180, 108, 0.65f) : Rgba(78, 78, 86)), 1.4f);
        }
        gpu.DrawTextEllipsis(L"SET 300B", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(r.left + 2.0f, pin_bot + 4.0f, r.right - 2.0f, pin_bot + 22.0f),
                             active_glow ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    ctx->PopAxisAlignedClip();
    // Ultra-restrained hairline rim (no heavy amber outline box!)
    D2D1_COLOR_F bcol = hovered ? theme::BorderFocus : Rgba(255, 255, 255, 0.06f);
    ctx->DrawRoundedRectangle(frame, gpu.Solid(bcol), 0.9f);
}

} // namespace organic
} // namespace aurallis
