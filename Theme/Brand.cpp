// Theme/Brand.cpp
#include "pch.h"

#include "Brand.h"
#include "Theme.h"

#include <algorithm>
#include <vector>

// ---- Colour math ----

namespace
{
struct Hsl
{
    float h; // 0..1
    float s; // 0..1
    float l; // 0..1
};

Hsl ToHsl(float r, float g, float b) noexcept
{
    const float hi = (std::max)({r, g, b});
    const float lo = (std::min)({r, g, b});
    Hsl out = {0.0f, 0.0f, (hi + lo) / 2.0f};
    const float range = hi - lo;
    if (range <= 0.0001f)
        return out;
    out.s = out.l > 0.5f ? range / (2.0f - hi - lo) : range / (hi + lo);
    if (hi == r)
        out.h = (g - b) / range + (g < b ? 6.0f : 0.0f);
    else if (hi == g)
        out.h = (b - r) / range + 2.0f;
    else
        out.h = (r - g) / range + 4.0f;
    out.h /= 6.0f;
    return out;
}

float HueChannel(float p, float q, float t) noexcept
{
    if (t < 0.0f)
        t += 1.0f;
    if (t > 1.0f)
        t -= 1.0f;
    if (t < 1.0f / 6.0f)
        return p + (q - p) * 6.0f * t;
    if (t < 0.5f)
        return q;
    if (t < 2.0f / 3.0f)
        return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

void FromHsl(const Hsl &c, float &r, float &g, float &b) noexcept
{
    if (c.s <= 0.0001f)
    {
        r = g = b = c.l;
        return;
    }
    const float q = c.l < 0.5f ? c.l * (1.0f + c.s) : c.l + c.s - c.l * c.s;
    const float p = 2.0f * c.l - q;
    r = HueChannel(p, q, c.h + 1.0f / 3.0f);
    g = HueChannel(p, q, c.h);
    b = HueChannel(p, q, c.h - 1.0f / 3.0f);
}

Hsl ColorToHsl(COLORREF color) noexcept
{
    return ToHsl(GetRValue(color) / 255.0f, GetGValue(color) / 255.0f, GetBValue(color) / 255.0f);
}

BYTE ToByte(float v) noexcept
{
    return (BYTE)std::clamp((int)(v * 255.0f + 0.5f), 0, 255);
}

/// Reads any bitmap as top-down 32-bit BGRA. Returns false when GDI refuses.
bool ReadPixels(HBITMAP bitmap, std::vector<BYTE> &pixels, int &width, int &height) noexcept
{
    BITMAP info = {};
    if (!bitmap || !GetObjectW(bitmap, sizeof(info), &info) || info.bmWidth <= 0 ||
        info.bmHeight == 0)
        return false;
    width = info.bmWidth;
    height = info.bmHeight < 0 ? -info.bmHeight : info.bmHeight;

    BITMAPINFO header = {};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = width;
    header.bmiHeader.biHeight = -height; // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    try
    {
        pixels.assign((size_t)width * height * 4, 0);
    }
    catch (...)
    {
        return false;
    }
    HDC screen = GetDC(nullptr);
    if (!screen)
        return false;
    const int lines = GetDIBits(screen, bitmap, 0, (UINT)height, pixels.data(), &header,
                                DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    return lines == height;
}

/// Creates a top-down DIB section of `bits` (24 or 32) and returns its pixels.
HBITMAP CreateSection(int width, int height, WORD bits, void **pixels) noexcept
{
    BITMAPINFO header = {};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = width;
    header.bmiHeader.biHeight = -height;
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = bits;
    header.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    if (!screen)
        return nullptr;
    HBITMAP section = CreateDIBSection(screen, &header, DIB_RGB_COLORS, pixels, nullptr, 0);
    ReleaseDC(nullptr, screen);
    return section;
}
} // namespace

// ---- Pixels ----

void TintBrandPixels(BYTE *bgra, size_t pixelCount, COLORREF accent) noexcept
{
    const COLORREF brand = AccentSwatch(kDefaultAccent, true);
    if (!bgra || pixelCount == 0 || accent == brand)
        return;
    const Hsl from = ColorToHsl(brand);
    const Hsl to = ColorToHsl(accent);
    const float saturation = from.s > 0.0001f ? to.s / from.s : 1.0f;
    const float lift = to.l - from.l;

    for (size_t i = 0; i < pixelCount; ++i)
    {
        BYTE *px = bgra + i * 4;
        Hsl c = ToHsl(px[2] / 255.0f, px[1] / 255.0f, px[0] / 255.0f);
        if (c.s <= 0.0001f)
            continue; // black backdrop, white and grey text keep their value
        c.h = to.h;
        c.s = std::clamp(c.s * saturation, 0.0f, 1.0f);
        // Weighted towards the mid-tones so black stays black and the bevel
        // highlights stay bright whatever the accent.
        c.l = std::clamp(c.l + lift * 4.0f * c.l * (1.0f - c.l), 0.0f, 1.0f);
        float r = 0, g = 0, b = 0;
        FromHsl(c, r, g, b);
        px[0] = ToByte(b);
        px[1] = ToByte(g);
        px[2] = ToByte(r);
    }
}

// ---- GDI objects ----

HBITMAP CreateTintedBitmap(HBITMAP source, COLORREF accent) noexcept
{
    std::vector<BYTE> pixels;
    int width = 0;
    int height = 0;
    if (!ReadPixels(source, pixels, width, height))
        return nullptr;
    TintBrandPixels(pixels.data(), (size_t)width * height, accent);

    void *bits = nullptr;
    HBITMAP result = CreateSection(width, height, 24, &bits);
    if (!result || !bits)
    {
        if (result)
            DeleteObject(result);
        return nullptr;
    }
    // 24-bit rows are padded to a multiple of four bytes.
    const size_t stride = ((size_t)width * 3 + 3) & ~(size_t)3;
    BYTE *out = static_cast<BYTE *>(bits);
    for (int y = 0; y < height; ++y)
    {
        const BYTE *row = pixels.data() + (size_t)y * width * 4;
        BYTE *dst = out + (size_t)y * stride;
        for (int x = 0; x < width; ++x)
        {
            dst[x * 3 + 0] = row[x * 4 + 0];
            dst[x * 3 + 1] = row[x * 4 + 1];
            dst[x * 3 + 2] = row[x * 4 + 2];
        }
    }
    GdiFlush();
    return result;
}

HICON CreateTintedIcon(HICON source, COLORREF accent) noexcept
{
    ICONINFO info = {};
    if (!source || !GetIconInfo(source, &info))
        return nullptr;
    HICON result = nullptr;
    std::vector<BYTE> pixels;
    int width = 0;
    int height = 0;
    // A monochrome icon has no colour bitmap; there is nothing to tint.
    if (info.hbmColor && ReadPixels(info.hbmColor, pixels, width, height))
    {
        TintBrandPixels(pixels.data(), (size_t)width * height, accent);
        void *bits = nullptr;
        HBITMAP color = CreateSection(width, height, 32, &bits);
        if (color && bits)
        {
            memcpy(bits, pixels.data(), pixels.size());
            GdiFlush();
            ICONINFO tinted = {};
            tinted.fIcon = TRUE;
            tinted.hbmColor = color;
            tinted.hbmMask = info.hbmMask;
            result = CreateIconIndirect(&tinted);
        }
        if (color)
            DeleteObject(color);
    }
    // GetIconInfo hands us copies of both bitmaps; CreateIconIndirect copies too.
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    return result;
}
