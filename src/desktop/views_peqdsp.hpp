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

// Recessed Obsidian OLED Soundstage Visualizer (Single-Accent Champagne Gold Discipline)
inline void DrawSpatialStageOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                                 const PreDspSettings& s, bool hovered, bool japanese) {
    float w = theme::RectW(r);
    float h = theme::RectH(r);
    if (w < 60.0f || h < 50.0f) return;

    bool active = s.HasActiveSpatial();
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 12.0f, 12.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgOled));

    ctx->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float cx = r.left + w * 0.50f;
    float cy = r.top + h * 0.68f;
    float max_r = std::min(w * 0.39f, h * 0.56f);
    float mix_f = active ? static_cast<float>(std::clamp(s.spatial_mix / 100.0, 0.25, 1.0)) : 0.0f;
    float room_n = static_cast<float>(s.spatial_room / 100.0);
    float depth_n = static_cast<float>(s.spatial_depth / 100.0);
    float amb_n = static_cast<float>(s.spatial_ambience / 100.0);

    // Subtle monochrome acoustic distance rings
    D2D1_COLOR_F ring_c = active ? Rgba(255, 255, 255, 0.085f) : Rgba(255, 255, 255, 0.045f);
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), max_r * 0.54f, max_r * 0.54f), gpu.Solid(ring_c), 0.9f);
    ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), max_r * 0.94f, max_r * 0.94f), gpu.Solid(ring_c), 0.9f);

    // Virtual room boundary (neutral subtle hairline, no green neon)
    float rw = std::min(w - 24.0f, std::max(max_r * 2.1f, w * (0.58f + 0.20f * room_n)));
    float rh = std::min(h - 18.0f, max_r * (1.28f + 0.20f * room_n));
    D2D1_RECT_F room_r = D2D1::RectF(cx - rw * 0.5f, std::max(r.top + 8.0f, cy - rh * 0.72f),
                                     cx + rw * 0.5f, std::max(r.top + 8.0f, cy - rh * 0.72f) + rh);
    D2D1_COLOR_F rm_c = (active && room_n > 0.02f)
        ? Rgba(214, 180, 108, 0.14f + 0.16f * room_n * mix_f)
        : Rgba(255, 255, 255, 0.05f);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(room_r, 6.0f, 6.0f), gpu.Solid(rm_c), 0.9f);

    // Stage 2: 360° Ambience subtle warm champagne halo (zero blue neon)
    if (active && amb_n > 0.01f) {
        float halo_r = max_r * (0.68f + 0.38f * amb_n);
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), halo_r, halo_r * 0.80f),
                         gpu.Solid(Rgba(214, 180, 108, 0.08f * amb_n * mix_f)));
        constexpr float kSurAngles[4] = { -105.0f, 105.0f, -145.0f, 145.0f };
        for (int i = 0; i < 4; ++i) {
            float rad = kSurAngles[i] * widgets::kPi / 180.0f;
            float sr = max_r * (i < 2 ? 0.84f : 0.62f);
            float sx = cx + std::sin(rad) * sr;
            float sy = cy - std::cos(rad) * sr * 0.72f;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), 2.3f, 2.3f),
                             gpu.Solid(Rgba(214, 180, 108, 0.45f * amb_n * mix_f)));
        }
    }

    // Virtual L/R speakers
    float ang_rad = static_cast<float>(std::clamp(s.spatial_angle_deg, 15.0, 55.0) * widgets::kPi / 180.0);
    float spk_d = max_r * (0.62f + 0.34f * depth_n);
    float lx = cx - std::sin(ang_rad) * spk_d;
    float ly = cy - std::cos(ang_rad) * spk_d;
    float rx = cx + std::sin(ang_rad) * spk_d;
    float ry = ly;

    // Early reflection rays (restrained champagne hairline)
    if (active && room_n > 0.04f) {
        float ref_y = (ly + cy) * 0.48f;
        D2D1_COLOR_F ray_c = Rgba(245, 245, 247, 0.08f + 0.10f * room_n * mix_f);
        ctx->DrawLine(D2D1::Point2F(lx, ly), D2D1::Point2F(room_r.left + 2.0f, ref_y), gpu.Solid(ray_c), 0.9f);
        ctx->DrawLine(D2D1::Point2F(room_r.left + 2.0f, ref_y), D2D1::Point2F(cx, cy), gpu.Solid(ray_c), 0.9f);
        ctx->DrawLine(D2D1::Point2F(rx, ry), D2D1::Point2F(room_r.right - 2.0f, ref_y), gpu.Solid(ray_c), 0.9f);
        ctx->DrawLine(D2D1::Point2F(room_r.right - 2.0f, ref_y), D2D1::Point2F(cx, cy), gpu.Solid(ray_c), 0.9f);
    }

    // Direct acoustic beams (single accent: Champagne Gold)
    D2D1_COLOR_F beam_c = active ? Rgba(214, 180, 108, 0.48f * mix_f)
                                 : Rgba(255, 255, 255, 0.12f);
    ctx->DrawLine(D2D1::Point2F(lx, ly), D2D1::Point2F(cx, cy), gpu.Solid(beam_c), 1.3f);
    ctx->DrawLine(D2D1::Point2F(rx, ry), D2D1::Point2F(cx, cy), gpu.Solid(beam_c), 1.3f);

    // Clean precision speaker dots + L/R labels
    auto draw_spk = [&](float x, float y, bool is_left) {
        if (active) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 8.5f, 8.5f),
                             gpu.Solid(Rgba(214, 180, 108, 0.20f)));
        }
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 4.8f, 4.8f),
                         gpu.Solid(active ? theme::GoldOnOled : theme::TextOnOledMuted));
        float tx = is_left ? (x - 19.0f) : (x + 7.0f);
        gpu.DrawTextEllipsis(is_left ? L"L" : L"R", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(tx, y - 7.0f, tx + 12.0f, y + 7.0f),
                             active ? theme::TextOnOledSecondary : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    };
    draw_spk(lx, ly, true);
    draw_spk(rx, ry, false);

    // Minimalist Listener Head (Crisp Apple White)
    float hr = 6.8f;
    D2D1_COLOR_F hcol = active ? theme::TextOnOledPrimary : theme::TextOnOledMuted;
    ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), hr, hr), gpu.Solid(hcol));

    // Telemetry corner labels
    bool is_ext = (s.spatial_hrtf == "external" && !s.spatial_brir_path.empty());
    std::wstring hrtf_lbl = (s.spatial_hrtf == "ku100") ? L"KU100"
                          : (s.spatial_hrtf == "warm") ? L"WARM"
                          : (is_ext ? L"BRIR WAV" : L"KEMAR");
    gpu.DrawTextEllipsis(active ? (is_ext ? L"2×2 BRIR" : L"FP64 LIVE") : L"BYPASS",
                         gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + 10.0f, r.top + 6.0f, cx, r.top + 22.0f),
                         active ? theme::TextOnOledSecondary : theme::TextOnOledMuted);
    wchar_t ab[32];
    if (active) std::swprintf(ab, 32, L"±%.0f° · %.0f%%", s.spatial_angle_deg, s.spatial_ambience);
    else std::swprintf(ab, 32, L"OFF");
    gpu.DrawTextEllipsis(ab, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(cx - 10.0f, r.top + 6.0f, r.right - 10.0f, r.top + 22.0f),
                         active ? theme::GoldOnOled : theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);

    gpu.DrawTextEllipsis(hrtf_lbl, gpu.Fonts().mono_small.Get(),
                         D2D1::RectF(r.left + 10.0f, r.bottom - 20.0f, cx, r.bottom - 4.0f),
                         theme::TextOnOledMuted);
    if (!active) {
        gpu.DrawTextEllipsis(japanese ? L"クリックでON" : L"Click to ON", gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(cx - 10.0f, r.bottom - 20.0f, r.right - 10.0f, r.bottom - 4.0f),
                             theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    ctx->PopAxisAlignedClip();
    D2D1_COLOR_F bcol = hovered ? theme::BorderFocus : Rgba(255, 255, 255, 0.055f);
    ctx->DrawRoundedRectangle(rr, gpu.Solid(bcol), 0.9f);
}

// Coordinate conversion for the Interactive PEQ Graph (20 Hz .. 20 kHz log, -18 .. +18 dB)
inline float FreqToGraphX(double hz, const D2D1_RECT_F& plot) {
    double norm = std::log10(std::clamp(hz, 20.0, 20000.0) / 20.0) / 3.0;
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
    return D2D1::RectF(r.left + 38.0f, r.top + 12.0f, r.right - 20.0f, r.bottom - 20.0f);
}

// Recessed Dark Obsidian OLED 12-Band PEQ Frequency Response Graph (Single-Accent Champagne Gold)
inline void DrawPeqGraphOled(GpuContext& gpu, ID2D1DeviceContext* ctx, const D2D1_RECT_F& r,
                             const PreDspSettings& dsp, int selected_band, int hover_band, int dragging_band) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f), 12.0f, 12.0f);
    ctx->FillRoundedRectangle(rr, gpu.Solid(theme::BgOled));
    ctx->DrawRoundedRectangle(rr, gpu.Solid(Rgba(255, 255, 255, 0.055f)), 0.9f);

    D2D1_RECT_F plot = PeqPlotInnerRect(r);
    if (theme::RectW(plot) < 60.0f || theme::RectH(plot) < 40.0f) return;

    // Horizontal dB grid
    for (int db : { 18, 12, 6, 0, -6, -12, -18 }) {
        float y = DbToGraphY(db, plot);
        bool zero = (db == 0);
        D2D1_COLOR_F gc = zero ? Rgba(255, 255, 255, 0.12f) : Rgba(255, 255, 255, 0.05f);
        ctx->DrawLine(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), gpu.Solid(gc), zero ? 1.0f : 0.75f);
        if (db == 12 || db == 6 || db == 0 || db == -6 || db == -12) {
            wchar_t lb[16];
            std::swprintf(lb, 16, L"%+d", db);
            gpu.DrawTextEllipsis(db == 0 ? L"0" : lb, gpu.Fonts().mono_small.Get(),
                                 D2D1::RectF(r.left + 2.0f, y - 7.0f, plot.left - 5.0f, y + 7.0f),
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
                      gpu.Solid(Rgba(255, 255, 255, 0.048f)), 0.75f);
        gpu.DrawTextEllipsis(lbl, gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(x - 16.0f, plot.bottom + 2.0f, x + 16.0f, r.bottom - 1.0f),
                             theme::TextOnOledMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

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

    // Subtle selected band curve preview (neutral ivory, never neon blue)
    if (selected_band >= 0 && selected_band < PeqPresetSlot::kBandCount &&
        slot.bands[static_cast<size_t>(selected_band)].enabled) {
        D2D1_COLOR_F sc = peq_on ? Rgba(245, 245, 247, 0.28f) : Rgba(245, 245, 247, 0.14f);
        D2D1_POINT_2F prev{};
        for (int i = 0; i < N; ++i) {
            D2D1_POINT_2F pt{ FreqToGraphX(freqs[static_cast<size_t>(i)], plot),
                              DbToGraphY(sel[static_cast<size_t>(i)], plot) };
            if (i > 0) ctx->DrawLine(prev, pt, gpu.Solid(sc), 1.2f);
            prev = pt;
        }
    }

    // Composite response fill + crisp Champagne Gold stroke
    D2D1_COLOR_F fill_c = peq_on ? Rgba(214, 180, 108, 0.14f) : Rgba(160, 160, 170, 0.06f);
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
            ctx->DrawLine(prev, D2D1::Point2F(x, y), gpu.Solid(line_c), 2.1f);
        }
        prev = D2D1::Point2F(x, y);
    }

    // Single-Accent Band Control Nodes (1..12)
    for (int i = 0; i < PeqPresetSlot::kBandCount; ++i) {
        const auto& b = slot.bands[static_cast<size_t>(i)];
        float nx = FreqToGraphX(b.freq_hz, plot);
        float ny = DbToGraphY((b.type == "LP" || b.type == "HP") ? 0.0 : b.gain_db, plot);
        bool is_sel = (i == selected_band);
        bool is_hov = (i == hover_band || i == dragging_band);
        float nr = (is_sel || is_hov) ? 9.0f : 7.2f;

        D2D1_COLOR_F bg = !b.enabled ? Rgba(24, 24, 27, 0.92f)
                        : (is_sel ? Rgba(214, 180, 108) : Rgba(46, 46, 53, 0.96f));
        D2D1_COLOR_F bdr = !b.enabled ? Rgba(245, 245, 247, 0.18f)
                         : (is_sel ? Rgba(255, 246, 220) : (peq_on ? Rgba(214, 180, 108, 0.65f) : Rgba(154, 154, 163, 0.5f)));
        D2D1_COLOR_F fg = !b.enabled ? theme::TextOnOledMuted
                        : (is_sel ? Rgba(13, 13, 15) : theme::TextOnOledPrimary);

        if (is_sel && b.enabled) {
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr + 3.2f, nr + 3.2f),
                             gpu.Solid(Rgba(214, 180, 108, 0.24f)));
        }
        ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr, nr), gpu.Solid(bg));
        ctx->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(nx, ny), nr, nr), gpu.Solid(bdr), is_sel ? 1.5f : 1.0f);
        gpu.DrawTextEllipsis(std::to_wstring(i + 1), gpu.Fonts().mono_small.Get(),
                             D2D1::RectF(nx - 10.0f, ny - 8.0f, nx + 10.0f, ny + 8.0f),
                             fg, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    ctx->PopAxisAlignedClip();
}

} // namespace peqdsp
} // namespace aurallis
