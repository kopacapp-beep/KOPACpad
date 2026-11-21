#pragma once

#include <windows.h>

// ---- Brand artwork in the accent colour ----
//
// The KOPAC logo, the badge bitmap and the application icon are drawn in the
// Sky family (the default accent). These helpers repaint that artwork in any
// other accent at run time, so the logo always matches the colour the user
// picked. Black stays black and the highlights stay light; only the hue,
// saturation and mid-tone lightness move to the target colour.

/// Recolours 32-bit BGRA (or BGRX) pixels in place from the Sky brand colour to
/// `accent`. Alpha is left untouched. Passing the Sky colour itself is a no-op.
void TintBrandPixels(BYTE *bgra, size_t pixelCount, COLORREF accent) noexcept;

/// Returns a new 24-bit DIB section holding `source` recoloured to `accent`.
/// The caller owns the result and releases it with DeleteObject. `source` is
/// borrowed. Returns nullptr when the bitmap cannot be read.
///
/// 24 bits on purpose: a Common Controls v6 STATIC copies a 32-bit bitmap that
/// carries alpha, and the copy would then be leaked by STM_SETIMAGE callers.
HBITMAP CreateTintedBitmap(HBITMAP source, COLORREF accent) noexcept;

/// Returns a new icon holding `source` recoloured to `accent`, mask and alpha
/// preserved. The caller owns the result and releases it with DestroyIcon.
/// `source` is borrowed. Returns nullptr on failure.
HICON CreateTintedIcon(HICON source, COLORREF accent) noexcept;
