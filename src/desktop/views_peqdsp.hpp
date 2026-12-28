#pragma once

#include <d2d1_1.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "dsp_config.hpp"
#include "gpu_context.hpp"
#include "theme.hpp"
#include "widgets.hpp"

namespace aurallis {
namespace peqdsp {

// Interactive OLED Soundstage Visualizer for Aurallis Spatial Engine v2
inline void DrawSpatialStageOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                 const PreDspSettings& s, bool hovered, bool japanese) {
    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 60.0f || h < 50.0f) return;

    bool active = s.HasActiveSpatial();
    bool lm = theme::IsLightMode();
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    D2D1_COLOR_F bg_col = lm ? (active ? Rgba(252, 254, 255, 0.94f) : theme::BgOled)
                             : (active ? Rgba(9, 14, 22) : theme::BgOled);
    ctx->FillRoundedRectangle(rr, gpu.Solid(bg_col));

    ctx->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float cx = r.left + w * 0.50f;
    float cy = r.top + h * 0.66f;
    float max_r = std::min(w * 0.39f, h * 0.58f);
    float mix_f = active ? static_cast<float>(std::clamp(s.spatial_mix / 100.0, 0.20, 1.0)) : 0.0f;
    float room_n = static_cast<float>(s.spatial_room / 100.0);
    float depth_n = static_cast<float>(s.spatial_depth / 100.0);
    float amb_n = static_cast<float>(s.spatial_ambience / 100.0);

