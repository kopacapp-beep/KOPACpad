// Theme/Theme.cpp
#include "pch.h"

#include "Theme.h"

#include <dwmapi.h>
#include <uxtheme.h>

// ---- Accents ----

namespace
{
/// One accent in its two tunings: the dark value is lifted so it reads on a
/// near-black surface, the light value is deepened so it holds contrast on paper.
struct AccentSpec
{
    const wchar_t *name;
    COLORREF dark;
    COLORREF light;
};

constexpr AccentSpec kAccents[kAccentCount] = {
    {L"Sky", RGB(56, 189, 248), RGB(2, 132, 199)},
    {L"Red", RGB(229, 72, 77), RGB(185, 28, 38)},
    {L"Blue", RGB(96, 140, 255), RGB(37, 99, 235)},
    {L"Teal", RGB(45, 212, 191), RGB(13, 128, 118)},
    {L"Green", RGB(74, 222, 128), RGB(21, 128, 61)},
    {L"Amber", RGB(251, 191, 36), RGB(161, 98, 7)},
    {L"Orange", RGB(251, 146, 60), RGB(194, 65, 12)},
    {L"Pink", RGB(244, 114, 182), RGB(190, 24, 93)},
    {L"Violet", RGB(167, 139, 250), RGB(109, 40, 217)},
    {L"Graphite", RGB(176, 184, 196), RGB(71, 85, 105)},
};

int ClampAccent(int accent) noexcept
{
    return (accent >= 0 && accent < kAccentCount) ? accent : kDefaultAccent;
}

/// Mixes `amount` (0..255) of `over` into `base`, per channel.
COLORREF Mix(COLORREF base, COLORREF over, int amount) noexcept
{
    const auto channel = [amount](int from, int to) { return from + (to - from) * amount / 255; };
    return RGB(channel(GetRValue(base), GetRValue(over)), channel(GetGValue(base), GetGValue(over)),
               channel(GetBValue(base), GetBValue(over)));
}

/// Neutral surfaces shared by every accent. TintPalette folds a trace of the
/// accent into them so the chrome feels of a piece with the chosen colour.
ThemePalette NeutralDark() noexcept
{
    ThemePalette palette = {};
    palette.BgApp = RGB(9, 10, 12);
    palette.BgPanel = RGB(19, 21, 24);
    palette.BgCard = RGB(29, 31, 35);
    palette.BgBtn = RGB(37, 40, 45);
    palette.BgBtnHi = RGB(54, 58, 65);
    palette.BgRailHi = RGB(41, 44, 50);
    palette.Border = RGB(66, 71, 80);
    palette.BorderSoft = RGB(43, 46, 52);
    palette.TextHi = RGB(238, 240, 243);
    palette.TextMid = RGB(170, 176, 184);
    palette.TextLow = RGB(114, 120, 130);
    palette.IconIdle = RGB(214, 218, 224);
    palette.IconActive = RGB(255, 255, 255);
    return palette;
}

ThemePalette NeutralLight() noexcept
{
    ThemePalette palette = {};
    palette.BgApp = RGB(252, 252, 253);
    palette.BgPanel = RGB(244, 245, 247);
    palette.BgCard = RGB(255, 255, 255);
    palette.BgBtn = RGB(233, 236, 240);
    palette.BgBtnHi = RGB(218, 223, 229);
    palette.BgRailHi = RGB(229, 233, 238);
    palette.Border = RGB(204, 210, 218);
    palette.BorderSoft = RGB(224, 228, 234);
    palette.TextHi = RGB(20, 24, 30);
    palette.TextMid = RGB(86, 94, 106);
    palette.TextLow = RGB(138, 146, 158);
    palette.IconIdle = RGB(60, 67, 78);
    palette.IconActive = RGB(10, 12, 16);
    return palette;
}

ThemePalette TintPalette(ThemePalette palette, COLORREF accent, bool dark) noexcept
{
    const int surface = dark ? 10 : 8;
    const int edge = dark ? 34 : 30;
    palette.BgApp = Mix(palette.BgApp, accent, surface / 2);
    palette.BgPanel = Mix(palette.BgPanel, accent, surface);
    palette.BgCard = Mix(palette.BgCard, accent, surface);
    palette.BgBtn = Mix(palette.BgBtn, accent, surface + 4);
    palette.BgBtnHi = Mix(palette.BgBtnHi, accent, surface + 16);
    palette.BgRailHi = Mix(palette.BgRailHi, accent, surface + 8);
    palette.Border = Mix(palette.Border, accent, edge);
    palette.BorderSoft = Mix(palette.BorderSoft, accent, edge / 2);
    palette.Accent = accent;
    palette.SelBg = Mix(palette.BgApp, accent, dark ? 92 : 60);
    return palette;
}
} // namespace

