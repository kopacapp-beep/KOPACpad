// Encoding/Encoding.cpp
#include "pch.h"

#include "Encoding.h"

#include <climits>
#include <cwchar>

// ---- Catalogue ----

namespace
{
enum Group
{
    kUnicode,
    kWestern,
    kCentral,
    kCyrillic,
    kBaltic,
    kGreek,
    kTurkish,
    kHebrew,
    kArabic,
    kOtherEurope,
    kEastAsian,
    kSouthEastAsian,
    kGroupCount
};

constexpr const wchar_t *kGroupNames[kGroupCount] = {
    L"Unicode",
    L"Western European",
    L"Central European",
    L"Cyrillic",
    L"Baltic",
    L"Greek",
    L"Turkish",
    L"Hebrew",
    L"Arabic",
    L"Other European",
    L"East Asian",
    L"South-East Asian",
};

struct Entry
{
    UINT codePage;
    bool bom;
    const wchar_t *name;
    const wchar_t *shortName;
    int group;
};

constexpr Entry kEntries[] = {
    {kCpUtf8, false, L"UTF-8", L"UTF-8", kUnicode},
    {kCpUtf8, true, L"UTF-8 with BOM", L"UTF-8 with BOM", kUnicode},
    {kCpUtf16LE, true, L"UTF-16 LE", L"UTF-16 LE", kUnicode},
    {kCpUtf16BE, true, L"UTF-16 BE", L"UTF-16 BE", kUnicode},
    {kCpUtf16LE, false, L"UTF-16 LE without BOM", L"UTF-16 LE (no BOM)", kUnicode},
    {kCpUtf16BE, false, L"UTF-16 BE without BOM", L"UTF-16 BE (no BOM)", kUnicode},
    {kCpUtf32LE, true, L"UTF-32 LE", L"UTF-32 LE", kUnicode},
    {kCpUtf32BE, true, L"UTF-32 BE", L"UTF-32 BE", kUnicode},

    {1252, false, L"Windows-1252 (Western)", L"Windows-1252", kWestern},
    {28591, false, L"ISO-8859-1 (Latin-1)", L"ISO-8859-1", kWestern},
    {28605, false, L"ISO-8859-15 (Latin-9)", L"ISO-8859-15", kWestern},
    {850, false, L"DOS 850 (Western)", L"DOS 850", kWestern},
    {437, false, L"DOS 437 (US)", L"DOS 437", kWestern},
    {10000, false, L"Mac Roman", L"Mac Roman", kWestern},
    {20127, false, L"US-ASCII", L"US-ASCII", kWestern},

    {1250, false, L"Windows-1250 (Central European)", L"Windows-1250", kCentral},
    {28592, false, L"ISO-8859-2 (Latin-2)", L"ISO-8859-2", kCentral},
    {852, false, L"DOS 852 (Central European)", L"DOS 852", kCentral},
    {10029, false, L"Mac Central European", L"Mac CE", kCentral},

    {1251, false, L"Windows-1251 (Cyrillic)", L"Windows-1251", kCyrillic},
    {28595, false, L"ISO-8859-5 (Cyrillic)", L"ISO-8859-5", kCyrillic},
    {20866, false, L"KOI8-R (Russian)", L"KOI8-R", kCyrillic},
    {21866, false, L"KOI8-U (Ukrainian)", L"KOI8-U", kCyrillic},
    {866, false, L"DOS 866 (Cyrillic)", L"DOS 866", kCyrillic},
    {855, false, L"DOS 855 (Cyrillic)", L"DOS 855", kCyrillic},
    {10007, false, L"Mac Cyrillic", L"Mac Cyrillic", kCyrillic},

    {1257, false, L"Windows-1257 (Baltic)", L"Windows-1257", kBaltic},
    {28594, false, L"ISO-8859-4 (Baltic)", L"ISO-8859-4", kBaltic},
    {28603, false, L"ISO-8859-13 (Estonian)", L"ISO-8859-13", kBaltic},
    {775, false, L"DOS 775 (Baltic)", L"DOS 775", kBaltic},

    {1253, false, L"Windows-1253 (Greek)", L"Windows-1253", kGreek},
    {28597, false, L"ISO-8859-7 (Greek)", L"ISO-8859-7", kGreek},
    {737, false, L"DOS 737 (Greek)", L"DOS 737", kGreek},

    {1254, false, L"Windows-1254 (Turkish)", L"Windows-1254", kTurkish},
    {28599, false, L"ISO-8859-9 (Turkish)", L"ISO-8859-9", kTurkish},
    {857, false, L"DOS 857 (Turkish)", L"DOS 857", kTurkish},

    {1255, false, L"Windows-1255 (Hebrew)", L"Windows-1255", kHebrew},
    {38598, false, L"ISO-8859-8-I (Hebrew, logical)", L"ISO-8859-8-I", kHebrew},
    {28598, false, L"ISO-8859-8 (Hebrew, visual)", L"ISO-8859-8", kHebrew},
    {862, false, L"DOS 862 (Hebrew)", L"DOS 862", kHebrew},

    {1256, false, L"Windows-1256 (Arabic)", L"Windows-1256", kArabic},
    {28596, false, L"ISO-8859-6 (Arabic)", L"ISO-8859-6", kArabic},
    {720, false, L"DOS 720 (Arabic)", L"DOS 720", kArabic},

    {28593, false, L"ISO-8859-3 (South European)", L"ISO-8859-3", kOtherEurope},
    {861, false, L"DOS 861 (Icelandic)", L"DOS 861", kOtherEurope},
    {865, false, L"DOS 865 (Nordic)", L"DOS 865", kOtherEurope},
    {863, false, L"DOS 863 (French Canadian)", L"DOS 863", kOtherEurope},
    {860, false, L"DOS 860 (Portuguese)", L"DOS 860", kOtherEurope},

    {932, false, L"Shift-JIS (Japanese)", L"Shift-JIS", kEastAsian},
    {20932, false, L"EUC-JP (Japanese)", L"EUC-JP", kEastAsian},
    {50220, false, L"ISO-2022-JP (Japanese)", L"ISO-2022-JP", kEastAsian},
    {936, false, L"GBK (Chinese Simplified)", L"GBK", kEastAsian},
    {54936, false, L"GB18030 (Chinese Simplified)", L"GB18030", kEastAsian},
    {950, false, L"Big5 (Chinese Traditional)", L"Big5", kEastAsian},
    {949, false, L"Windows-949 (Korean)", L"Windows-949", kEastAsian},
    {51949, false, L"EUC-KR (Korean)", L"EUC-KR", kEastAsian},

    {874, false, L"Windows-874 (Thai)", L"Windows-874", kSouthEastAsian},
    {1258, false, L"Windows-1258 (Vietnamese)", L"Windows-1258", kSouthEastAsian},
};

const Entry *FindEntry(const TextEncoding &encoding) noexcept
{
    for (const Entry &e : kEntries)
    {
        if (e.codePage == encoding.codePage && e.bom == encoding.bom)
            return &e;
    }
    return nullptr;
}

/// Code pages for which MultiByteToWideChar / WideCharToMultiByte require the
/// flags to be zero (documented in both functions' remarks).
bool NeedsZeroFlags(UINT codePage) noexcept
{
    return (codePage >= 50220 && codePage <= 50229) || codePage == 52936 || codePage == 54936 ||
           (codePage >= 57002 && codePage <= 57011) || codePage == 65000 || codePage == 42;
}

bool IsUtf16(UINT codePage) noexcept
{
    return codePage == kCpUtf16LE || codePage == kCpUtf16BE;
}

bool IsUtf32(UINT codePage) noexcept
{
    return codePage == kCpUtf32LE || codePage == kCpUtf32BE;
}

/// Byte order mark of a Unicode form, or empty.
std::string Bom(UINT codePage)
{
    switch (codePage)
    {
    case kCpUtf8:
        return std::string("\xEF\xBB\xBF", 3);
    case kCpUtf16LE:
        return std::string("\xFF\xFE", 2);
    case kCpUtf16BE:
        return std::string("\xFE\xFF", 2);
    case kCpUtf32LE:
        return std::string("\xFF\xFE\x00\x00", 4);
    case kCpUtf32BE:
        return std::string("\x00\x00\xFE\xFF", 4);
    default:
        return std::string();
    }
}

bool StartsWith(const std::string &bytes, const std::string &prefix) noexcept
{
    return !prefix.empty() && bytes.size() >= prefix.size() &&
           bytes.compare(0, prefix.size(), prefix) == 0;
}

/// MultiByteToWideChar wrapper. `strict` reports invalid input as failure.
bool CodePageToWide(UINT codePage, const char *data, int size, bool strict, std::wstring &out)
{
    out.clear();
    if (size == 0)
        return true;
    DWORD flags = 0;
    if (strict && !NeedsZeroFlags(codePage))
        flags = MB_ERR_INVALID_CHARS;
    const int need = MultiByteToWideChar(codePage, flags, data, size, nullptr, 0);
    if (need <= 0)
        return false;
    out.resize((size_t)need);
    return MultiByteToWideChar(codePage, flags, data, size, out.data(), need) == need;
}

bool WideToCodePage(UINT codePage, const std::wstring &text, std::string &out)
{
    out.clear();
    if (text.empty())
        return true;
    const int need = WideCharToMultiByte(codePage, 0, text.data(), (int)text.size(), nullptr, 0,
                                         nullptr, nullptr);
    if (need <= 0)
        return false;
    out.resize((size_t)need);
    return WideCharToMultiByte(codePage, 0, text.data(), (int)text.size(), out.data(), need,
                               nullptr, nullptr) == need;
}

/// UTF-16 code units from bytes in either byte order. An odd trailing byte is
/// dropped and reported as loss.
void DecodeUtf16(const char *data, size_t size, bool littleEndian, std::wstring &out, bool &lossy)
{
    const size_t units = size / 2;
    out.resize(units);
    const unsigned char *p = reinterpret_cast<const unsigned char *>(data);
    for (size_t i = 0; i < units; ++i)
    {
        const unsigned lo = littleEndian ? p[i * 2] : p[i * 2 + 1];
        const unsigned hi = littleEndian ? p[i * 2 + 1] : p[i * 2];
        out[i] = (wchar_t)((hi << 8) | lo);
    }
    if (size % 2)
        lossy = true;
}

void DecodeUtf32(const char *data, size_t size, bool littleEndian, std::wstring &out, bool &lossy)
{
    out.clear();
    out.reserve(size / 4);
    const unsigned char *p = reinterpret_cast<const unsigned char *>(data);
    for (size_t i = 0; i + 3 < size; i += 4)
    {
        const unsigned long cp =
            littleEndian
                ? (unsigned long)p[i] | ((unsigned long)p[i + 1] << 8) |
                      ((unsigned long)p[i + 2] << 16) | ((unsigned long)p[i + 3] << 24)
                : (unsigned long)p[i + 3] | ((unsigned long)p[i + 2] << 8) |
                      ((unsigned long)p[i + 1] << 16) | ((unsigned long)p[i] << 24);
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        {
            out += L'\xFFFD';
            lossy = true;
        }
        else if (cp >= 0x10000)
        {
            const unsigned long v = cp - 0x10000;
            out += (wchar_t)(0xD800 + (v >> 10));
            out += (wchar_t)(0xDC00 + (v & 0x3FF));
        }
        else
            out += (wchar_t)cp;
    }
    if (size % 4)
        lossy = true;
}

void EncodeUtf16(const std::wstring &text, bool littleEndian, std::string &out)
{
    out.reserve(out.size() + text.size() * 2);
    for (wchar_t c : text)
    {
        const char lo = (char)(c & 0xFF);
        const char hi = (char)((c >> 8) & 0xFF);
        out += littleEndian ? lo : hi;
        out += littleEndian ? hi : lo;
    }
}

void EncodeUtf32(const std::wstring &text, bool littleEndian, std::string &out, bool &lossy)
{
    out.reserve(out.size() + text.size() * 4);
    for (size_t i = 0; i < text.size(); ++i)
    {
        unsigned long cp = text[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 &&
            text[i + 1] <= 0xDFFF)
        {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (text[i + 1] - 0xDC00);
            ++i;
        }
        else if (cp >= 0xD800 && cp <= 0xDFFF)
        {
            cp = 0xFFFD; // unpaired surrogate
            lossy = true;
        }
        const char b0 = (char)(cp & 0xFF);
        const char b1 = (char)((cp >> 8) & 0xFF);
        const char b2 = (char)((cp >> 16) & 0xFF);
        const char b3 = (char)((cp >> 24) & 0xFF);
        if (littleEndian)
        {
            out += b0;
            out += b1;
            out += b2;
            out += b3;
        }
        else
        {
            out += b3;
            out += b2;
            out += b1;
            out += b0;
        }
    }
}

/// Recognises BOM-less UTF-16 by its zero bytes: ASCII-heavy text has a zero
/// in every other byte. Requires a clear majority so binary-ish ANSI files are
/// not misread. Returns 0 when the bytes do not look like UTF-16.
UINT GuessUtf16(const std::string &bytes) noexcept
{
    const size_t sample = bytes.size() < 4096 ? bytes.size() & ~(size_t)1 : 4096;
    if (sample < 4)
        return 0;
    size_t evenZero = 0;
    size_t oddZero = 0;
    for (size_t i = 0; i < sample; i += 2)
    {
        evenZero += bytes[i] == '\0';
        oddZero += bytes[i + 1] == '\0';
    }
    const size_t pairs = sample / 2;
    if (oddZero * 10 >= pairs * 4 && evenZero * 20 <= pairs)
        return kCpUtf16LE;
    if (evenZero * 10 >= pairs * 4 && oddZero * 20 <= pairs)
        return kCpUtf16BE;
    return 0;
}

std::vector<EncodingInfo> BuildCatalogue()
{
    std::vector<EncodingInfo> list;
    for (const Entry &e : kEntries)
    {
        if (IsUnicodeEncoding(e.codePage) || IsValidCodePage(e.codePage))
            list.push_back({{e.codePage, e.bom}, e.name, e.group});
    }
    return list;
}
} // namespace

