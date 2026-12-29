#pragma once

#include <d2d1_1.h>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <string>

namespace aurallis {

constexpr D2D1_COLOR_F Rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1_COLOR_F{ r / 255.0f, g / 255.0f, b / 255.0f, a };
}

namespace theme {

inline bool g_light_mode = false;
inline bool IsLightMode() { return g_light_mode; }

// Canonical DESIGN.md Palette:
// Obsidian Studio Dark (achromatic neutral charcoal, zero blue slate)
// & Apple Porcelain Light (clean porcelain gray + crisp white cards + dark OLED instruments)
inline D2D1_COLOR_F BgChassis     = Rgba(13, 13, 15);
inline D2D1_COLOR_F BgSidebar     = Rgba(18, 18, 21);
inline D2D1_COLOR_F BgHeader      = Rgba(18, 18, 21);
inline D2D1_COLOR_F BgCard        = Rgba(22, 22, 25);
inline D2D1_COLOR_F BgCardHover   = Rgba(28, 28, 32);
inline D2D1_COLOR_F BgSubCard     = Rgba(30, 30, 34);
inline D2D1_COLOR_F BgOled        = Rgba(9, 9, 11);
inline D2D1_COLOR_F BgList        = Rgba(18, 18, 21);
inline D2D1_COLOR_F BgControl     = Rgba(38, 38, 43);
inline D2D1_COLOR_F BgControlHov  = Rgba(48, 48, 54);
inline D2D1_COLOR_F BgControlAct  = Rgba(58, 58, 66);
inline D2D1_COLOR_F BgControlDis  = Rgba(24, 24, 28);
inline D2D1_COLOR_F BgPopup       = Rgba(26, 26, 30);

inline D2D1_COLOR_F BorderHairline    = Rgba(255, 255, 255, 0.065f);
inline D2D1_COLOR_F BorderHairlineTop = Rgba(255, 255, 255, 0.085f);
inline D2D1_COLOR_F BorderFocus       = Rgba(214, 180, 108, 0.55f);
inline D2D1_COLOR_F BorderSubtle      = Rgba(255, 255, 255, 0.055f);
inline D2D1_COLOR_F BorderControl     = Rgba(255, 255, 255, 0.09f);
inline D2D1_COLOR_F BorderOled        = Rgba(255, 255, 255, 0.06f);
inline D2D1_COLOR_F BorderList        = Rgba(255, 255, 255, 0.05f);

inline D2D1_COLOR_F TextPrimary   = Rgba(245, 245, 247);
inline D2D1_COLOR_F TextSecondary = Rgba(154, 154, 163);
inline D2D1_COLOR_F TextMuted     = Rgba(99, 99, 107);
inline D2D1_COLOR_F TextDisabled  = Rgba(69, 69, 76);

// Always-crisp text & champagne gold for dark recessed OLED instrument windows (both Dark & Light modes)
inline D2D1_COLOR_F TextOnOledPrimary   = Rgba(245, 245, 247);
inline D2D1_COLOR_F TextOnOledSecondary = Rgba(154, 154, 163);
inline D2D1_COLOR_F TextOnOledMuted     = Rgba(110, 110, 120);
inline D2D1_COLOR_F GoldOnOled          = Rgba(234, 208, 150);

// Single Primary Accent: Champagne Gold
inline D2D1_COLOR_F Gold          = Rgba(214, 180, 108);
inline D2D1_COLOR_F GoldBright    = Rgba(234, 208, 150);
inline D2D1_COLOR_F GoldDim       = Rgba(214, 180, 108, 0.45f);
inline D2D1_COLOR_F GoldDarkBg    = Rgba(214, 180, 108, 0.14f);

// Strictly Scoped Semantic Colors (Active dot / Safe meter / Warn / Clip only)
inline D2D1_COLOR_F Emerald       = Rgba(52, 211, 153);
inline D2D1_COLOR_F EmeraldBg     = Rgba(52, 211, 153, 0.12f);
inline D2D1_COLOR_F EmeraldBorder = Rgba(52, 211, 153, 0.34f);

inline D2D1_COLOR_F Amber         = Rgba(245, 158, 11);
inline D2D1_COLOR_F AmberBg       = Rgba(245, 158, 11, 0.13f);
inline D2D1_COLOR_F AmberBorder   = Rgba(245, 158, 11, 0.34f);

inline D2D1_COLOR_F CoralRed      = Rgba(240, 82, 82);
inline D2D1_COLOR_F CoralRedBg    = Rgba(240, 82, 82, 0.14f);
inline D2D1_COLOR_F CoralRedBdr   = Rgba(240, 82, 82, 0.36f);

// Restrained secondary technical neutral (never used for rainbow knob decoration)
inline D2D1_COLOR_F IceBlue       = Rgba(154, 154, 163);
inline D2D1_COLOR_F IceBlueBg     = Rgba(255, 255, 255, 0.06f);
inline D2D1_COLOR_F IceBlueBorder = Rgba(255, 255, 255, 0.14f);

inline D2D1_COLOR_F KnobArcNeutral = Rgba(245, 245, 247, 0.78f);
inline D2D1_COLOR_F KnobTrack     = Rgba(255, 255, 255, 0.09f);
inline D2D1_COLOR_F KnobBody      = Rgba(34, 34, 40);
inline D2D1_COLOR_F KnobBodyHov   = Rgba(42, 42, 49);
inline D2D1_COLOR_F KnobBodyDrag  = Rgba(50, 50, 58);
inline D2D1_COLOR_F ToggleRowBg   = Rgba(30, 30, 34, 0.96f);
inline D2D1_COLOR_F ToggleRowDis  = Rgba(22, 22, 26, 0.72f);
inline D2D1_COLOR_F ToggleOffTrk  = Rgba(56, 56, 64);

inline void ApplyTheme(bool light) {
    g_light_mode = light;
    if (!light) {
        BgChassis     = Rgba(13, 13, 15);
        BgSidebar     = Rgba(18, 18, 21);
        BgHeader      = Rgba(18, 18, 21);
        BgCard        = Rgba(22, 22, 25);
        BgCardHover   = Rgba(28, 28, 32);
        BgSubCard     = Rgba(30, 30, 34);
        BgOled        = Rgba(9, 9, 11);
        BgList        = Rgba(18, 18, 21);
        BgControl     = Rgba(38, 38, 43);
        BgControlHov  = Rgba(48, 48, 54);
        BgControlAct  = Rgba(58, 58, 66);
        BgControlDis  = Rgba(24, 24, 28);
        BgPopup       = Rgba(26, 26, 30);

        BorderHairline    = Rgba(255, 255, 255, 0.065f);
        BorderHairlineTop = Rgba(255, 255, 255, 0.085f);
        BorderFocus       = Rgba(214, 180, 108, 0.55f);
        BorderSubtle      = Rgba(255, 255, 255, 0.055f);
        BorderControl     = Rgba(255, 255, 255, 0.09f);
        BorderOled        = Rgba(255, 255, 255, 0.06f);
        BorderList        = Rgba(255, 255, 255, 0.05f);

        TextPrimary   = Rgba(245, 245, 247);
        TextSecondary = Rgba(154, 154, 163);
        TextMuted     = Rgba(99, 99, 107);
        TextDisabled  = Rgba(69, 69, 76);

        TextOnOledPrimary   = Rgba(245, 245, 247);
        TextOnOledSecondary = Rgba(154, 154, 163);
        TextOnOledMuted     = Rgba(110, 110, 120);
        GoldOnOled          = Rgba(234, 208, 150);

        Gold          = Rgba(214, 180, 108);
        GoldBright    = Rgba(234, 208, 150);
        GoldDim       = Rgba(214, 180, 108, 0.45f);
        GoldDarkBg    = Rgba(214, 180, 108, 0.14f);

        Emerald       = Rgba(52, 211, 153);
        EmeraldBg     = Rgba(52, 211, 153, 0.12f);
        EmeraldBorder = Rgba(52, 211, 153, 0.34f);

        Amber         = Rgba(245, 158, 11);
        AmberBg       = Rgba(245, 158, 11, 0.13f);
        AmberBorder   = Rgba(245, 158, 11, 0.34f);

        CoralRed      = Rgba(240, 82, 82);
        CoralRedBg    = Rgba(240, 82, 82, 0.14f);
        CoralRedBdr   = Rgba(240, 82, 82, 0.36f);

        IceBlue       = Rgba(154, 154, 163);
        IceBlueBg     = Rgba(255, 255, 255, 0.06f);
        IceBlueBorder = Rgba(255, 255, 255, 0.14f);

        KnobArcNeutral = Rgba(245, 245, 247, 0.78f);
        KnobTrack     = Rgba(255, 255, 255, 0.09f);
        KnobBody      = Rgba(34, 34, 40);
        KnobBodyHov   = Rgba(42, 42, 49);
        KnobBodyDrag  = Rgba(50, 50, 58);
        ToggleRowBg   = Rgba(30, 30, 34, 0.96f);
        ToggleRowDis  = Rgba(22, 22, 26, 0.72f);
        ToggleOffTrk  = Rgba(56, 56, 64);
    } else {
        // Airy Sky-Mist Frosted-Glass Light Palette (Unified with Aurallis Core Android AurallisBackdrop)
        BgChassis     = Rgba(232, 242, 253);
        BgSidebar     = Rgba(255, 255, 255, 0.56f);
        BgHeader      = Rgba(255, 255, 255, 0.74f);
        BgCard        = Rgba(255, 255, 255, 0.74f);
        BgCardHover   = Rgba(255, 255, 255, 0.90f);
        BgSubCard     = Rgba(214, 230, 250, 0.62f);
        BgOled        = Rgba(17, 19, 24);
        BgList        = Rgba(255, 255, 255, 0.62f);
        BgControl     = Rgba(255, 255, 255, 0.86f);
        BgControlHov  = Rgba(240, 247, 255, 0.98f);
        BgControlAct  = Rgba(226, 239, 254, 0.98f);
        BgControlDis  = Rgba(236, 242, 250, 0.68f);
        BgPopup       = Rgba(252, 254, 255, 0.98f);

        BorderHairline    = Rgba(176, 198, 228, 0.74f);
        BorderHairlineTop = Rgba(255, 255, 255, 0.96f);
        BorderFocus       = Rgba(201, 146, 40, 0.68f);
        BorderSubtle      = Rgba(182, 202, 230, 0.72f);
        BorderControl     = Rgba(158, 184, 218, 0.86f);
        BorderOled        = Rgba(176, 198, 228, 0.80f);
        BorderList        = Rgba(182, 202, 230, 0.70f);

        TextPrimary   = Rgba(28, 38, 56);
        TextSecondary = Rgba(78, 94, 120);
        TextMuted     = Rgba(120, 137, 166);
        TextDisabled  = Rgba(164, 176, 196);

        TextOnOledPrimary   = Rgba(245, 245, 247);
        TextOnOledSecondary = Rgba(164, 168, 180);
        TextOnOledMuted     = Rgba(116, 122, 136);
        GoldOnOled          = Rgba(234, 208, 150);

        Gold          = Rgba(201, 146, 40);
        GoldBright    = Rgba(179, 124, 20);
        GoldDim       = Rgba(201, 146, 40, 0.45f);
        GoldDarkBg    = Rgba(236, 192, 88, 0.22f);

        Emerald       = Rgba(28, 150, 108);
        EmeraldBg     = Rgba(42, 170, 124, 0.14f);
        EmeraldBorder = Rgba(42, 170, 124, 0.42f);

        Amber         = Rgba(212, 132, 24);
        AmberBg       = Rgba(232, 162, 59, 0.14f);
        AmberBorder   = Rgba(232, 162, 59, 0.42f);

        CoralRed      = Rgba(217, 72, 82);
        CoralRedBg    = Rgba(224, 82, 89, 0.14f);
        CoralRedBdr   = Rgba(224, 82, 89, 0.38f);

        IceBlue       = Rgba(75, 150, 232);
        IceBlueBg     = Rgba(75, 150, 232, 0.12f);
        IceBlueBorder = Rgba(75, 150, 232, 0.36f);

        KnobArcNeutral = Rgba(28, 38, 56, 0.78f);
        KnobTrack     = Rgba(160, 184, 216, 0.55f);
        KnobBody      = Rgba(252, 253, 255);
        KnobBodyHov   = Rgba(255, 255, 255);
        KnobBodyDrag  = Rgba(240, 247, 255);
        ToggleRowBg   = Rgba(255, 255, 255, 0.68f);
        ToggleRowDis  = Rgba(238, 244, 252, 0.58f);
        ToggleOffTrk  = Rgba(168, 188, 216, 0.84f);
    }
}

inline bool PtInRectF(float x, float y, const D2D1_RECT_F& r) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

inline float RectW(const D2D1_RECT_F& r) { return std::max(0.0f, r.right - r.left); }
inline float RectH(const D2D1_RECT_F& r) { return std::max(0.0f, r.bottom - r.top); }

inline D2D1_RECT_F PadRect(const D2D1_RECT_F& r, float l, float t, float ri, float b) {
    return D2D1::RectF(r.left + l, r.top + t, r.right - ri, r.bottom - b);
}

inline D2D1_RECT_F PadRect(const D2D1_RECT_F& r, float pad) {
    return PadRect(r, pad, pad, pad, pad);
}

inline bool RectSizeChanged(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return std::fabs(RectW(a) - RectW(b)) > 0.25f || std::fabs(RectH(a) - RectH(b)) > 0.25f;
}

inline bool RectMoved(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return std::fabs(a.left - b.left) > 0.25f || std::fabs(a.top - b.top) > 0.25f;
}

inline D2D1_RECT_F UnionRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return D2D1::RectF(
        std::min(a.left, b.left),
        std::min(a.top, b.top),
        std::max(a.right, b.right),
        std::max(a.bottom, b.bottom));
}

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

} // namespace theme
} // namespace aurallis