    // Distance rings
    D2D1_COLOR_F grid_c = lm ? (active ? Rgba(140, 168, 206, 0.34f) : Rgba(168, 184, 210, 0.30f))
                             : (active ? Rgba(110, 140, 185, 0.16f) : Rgba(90, 110, 140, 0.09f));
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), max_r * 0.52f, max_r * 0.52f), gpu.Solid(grid_c), 0.9f);
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), max_r * 0.92f, max_r * 0.92f), gpu.Solid(grid_c), 0.9f);

    // Virtual room boundary
    float rw = std::min(w - 22.0f, std::max(max_r * 2.1f, w * (0.58f + 0.22f * room_n)));
    float rh = std::min(h - 14.0f, max_r * (1.30f + 0.22f * room_n));
    D2D1_RECT_F room_r = D2D1::RectF(cx - rw * 0.5f, std::max(r.top + 6.0f, cy - rh * 0.72f),
                                     cx + rw * 0.5f, std::max(r.top + 6.0f, cy - rh * 0.72f) + rh);
    D2D1_COLOR_F rm_c = (active && room_n > 0.02f)
        ? D2D1::ColorF(theme::Emerald.r, theme::Emerald.g, theme::Emerald.b, 0.30f + 0.44f * room_n * mix_f)
        : (lm ? Rgba(162, 180, 206, 0.36f) : Rgba(95, 115, 145, 0.14f));
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(room_r, 5.0f, 5.0f), gpu.Solid(rm_c), 1.1f);

    // Stage 2: 360° Ambience halo & 4 surround nodes
    if (active && amb_n > 0.01f) {
        float halo_r = max_r * (0.68f + 0.40f * amb_n);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), halo_r, halo_r * 0.82f),
                         gpu.Solid(D2D1::ColorF(theme::IceBlue.r, theme::IceBlue.g, theme::IceBlue.b, 0.14f * amb_n * mix_f)));
        constexpr float kSurAngles[4] = { -105.0f, 105.0f, -145.0f, 145.0f };
        for (int i = 0; i < 4; ++i) {
            float rad = kSurAngles[i] * widgets::kPi / 180.0f;
            float sr = max_r * (i < 2 ? 0.84f : 0.62f);
            float sx = cx + std::sin(rad) * sr;
            float sy = cy - std::cos(rad) * sr * 0.72f;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), 2.8f, 2.8f),
                             gpu.Solid(D2D1::ColorF(theme::IceBlue.r, theme::IceBlue.g, theme::IceBlue.b, 0.65f * amb_n * mix_f)));
        }
    }

    // Virtual L/R speakers
    float ang_rad = static_cast<float>(std::clamp(s.spatial_angle_deg, 15.0, 55.0) * widgets::kPi / 180.0);
    float spk_d = max_r * (0.62f + 0.34f * depth_n);
    float lx = cx - std::sin(ang_rad) * spk_d;
    float ly = cy - std::cos(ang_rad) * spk_d;
    float rx = cx + std::sin(ang_rad) * spk_d;
    float ry = ly;

    // Early reflection rays
    if (active && room_n > 0.04f) {
        float ref_y = (ly + cy) * 0.48f;
        D2D1_COLOR_F ray_c = D2D1::ColorF(theme::Emerald.r, theme::Emerald.g, theme::Emerald.b, 0.18f + 0.28f * room_n * mix_f);
        ctx->DrawLine(D2D1::Point2F(lx, ly), D2D1::Point2F(room_r.left + 2.0f, ref_y), gpu.Solid(ray_c), 1.0f);
        ctx->DrawLine(D2D1::Point2F(room_r.left + 2.0f, ref_y), D2D1::Point2F(cx, cy), gpu.Solid(ray_c), 1.0f);
        ctx->DrawLine(D2D1::Point2F(rx, ry), D2D1::Point2F(room_r.right - 2.0f, ref_y), gpu.Solid(ray_c), 1.0f);
        ctx->DrawLine(D2D1::Point2F(room_r.right - 2.0f, ref_y), D2D1::Point2F(cx, cy), gpu.Solid(ray_c), 1.0f);
    }

    // Direct acoustic beams
    D2D1_COLOR_F beam_c = active ? D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.48f * mix_f)
                                 : Rgba(120, 138, 165, 0.18f);
    ctx->DrawLine(D2D1::Point2F(lx, ly), D2D1::Point2F(cx, cy), gpu.Solid(beam_c), 1.25f);
    ctx->DrawLine(D2D1::Point2F(rx, ry), D2D1::Point2F(cx, cy), gpu.Solid(beam_c), 1.25f);

    // Speaker enclosures + L/R labels
    auto draw_spk = [&](float x, float y, bool is_left) {
        D2D1_RECT_F sb = D2D1::RectF(x - 5.0f, y - 3.5f, x + 5.0f, y + 3.5f);
        D2D1_COLOR_F sbg = lm ? (active ? Rgba(255, 245, 220) : Rgba(236, 242, 250))
                              : (active ? Rgba(52, 44, 28) : Rgba(24, 30, 42));
        ctx->FillRoundedRectangle(D2D1::RoundedRect(sb, 1.8f, 1.8f), gpu.Solid(sbg));
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(sb, 1.8f, 1.8f), gpu.Solid(active ? theme::GoldOnOled : theme::TextOnOledMuted), 1.2f);
        if (active) {
            ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y + 2.0f), 8.0f, 5.0f),
                             gpu.Solid(Rgba(218, 178, 92, 0.34f)), 1.0f);
        }
        float tx = is_left ? (x - 19.0f) : (x + 7.0f);
        gpu.DrawTextEllipsis(is_left ? L"L" : L"R", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(tx, y - 7.0f, tx + 12.0f, y + 7.0f),
                             active ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    draw_spk(lx, ly, true);
    draw_spk(rx, ry, false);

    // Listener head + nose + ears
    float hr = 7.2f;
    D2D1_COLOR_F hcol = active ? theme::GoldOnOled : theme::TextOnOledMuted;
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - hr * 0.95f), 2.4f, 3.0f), gpu.Solid(hcol));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), hr, hr), gpu.Solid(lm ? Rgba(244, 248, 255) : Rgba(24, 32, 46)));
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), hr, hr), gpu.Solid(hcol), 1.3f);
    D2D1_COLOR_F ear = active ? (std::fabs(s.spatial_pinna_fit) > 0.5 ? theme::IceBlue : theme::GoldOnOled) : theme::TextOnOledMuted;
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - hr - 1.2f, cy), 1.8f, 3.4f), gpu.Solid(ear));
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + hr + 1.2f, cy), 1.8f, 3.4f), gpu.Solid(ear));

    // Telemetry corner badges
    bool is_ext = (s.spatial_hrtf == "external" && !s.spatial_brir_path.empty());
    std::wstring hrtf_lbl = (s.spatial_hrtf == "ku100") ? L"KU100"
                          : (s.spatial_hrtf == "warm") ? L"WARM"
                          : (is_ext ? L"BRIR WAV" : L"KEMAR");
    gpu.DrawTextEllipsis(active ? (is_ext ? L"2×2 BRIR" : L"FP64 LIVE") : L"BYPASS",
                         gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + 8.0f, r.top + 4.0f, cx, r.top + 20.0f),
                         active ? Rgba(52, 211, 153) : theme::TextOnOledMuted);
    wchar_t ab[24];
    if (active) std::swprintf(ab, 24, L"±%.0f°", s.spatial_angle_deg);
    else std::swprintf(ab, 24, L"OFF");
    gpu.DrawTextEllipsis(ab, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(cx, r.top + 4.0f, r.right - 8.0f, r.top + 20.0f),
                         active ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);

    gpu.DrawTextEllipsis(hrtf_lbl, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + 8.0f, r.bottom - 18.0f, cx, r.bottom - 3.0f),
                         active ? theme::TextOnOledSecondary : theme::TextOnOledMuted);
    wchar_t rb[32];
    if (active) std::swprintf(rb, 32, L"360° %.0f%%", s.spatial_ambience);
    else std::swprintf(rb, 32, L"%ls", japanese ? L"クリックでON" : L"Click to ON");
    gpu.DrawTextEllipsis(rb, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(cx - 10.0f, r.bottom - 18.0f, r.right - 8.0f, r.bottom - 3.0f),
                         active ? Rgba(122, 178, 245) : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);

    ctx->PopAxisAlignedClip();
    D2D1_COLOR_F bcol = active ? (hovered ? theme::GoldBright : D2D1::ColorF(theme::Gold.r, theme::Gold.g, theme::Gold.b, 0.50f))
                               : (hovered ? theme::BorderControl : theme::BorderOled);
    ctx->DrawRoundedRectangle(rr, gpu.Solid(bcol), 1.0f);
}