bool IsUnicodeEncoding(UINT codePage) noexcept
{
    return codePage == kCpUtf8 || IsUtf16(codePage) || IsUtf32(codePage);
}

int EncodingGroupCount() noexcept
{
    return kGroupCount;
}

const wchar_t *EncodingGroupName(int group) noexcept
{
    return (group >= 0 && group < kGroupCount) ? kGroupNames[group] : L"";
}

const std::vector<EncodingInfo> &EncodingCatalogue()
{
    static const std::vector<EncodingInfo> s_catalogue = BuildCatalogue();
    return s_catalogue;
}

int FindEncoding(const TextEncoding &encoding)
{
    const std::vector<EncodingInfo> &list = EncodingCatalogue();
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].encoding == encoding)
            return (int)i;
    }
    return -1;
}

std::wstring EncodingShortName(const TextEncoding &encoding)
{
    if (const Entry *e = FindEntry(encoding))
        return e->shortName;
    // A BOM flag on a code page that has none, or an unlisted code page.
    if (const Entry *e = FindEntry({encoding.codePage, !encoding.bom}))
        return e->shortName;
    return L"Code page " + std::to_wstring(encoding.codePage);
}

std::wstring EncodingToKey(const TextEncoding &encoding)
{
    std::wstring key = std::to_wstring(encoding.codePage);
    if (encoding.bom)
        key += L"+bom";
    return key;
}