const wchar_t *AccentName(int accent) noexcept
{
    return kAccents[ClampAccent(accent)].name;
}

COLORREF AccentSwatch(int accent, bool dark) noexcept
{
    const AccentSpec &spec = kAccents[ClampAccent(accent)];
    return dark ? spec.dark : spec.light;
}

// ---- Palette ----

ThemePalette DarkPalette() noexcept
{
    return GetPalette(true, kDefaultAccent);
}

ThemePalette LightPalette() noexcept
{
    return GetPalette(false, kDefaultAccent);
}

ThemePalette GetPalette(bool dark, int accent) noexcept
{
    const ThemePalette neutral = dark ? NeutralDark() : NeutralLight();
    return TintPalette(neutral, AccentSwatch(accent, dark), dark);
}

ThemePalette GetPalette(bool dark) noexcept
{
    return GetPalette(dark, kDefaultAccent);
}

ThemePalette GetPalette(ThemeMode mode) noexcept
{
    return GetPalette(ResolveDarkMode(mode));
}

// ---- System preference ----

bool IsSystemDarkMode() noexcept
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        return false;
    }

    DWORD appsUseLightTheme = 1;
    DWORD size = sizeof(appsUseLightTheme);
    DWORD type = 0;
    const LSTATUS status = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                                            reinterpret_cast<LPBYTE>(&appsUseLightTheme), &size);
    RegCloseKey(key);

    if (status != ERROR_SUCCESS || type != REG_DWORD)
    {
        return false;
    }
    return appsUseLightTheme == 0;
}

bool ResolveDarkMode(ThemeMode mode) noexcept
{
    switch (mode)
    {
    case ThemeMode::Light:
        return false;
    case ThemeMode::Dark:
        return true;
    case ThemeMode::System:
    default:
        return IsSystemDarkMode();
    }
}

// ---- Dpi ----

int ScaleMetric(int value, int dpi) noexcept
{
    if (dpi <= 0)
    {
        dpi = 96;
    }
    return MulDiv(value, dpi, 96);
}

// ---- DWM integration ----

/// Attribute 20 is DWMWA_USE_IMMERSIVE_DARK_MODE from Windows 10 2004 onwards;
/// 19 is the pre-release value still used by earlier builds.
static void SetDarkCaption(HWND hwnd, BOOL dark) noexcept
{
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark))))
    {
        DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
    }
}

/// Caption colour attributes only exist on Windows 11; older builds return
/// E_INVALIDARG and keep the system caption colours.
static void SetCaptionColors(HWND hwnd, const ThemePalette &palette) noexcept
{
    const COLORREF caption = palette.BgApp;
    const COLORREF text = palette.TextHi;
    const COLORREF border = palette.Border;

    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
}

void ApplyTitleBarTheme(HWND hwnd, bool dark) noexcept
{
    if (!hwnd)
    {
        return;
    }
    ApplyTitleBarTheme(hwnd, dark, GetPalette(dark));
}

void ApplyTitleBarTheme(HWND hwnd, bool dark, const ThemePalette &palette) noexcept
{
    if (!hwnd)
    {
        return;
    }
    SetDarkCaption(hwnd, dark ? TRUE : FALSE);
    SetCaptionColors(hwnd, palette);
}

void ApplyControlTheme(HWND hwnd, bool dark) noexcept
{
    if (!hwnd)
    {
        return;
    }
    SetWindowTheme(hwnd, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
}