// Coordinate conversion for the Interactive PEQ Graph (20 Hz .. 20 kHz log, -18 .. +18 dB)
inline float FreqToGraphX(double hz, const D2D1_RECT_F& plot) {
    double norm = std::log10(std::clamp(hz, 20.0, 20000.0) / 20.0) / 3.0; // log10(1000) == 3
    return plot.left + static_cast<float>(norm) * theme::RectW(plot);
}
inline double GraphXToFreq(float x, const D2D1_RECT_F& plot) {
    double norm = std::clamp(static_cast<double>((x - plot.left) / std::max(1.0f, theme::RectW(plot))), 0.0, 1.0);
    return 20.0 * std::pow(1000.0, norm);
}
inline float DbToGraphY(double db, const D2D1_RECT_F& plot) {
    double norm = (18.0 - std::clamp(db, -18.0, 18.0)) / 36.0;
    return plot.top + static_cast<float>(norm) * theme::RectH(plot);
}
inline double GraphYToDb(float y, const D2D1_RECT_F& plot) {
    double norm = std::clamp(static_cast<double>((y - plot.top) / std::max(1.0f, theme::RectH(plot))), 0.0, 1.0);
    return 18.0 - norm * 36.0;
}

inline D2D1_RECT_F PeqPlotInnerRect(const D2D1_RECT_F& r) {
    return D2D1::RectF(r.left + 38.0f, r.top + 12.0f, r.right - 22.0f, r.bottom - 20.0f);
}

