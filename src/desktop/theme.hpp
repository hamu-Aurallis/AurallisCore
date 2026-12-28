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

// Dynamic palette supporting Obsidian Dark Mode & Airy Sky-Mist Frosted-Glass Light Mode
inline D2D1_COLOR_F BgChassis     = Rgba(11, 14, 19);
inline D2D1_COLOR_F BgHeader      = Rgba(15, 19, 27);
inline D2D1_COLOR_F BgCard        = Rgba(19, 24, 34);
inline D2D1_COLOR_F BgCardHover   = Rgba(24, 30, 43);
inline D2D1_COLOR_F BgSubCard     = Rgba(15, 20, 30);
inline D2D1_COLOR_F BgOled        = Rgba(8, 11, 16);
inline D2D1_COLOR_F BgList        = Rgba(8, 11, 16);
inline D2D1_COLOR_F BgControl     = Rgba(25, 32, 46);
inline D2D1_COLOR_F BgControlHov  = Rgba(33, 42, 60);
inline D2D1_COLOR_F BgControlAct  = Rgba(42, 53, 75);
inline D2D1_COLOR_F BgControlDis  = Rgba(17, 21, 30);
inline D2D1_COLOR_F BgPopup       = Rgba(22, 28, 40);

inline D2D1_COLOR_F BorderSubtle  = Rgba(36, 45, 62);
inline D2D1_COLOR_F BorderControl = Rgba(50, 63, 86);
inline D2D1_COLOR_F BorderOled    = Rgba(30, 40, 56);
inline D2D1_COLOR_F BorderList    = Rgba(30, 40, 56);

inline D2D1_COLOR_F TextPrimary   = Rgba(238, 242, 247);
inline D2D1_COLOR_F TextSecondary = Rgba(154, 168, 190);
inline D2D1_COLOR_F TextMuted     = Rgba(102, 117, 142);
inline D2D1_COLOR_F TextDisabled  = Rgba(84, 96, 116);

// Always-bright text & gold for recessed dark OLED instrument windows (Spectrum / Signal Path / Graphs / Organic)
inline D2D1_COLOR_F TextOnOledPrimary   = Rgba(238, 242, 247);
inline D2D1_COLOR_F TextOnOledSecondary = Rgba(162, 176, 198);
inline D2D1_COLOR_F TextOnOledMuted     = Rgba(110, 125, 150);
inline D2D1_COLOR_F GoldOnOled          = Rgba(236, 206, 146);

inline D2D1_COLOR_F Gold          = Rgba(212, 176, 108);
inline D2D1_COLOR_F GoldBright    = Rgba(236, 206, 146);
inline D2D1_COLOR_F GoldDim       = Rgba(112, 93, 58);
inline D2D1_COLOR_F GoldDarkBg    = Rgba(44, 36, 22);

inline D2D1_COLOR_F Emerald       = Rgba(52, 211, 153);
inline D2D1_COLOR_F EmeraldBg     = Rgba(16, 48, 39);
inline D2D1_COLOR_F EmeraldBorder = Rgba(38, 112, 88);

inline D2D1_COLOR_F Amber         = Rgba(238, 162, 74);
inline D2D1_COLOR_F AmberBg       = Rgba(54, 34, 16);
inline D2D1_COLOR_F AmberBorder   = Rgba(124, 78, 34);

inline D2D1_COLOR_F CoralRed      = Rgba(242, 92, 92);
inline D2D1_COLOR_F CoralRedBg    = Rgba(58, 22, 24);
inline D2D1_COLOR_F CoralRedBdr   = Rgba(136, 48, 52);

inline D2D1_COLOR_F IceBlue       = Rgba(122, 178, 245);
inline D2D1_COLOR_F IceBlueBg     = Rgba(20, 34, 54);
inline D2D1_COLOR_F IceBlueBorder = Rgba(48, 78, 118);

inline D2D1_COLOR_F KnobTrack     = Rgba(26, 33, 47);
inline D2D1_COLOR_F KnobBody      = Rgba(22, 28, 40);
inline D2D1_COLOR_F KnobBodyHov   = Rgba(30, 38, 54);
inline D2D1_COLOR_F KnobBodyDrag  = Rgba(38, 47, 64);
inline D2D1_COLOR_F ToggleRowBg   = Rgba(21, 27, 38, 0.92f);
inline D2D1_COLOR_F ToggleRowDis  = Rgba(16, 20, 28, 0.72f);
inline D2D1_COLOR_F ToggleOffTrk  = Rgba(44, 52, 68);