bool EncodingFromKey(const std::wstring &key, TextEncoding &encoding)
{
    if (key.empty())
        return false;
    wchar_t *end = nullptr;
    const unsigned long value = wcstoul(key.c_str(), &end, 10);
    if (end == key.c_str() || value == 0 || value > 0xFFFF)
        return false;
    const bool bom = wcscmp(end, L"+bom") == 0;
    if (*end != L'\0' && !bom)
        return false;
    const UINT codePage = (UINT)value;
    if (!IsUnicodeEncoding(codePage) && !IsValidCodePage(codePage))
        return false;
    encoding.codePage = codePage;
    encoding.bom = bom && IsUnicodeEncoding(codePage);
    return true;
}

// ---- Detection ----

TextEncoding DetectEncoding(const std::string &bytes, UINT fallbackCodePage)
{
    // UTF-32 LE's mark (FF FE 00 00) begins with UTF-16 LE's (FF FE).
    for (UINT cp : {kCpUtf32LE, kCpUtf32BE, kCpUtf8, kCpUtf16LE, kCpUtf16BE})
    {
        if (StartsWith(bytes, Bom(cp)))
            return {cp, true};
    }
    if (const UINT utf16 = GuessUtf16(bytes))
        return {utf16, false};
    std::wstring ignored;
    if (CodePageToWide(kCpUtf8, bytes.data(), (int)bytes.size(), true, ignored))
        return {kCpUtf8, false};
    if (fallbackCodePage == 0 || (!IsUnicodeEncoding(fallbackCodePage) &&
                                  !IsValidCodePage(fallbackCodePage)))
        fallbackCodePage = GetACP();
    return {fallbackCodePage, false};
}