// GPU-rendered 12-band Parametric EQ Frequency Response Graph OLED
inline void DrawPeqGraphOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const PreDspSettings& dsp, int selected_band, int hover_band, int dragging_band) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 8.0f, 8.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgOled));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(theme::BorderOled), 1.0f);

    D2D1_RECT_F plot = PeqPlotInnerRect(r);
    if (theme::RectW(plot) < 60.0f || theme::RectH(plot) < 40.0f) return;

    // Horizontal dB grid (+18, +12, +6, 0, -6, -12, -18)
    bool lm = theme::IsLightMode();
    for (int db : { 18, 12, 6, 0, -6, -12, -18 }) {
        float y = DbToGraphY(db, plot);
        bool zero = (db == 0);
        D2D1_COLOR_F gc = lm
            ? (zero ? Rgba(150, 170, 200, 0.65f) : Rgba(192, 206, 228, 0.48f))
            : (zero ? Rgba(120, 140, 175, 0.35f) : Rgba(42, 54, 76, 0.42f));
        ctx->DrawLine(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), gpu.Solid(gc), zero ? 1.1f : 0.8f);
        if (db == 12 || db == 6 || db == 0 || db == -6 || db == -12) {
            wchar_t lb[16];
            std::swprintf(lb, 16, L"%+d", db);
            gpu.DrawTextEllipsis(db == 0 ? L"0" : lb, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(r.left + 2.0f, y - 7.0f, plot.left - 4.0f, y + 7.0f),
                                 zero ? theme::TextOnOledSecondary : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    }

    // Vertical log frequency grid
    static const std::pair<double, const wchar_t*> kFGrid[] = {
        { 30, L"30" }, { 60, L"60" }, { 125, L"125" }, { 250, L"250" }, { 500, L"500" },
        { 1000, L"1k" }, { 2000, L"2k" }, { 4000, L"4k" }, { 8000, L"8k" }, { 16000, L"16k" }
    };
    for (auto [hz, lbl] : kFGrid) {
        float x = FreqToGraphX(hz, plot);
        ctx->DrawLine(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom),
                      gpu.Solid(lm ? Rgba(192, 206, 228, 0.45f) : Rgba(42, 54, 76, 0.38f)), 0.8f);
        gpu.DrawTextEllipsis(lbl, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(x - 16.0f, plot.bottom + 2.0f, x + 16.0f, r.bottom - 1.0f),
                             theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Evaluate composite & selected band response across 160 points
    const auto& slot = dsp.ActiveSlot();
    constexpr int N = 160;
    std::vector<double> freqs(N), total(N), sel(N);
    for (int i = 0; i < N; ++i) {
        freqs[static_cast<size_t>(i)] = 20.0 * std::pow(1000.0, static_cast<double>(i) / static_cast<double>(N - 1));
    }
    slot.EvaluateCurve(freqs, total, sel, selected_band);

    ctx->PushAxisAlignedClip(D2D1::RectF(plot.left - 12.0f, plot.top - 10.0f, plot.right + 12.0f, plot.bottom + 10.0f),
                             D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float y0 = DbToGraphY(0.0, plot);
    bool peq_on = dsp.peq_enabled;

    // Selected band soft highlight curve
    if (selected_band >= 0 && selected_band < PeqPresetSlot::kBandCount &&
        slot.bands[static_cast<size_t>(selected_band)].enabled) {
        D2D1_COLOR_F sc = peq_on ? Rgba(122, 178, 245, 0.55f) : Rgba(122, 178, 245, 0.25f);
        D2D1_POINT_2F prev{};
        for (int i = 0; i < N; ++i) {
            D2D1_POINT_2F pt{ FreqToGraphX(freqs[static_cast<size_t>(i)], plot),
                              DbToGraphY(sel[static_cast<size_t>(i)], plot) };
            if (i > 0) ctx->DrawLine(prev, pt, gpu.Solid(sc), 1.4f);
            prev = pt;
        }
    }

    // Composite response fill (vertical columns to 0 dB line) + glowing gold stroke
    D2D1_COLOR_F fill_c = peq_on ? Rgba(212, 176, 108, 0.14f) : Rgba(120, 136, 160, 0.08f);
    D2D1_COLOR_F line_c = peq_on ? theme::GoldOnOled : theme::TextOnOledMuted;
    D2D1_POINT_2F prev{};
    for (int i = 0; i < N; ++i) {
        float x = FreqToGraphX(freqs[static_cast<size_t>(i)], plot);
        float y = DbToGraphY(total[static_cast<size_t>(i)], plot);
        if (i > 0) {
            float dx = x - prev.x;
            float my = (y + prev.y) * 0.5f;
            if (std::fabs(my - y0) > 0.5f) {
                ctx->FillRectangle(D2D1::RectF(prev.x, std::min(my, y0), prev.x + dx + 0.6f, std::max(my, y0)),
                                   gpu.Solid(fill_c));
            }
            if (peq_on) ctx->DrawLine(prev, D2D1::Point2F(x, y), gpu.Solid(Rgba(212, 176, 108, 0.26f)), 5.0f);
            ctx->DrawLine(prev, D2D1::Point2F(x, y), gpu.Solid(line_c), 2.0f);
        }
        prev = D2D1::Point2F(x, y);
    }

    // Interactive numbered band control nodes (1..12)
    for (int i = 0; i < PeqPresetSlot::kBandCount; ++i) {
        const auto& b = slot.bands[static_cast<size_t>(i)];
        float nx = FreqToGraphX(b.freq_hz, plot);
        float ny = DbToGraphY((b.type == "LP" || b.type == "HP") ? 0.0 : b.gain_db, plot);
        bool is_sel = (i == selected_band);
        bool is_hov = (i == hover_band || i == dragging_band);
        float nr = (is_sel || is_hov) ? 9.5f : 7.8f;

        D2D1_COLOR_F bg = lm
            ? (!b.enabled ? Rgba(242, 246, 252, 0.92f) : (is_sel ? Rgba(230, 192, 108) : Rgba(255, 255, 255, 0.96f)))
            : (!b.enabled ? Rgba(22, 28, 38, 0.85f)    : (is_sel ? Rgba(212, 176, 108) : Rgba(28, 38, 54, 0.95f)));
        D2D1_COLOR_F bdr = lm
            ? (!b.enabled ? Rgba(188, 200, 220) : (is_sel ? theme::GoldBright : (peq_on ? theme::IceBlue : theme::TextOnOledMuted)))
            : (!b.enabled ? Rgba(74, 86, 106)   : (is_sel ? theme::GoldOnOled : (peq_on ? Rgba(122, 178, 245) : theme::TextOnOledSecondary)));
        D2D1_COLOR_F fg = (!b.enabled) ? theme::TextOnOledMuted
                        : (is_sel ? (lm ? Rgba(42, 32, 14) : Rgba(12, 16, 22)) : theme::TextOnOledPrimary);

        if (is_sel && b.enabled) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr + 3.5f, nr + 3.5f),
                             gpu.Solid(Rgba(212, 176, 108, 0.28f)));
        }
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr, nr), gpu.Solid(bg));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr, nr), gpu.Solid(bdr), is_sel ? 1.6f : 1.1f);
        gpu.DrawTextEllipsis(std::to_wstring(i + 1), gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(nx - 10.0f, ny - 8.0f, nx + 10.0f, ny + 8.0f),
                             fg, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ctx->PopAxisAlignedClip();
}

} // namespace peqdsp
} // namespace aurallis