inline void ApplyTheme(bool light) {
    g_light_mode = light;
    if (!light) {
        BgChassis     = Rgba(11, 14, 19);
        BgHeader      = Rgba(15, 19, 27);
        BgCard        = Rgba(19, 24, 34);
        BgCardHover   = Rgba(24, 30, 43);
        BgSubCard     = Rgba(15, 20, 30);
        BgOled        = Rgba(8, 11, 16);
        BgList        = Rgba(8, 11, 16);
        BgControl     = Rgba(25, 32, 46);
        BgControlHov  = Rgba(33, 42, 60);
        BgControlAct  = Rgba(42, 53, 75);
        BgControlDis  = Rgba(17, 21, 30);
        BgPopup       = Rgba(22, 28, 40);

        BorderSubtle  = Rgba(36, 45, 62);
        BorderControl = Rgba(50, 63, 86);
        BorderOled    = Rgba(30, 40, 56);
        BorderList    = Rgba(30, 40, 56);

        TextPrimary   = Rgba(238, 242, 247);
        TextSecondary = Rgba(154, 168, 190);
        TextMuted     = Rgba(102, 117, 142);
        TextDisabled  = Rgba(84, 96, 116);

        TextOnOledPrimary   = Rgba(238, 242, 247);
        TextOnOledSecondary = Rgba(162, 176, 198);
        TextOnOledMuted     = Rgba(110, 125, 150);
        GoldOnOled          = Rgba(236, 206, 146);

        Gold          = Rgba(212, 176, 108);
        GoldBright    = Rgba(236, 206, 146);
        GoldDim       = Rgba(112, 93, 58);
        GoldDarkBg    = Rgba(44, 36, 22);

        Emerald       = Rgba(52, 211, 153);
        EmeraldBg     = Rgba(16, 48, 39);
        EmeraldBorder = Rgba(38, 112, 88);

        Amber         = Rgba(238, 162, 74);
        AmberBg       = Rgba(54, 34, 16);
        AmberBorder   = Rgba(124, 78, 34);

        CoralRed      = Rgba(242, 92, 92);
        CoralRedBg    = Rgba(58, 22, 24);
        CoralRedBdr   = Rgba(136, 48, 52);

        IceBlue       = Rgba(122, 178, 245);
        IceBlueBg     = Rgba(20, 34, 54);
        IceBlueBorder = Rgba(48, 78, 118);

        KnobTrack     = Rgba(26, 33, 47);
        KnobBody      = Rgba(22, 28, 40);
        KnobBodyHov   = Rgba(30, 38, 54);
        KnobBodyDrag  = Rgba(38, 47, 64);
        ToggleRowBg   = Rgba(21, 27, 38, 0.92f);
        ToggleRowDis  = Rgba(16, 20, 28, 0.72f);
        ToggleOffTrk  = Rgba(44, 52, 68);
    } else {
        // All-Luminous Porcelain & Airy Sky-Mist Frosted-Glass Light Palette
        BgChassis     = Rgba(244, 248, 254);
        BgHeader      = Rgba(255, 255, 255, 0.78f);
        BgCard        = Rgba(255, 255, 255, 0.74f);
        BgCardHover   = Rgba(255, 255, 255, 0.90f);
        BgSubCard     = Rgba(255, 255, 255, 0.66f);
        BgOled        = Rgba(255, 255, 255, 0.86f);   // Unified luminous frosted white for all meters, graphs & visuals!
        BgList        = Rgba(255, 255, 255, 0.62f);
        BgControl     = Rgba(255, 255, 255, 0.84f);
        BgControlHov  = Rgba(244, 249, 255, 0.96f);
        BgControlAct  = Rgba(232, 242, 254, 0.98f);
        BgControlDis  = Rgba(240, 244, 250, 0.68f);
        BgPopup       = Rgba(253, 254, 255, 0.98f);

        BorderSubtle  = Rgba(202, 215, 234, 0.78f);
        BorderControl = Rgba(186, 202, 224, 0.86f);
        BorderOled    = Rgba(196, 212, 234, 0.86f);
        BorderList    = Rgba(198, 212, 232, 0.80f);

        TextPrimary   = Rgba(30, 40, 58);
        TextSecondary = Rgba(86, 100, 124);
        TextMuted     = Rgba(130, 144, 168);
        TextDisabled  = Rgba(168, 178, 196);

        TextOnOledPrimary   = Rgba(30, 40, 58);
        TextOnOledSecondary = Rgba(88, 102, 126);
        TextOnOledMuted     = Rgba(134, 148, 172);
        GoldOnOled          = Rgba(204, 158, 66);

        // Brighter, softer pastel-luminous Gold / Mint-Emerald / Sky-Blue / Apricot palette
        Gold          = Rgba(218, 178, 92);
        GoldBright    = Rgba(198, 154, 62);
        GoldDim       = Rgba(232, 204, 142);
        GoldDarkBg    = Rgba(255, 247, 226, 0.92f);

        Emerald       = Rgba(72, 198, 152);
        EmeraldBg     = Rgba(232, 251, 244, 0.92f);
        EmeraldBorder = Rgba(158, 226, 200);

        Amber         = Rgba(232, 168, 84);
        AmberBg       = Rgba(255, 246, 228, 0.92f);
        AmberBorder   = Rgba(242, 200, 134);

        CoralRed      = Rgba(234, 102, 108);
        CoralRedBg    = Rgba(255, 238, 240, 0.92f);
        CoralRedBdr   = Rgba(244, 170, 174);

        IceBlue       = Rgba(98, 168, 244);
        IceBlueBg     = Rgba(234, 245, 255, 0.92f);
        IceBlueBorder = Rgba(168, 208, 250);

        KnobTrack     = Rgba(214, 224, 238);
        KnobBody      = Rgba(252, 253, 255);
        KnobBodyHov   = Rgba(255, 255, 255);
        KnobBodyDrag  = Rgba(242, 247, 255);
        ToggleRowBg   = Rgba(255, 255, 255, 0.68f);
        ToggleRowDis  = Rgba(242, 246, 252, 0.56f);
        ToggleOffTrk  = Rgba(204, 216, 232);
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
