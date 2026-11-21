#pragma once

#include <windows.h>

#include <string>
#include <vector>

// ---- Text encodings ----
//
// Every encoding is a Windows code page plus, for the Unicode forms, whether a
// byte order mark is written. Unicode forms are converted here; every other
// code page goes through MultiByteToWideChar / WideCharToMultiByte, so any code
// page installed on the PC works, not only the ones listed in the catalogue.

constexpr UINT kCpUtf8 = 65001;
constexpr UINT kCpUtf16LE = 1200;
constexpr UINT kCpUtf16BE = 1201;
constexpr UINT kCpUtf32LE = 12000;
constexpr UINT kCpUtf32BE = 12001;

/// How a document's bytes are (or will be) stored on disk.
struct TextEncoding
{
    UINT codePage = kCpUtf8;
    bool bom = false; // Unicode forms only: write a byte order mark

    bool operator==(const TextEncoding &other) const noexcept
    {
        return codePage == other.codePage && bom == other.bom;
    }
    bool operator!=(const TextEncoding &other) const noexcept { return !(*this == other); }
};

/// True for UTF-8, UTF-16 and UTF-32, which can store every character.
bool IsUnicodeEncoding(UINT codePage) noexcept;

// ---- Catalogue ----

/// One entry of the menu catalogue.
struct EncodingInfo
{
    TextEncoding encoding;
    const wchar_t *name; // "Windows-1251 (Cyrillic)"
    int group;           // index into the group names
};

/// Groups in menu order: Unicode, Western European, Central European, ...
int EncodingGroupCount() noexcept;
const wchar_t *EncodingGroupName(int group) noexcept;

/// The encodings this PC can convert, in menu order. Built once; code pages
/// that IsValidCodePage rejects are left out.
const std::vector<EncodingInfo> &EncodingCatalogue();

/// Catalogue index of `encoding`, or -1 when it is not listed.
int FindEncoding(const TextEncoding &encoding);

/// Short name for the status bar: "UTF-8", "UTF-16 LE", "Windows-1251",
/// "Code page 1361" for a code page outside the catalogue.
std::wstring EncodingShortName(const TextEncoding &encoding);

/// Stable text form for settings ("65001", "65001+bom") and its inverse.
std::wstring EncodingToKey(const TextEncoding &encoding);
bool EncodingFromKey(const std::wstring &key, TextEncoding &encoding);

// ---- Detection and conversion ----

/// Guesses the encoding of raw file bytes. Order: byte order marks (UTF-32
/// before UTF-16, since the UTF-32 LE mark starts with the UTF-16 LE one),
/// BOM-less UTF-16 by the pattern of zero bytes, strict UTF-8, and finally
/// `fallbackCodePage` (usually the system ANSI code page).
TextEncoding DetectEncoding(const std::string &bytes, UINT fallbackCodePage);

/// Converts file bytes to text. A byte order mark that matches `encoding` is
/// skipped. Returns false when Windows cannot convert the code page.
/// `lossy` is set when bytes were invalid in that encoding and were replaced.
bool DecodeText(const std::string &bytes, const TextEncoding &encoding, std::wstring &text,
                bool &lossy);

/// Converts text to file bytes, byte order mark included when requested.
/// `lossy` is set when some characters cannot be stored in the code page and
/// were replaced (checked by decoding the result again).
bool EncodeText(const std::wstring &text, const TextEncoding &encoding, std::string &bytes,
                bool &lossy);