// ---- Conversion ----

bool DecodeText(const std::string &bytes, const TextEncoding &encoding, std::wstring &text,
                bool &lossy)
{
    lossy = false;
    text.clear();
    size_t skip = 0;
    const std::string bom = Bom(encoding.codePage);
    if (StartsWith(bytes, bom))
        skip = bom.size();
    const char *data = bytes.data() + skip;
    const size_t size = bytes.size() - skip;

    if (IsUtf16(encoding.codePage))
    {
        DecodeUtf16(data, size, encoding.codePage == kCpUtf16LE, text, lossy);
        return true;
    }
    if (IsUtf32(encoding.codePage))
    {
        DecodeUtf32(data, size, encoding.codePage == kCpUtf32LE, text, lossy);
        return true;
    }
    if (size > (size_t)INT_MAX)
        return false;
    if (CodePageToWide(encoding.codePage, data, (int)size, true, text))
        return true;
    // Invalid sequences: decode anyway, with replacement characters.
    lossy = true;
    return CodePageToWide(encoding.codePage, data, (int)size, false, text);
}

bool EncodeText(const std::wstring &text, const TextEncoding &encoding, std::string &bytes,
                bool &lossy)
{
    lossy = false;
    bytes.clear();
    if (encoding.bom)
        bytes = Bom(encoding.codePage);

    if (IsUtf16(encoding.codePage))
    {
        EncodeUtf16(text, encoding.codePage == kCpUtf16LE, bytes);
        return true;
    }
    if (IsUtf32(encoding.codePage))
    {
        EncodeUtf32(text, encoding.codePage == kCpUtf32LE, bytes, lossy);
        return true;
    }
    if (text.size() > (size_t)INT_MAX)
        return false;
    std::string body;
    if (!WideToCodePage(encoding.codePage, text, body))
        return false;
    // Whatever the code page lacks became '?' or a look-alike; a round trip
    // finds it for every code page, including those that reject the
    // lpUsedDefaultChar argument.
    std::wstring back;
    if (!CodePageToWide(encoding.codePage, body.data(), (int)body.size(), false, back) ||
        back != text)
        lossy = true;
    bytes += body;
    return true;
}
