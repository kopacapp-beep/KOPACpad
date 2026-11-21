#pragma once

#include <windows.h>

// ---- Theme modes ----

/// Selects how a component picks its palette. System is resolved against the
/// current user preference each time a palette is requested.
enum class ThemeMode
{
    System = 0,
    Light = 1,
    Dark = 2
};

// ---- Palette ----

/// Colours used by the panel chrome and by the host frame.
/// Values are COLORREF (0x00BBGGRR). A component stores a copy of this struct;
/// no GDI object is owned by or returned from the theme module.
struct ThemePalette
{
    COLORREF BgApp;      // editor surface and window background
    COLORREF BgPanel;    // tab strip, toolbar host, status bar
    COLORREF BgCard;     // active tab and inline input background
    COLORREF BgBtn;      // chip button face
    COLORREF BgBtnHi;    // pressed chip button face
    COLORREF BgRailHi;   // hovered tab or menu row
    COLORREF Border;     // strong border and focused outline
    COLORREF BorderSoft; // separators inside the chrome
    COLORREF TextHi;     // primary text and active icons
    COLORREF TextMid;    // tab labels and idle icons
    COLORREF TextLow;    // disabled text and placeholders
    COLORREF Accent;     // active tab underline and checks
    COLORREF SelBg;      // editor selection
    COLORREF IconIdle;   // toolbar icon at rest
    COLORREF IconActive; // toolbar icon under the pointer
};

// ---- Accents ----

/// Number of accent colours. Every accent has a dark and a light tuning, so any
/// accent pairs with either theme. Index 0, Sky, is the KOPAC brand colour.
constexpr int kAccentCount = 10;
constexpr int kDefaultAccent = 0;

/// English display name of an accent ("Sky", "Red", ...). Out-of-range values
/// fall back to the default accent.
const wchar_t *AccentName(int accent) noexcept;

/// The accent colour itself, tuned for a dark or a light surface.
COLORREF AccentSwatch(int accent, bool dark) noexcept;

// ---- Palettes ----

/// Built-in palettes in the default accent.
ThemePalette DarkPalette() noexcept;
ThemePalette LightPalette() noexcept;

/// Neutral surfaces with a trace of the accent, plus the accent and selection.
ThemePalette GetPalette(bool dark, int accent) noexcept;

/// Returns the palette for a concrete decision or for the requested mode.
/// ThemeMode::System performs a registry read; prefer the bool overload when the
/// caller already resolved the mode.
ThemePalette GetPalette(bool dark) noexcept;
ThemePalette GetPalette(ThemeMode mode) noexcept;

// ---- System preference ----

/// Reads HKCU\...\Themes\Personalize\AppsUseLightTheme.
/// Returns false when the value is missing or unreadable.
bool IsSystemDarkMode() noexcept;

/// Collapses a mode to a light/dark decision. Only System touches the registry.
bool ResolveDarkMode(ThemeMode mode) noexcept;

// ---- Dpi ----

/// Converts a 96-DPI metric to the given DPI. dpi values below 96 are honoured
/// as-is, so a caller that failed to query the monitor still gets a usable size.
int ScaleMetric(int value, int dpi) noexcept;

// ---- Win32 integration ----

/// Applies the immersive dark caption and, on Windows 11, the caption colours.
/// Safe to call before the window is shown; failures are ignored.
/// Only top-level frames call this: an embedded panel leaves the host frame alone.
void ApplyTitleBarTheme(HWND hwnd, bool dark) noexcept;

/// Same, with the caption, caption text and border taken from `palette`, so the
/// frame matches a panel running a non-default accent or a custom palette.
void ApplyTitleBarTheme(HWND hwnd, bool dark, const ThemePalette &palette) noexcept;

/// Applies the Explorer or DarkMode_Explorer visual style to a child control,
/// which is what gives Rich Edit and the inline editor matching scrollbars.
void ApplyControlTheme(HWND hwnd, bool dark) noexcept;
