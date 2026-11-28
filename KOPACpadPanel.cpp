// KOPACpadPanel.cpp -- Embeddable KOPACpad editor panel DLL
//
// KOPACpad — modern Notepad clone with login authentication.
// Branding: KOPAC name and logo from the KOPAC GALLERY Win32 reference.
// Login gate: the panel requires KPSetCredentials() credentials before editing
// is available; KPAuthenticated() reports login state.
//
// Each panel window owns a KOPACpadInstance resolved from GWLP_USERDATA, so
// several panels can coexist in one process. This translation unit exports the
// public C API documented in KOPACpadPanel.h and owns every child window,
// font, brush, and document record the panel creates.
//
// Build: KOPAC_PAD_PANEL_STATIC for the static library configuration,
//        KOPAC_PAD_PANEL_EXPORTS for the DLL configuration.
//        msftedit.dll is loaded on demand by InitializeKOPACpadPanel.

#include "pch.h"

#if !defined(KOPAC_PAD_PANEL_STATIC) && !defined(KOPAC_PAD_PANEL_EXPORTS)
#define KOPAC_PAD_PANEL_EXPORTS
#endif

#include "KOPACpadPanel.h"
#include "Theme/Theme.h"
#include "Theme/Brand.h"
#include "Auth/Auth.h"
#include "OAuth/OAuth.h"
#include "Encoding/Encoding.h"

#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>
#include <commdlg.h>

#include <algorithm>
#include <climits>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

// EM_SETLANGOPTIONS documents this flag (Windows 8 and later), but the SDK's
// richedit.h does not define it.
#ifndef IMF_TKBAUTOCORRECTION
#define IMF_TKBAUTOCORRECTION 0x2000
#endif

namespace fs = std::filesystem;

// ---- Constants ----
static const wchar_t PANEL_CLASS[] = L"KOPACpadPanel";
static const wchar_t TOOLBAR_CLASS[] = L"KOPACpadToolbar";
static const wchar_t MENU_CLASS[] = L"KOPACpadMenu";
static const wchar_t APP_NAME[] = L"KOPACpad";
static const wchar_t REG_KEY[] = L"Software\\KOPACpad";

// Login (process-global). A host may still fix one user/password pair with
// KPSetCredentials; otherwise the sign-in dialog uses the Auth module.
static wchar_t g_loginUser[256] = L"";
static wchar_t g_loginPass[256] = L"";
static bool g_authenticated = false;
// Who is signed in; written into every document this process creates.
static std::wstring g_currentUser;
// Google display name of the signed-in account; empty for local accounts.
static std::wstring g_currentDisplayName;

// Control IDs (same values as the standalone, kept for compatibility)
#define IDC_EDIT 1001
#define IDC_SEARCH_FIND 1010
#define IDC_SEARCH_REPL 1011
#define IDC_SEARCH_NEXT 1012
#define IDC_SEARCH_PREV 1013
#define IDC_SEARCH_CLOSE 1014
#define IDC_SEARCH_CASE 1015
#define IDC_SEARCH_REPL_ONE 1016
#define IDC_SEARCH_REPL_ALL 1017
#define IDC_TB_MENU 1100
#define IDC_TB_NEW 1101
#define IDC_TB_OPEN 1102
#define IDC_TB_SAVE 1103
#define IDC_TB_UNDO 1104
#define IDC_TB_REDO 1105
#define IDC_TB_FIND 1106
#define IDC_TB_ZOOM_OUT 1107
#define IDC_TB_ZOOM_IN 1108
#define IDC_TB_WRAP 1109
// IDM_* match KP_CMD_* values in the public header
#define IDM_NEW KP_CMD_NEW
#define IDM_OPEN KP_CMD_OPEN
#define IDM_SAVE KP_CMD_SAVE
#define IDM_SAVEAS KP_CMD_SAVEAS
#define IDM_EXIT KP_CMD_EXIT
#define IDM_UNDO KP_CMD_UNDO
#define IDM_REDO KP_CMD_REDO
#define IDM_CUT KP_CMD_CUT
#define IDM_COPY KP_CMD_COPY
#define IDM_PASTE KP_CMD_PASTE
#define IDM_DELETE KP_CMD_DELETE
#define IDM_SELECTALL KP_CMD_SELECTALL
#define IDM_DATETIME KP_CMD_DATETIME
#define IDM_FIND KP_CMD_FIND
#define IDM_REPLACE KP_CMD_REPLACE
#define IDM_FINDNEXT KP_CMD_FINDNEXT
#define IDM_WRAP KP_CMD_WRAP
#define IDM_FONT KP_CMD_FONT
#define IDM_ZOOM_IN KP_CMD_ZOOM_IN
#define IDM_ZOOM_OUT KP_CMD_ZOOM_OUT
#define IDM_ZOOM_RESET KP_CMD_ZOOM_RESET
#define IDM_STATUS KP_CMD_STATUS
#define IDM_TOOLBAR KP_CMD_TOOLBAR
#define IDM_THEME_SYSTEM KP_CMD_THEME_SYSTEM
#define IDM_THEME_LIGHT KP_CMD_THEME_LIGHT
#define IDM_THEME_DARK KP_CMD_THEME_DARK
#define IDM_NEW_WINDOW KP_CMD_NEW_WINDOW
#define IDM_PAGE_SETUP KP_CMD_PAGE_SETUP
#define IDM_PRINT KP_CMD_PRINT
#define IDM_FIND_PREV KP_CMD_FIND_PREV
#define IDM_GOTO KP_CMD_GOTO
#define IDM_HELP KP_CMD_HELP
#define IDM_SAVE_ALL KP_CMD_SAVE_ALL
#define IDM_CLOSE_TAB KP_CMD_CLOSE_TAB
#define IDM_CLOSE_WINDOW KP_CMD_CLOSE_WINDOW
#define IDM_SPELLCHECK KP_CMD_SPELLCHECK
#define IDM_AUTOCORRECT KP_CMD_AUTOCORRECT
#define IDM_OPEN_IN_TAB KP_CMD_OPEN_IN_TAB
#define IDM_OPEN_IN_WINDOW KP_CMD_OPEN_IN_WINDOW
#define IDM_ACCENT_FIRST KP_CMD_ACCENT_FIRST
#define IDM_DOC_INFO KP_CMD_DOC_INFO
#define IDM_SIGN_OUT KP_CMD_SIGN_OUT
// Themed-menu pages. Choosing one opens that page in place of the current one.
#define IDM_PAGE_FILE 5001
#define IDM_PAGE_EDIT 5002
#define IDM_PAGE_VIEW 5003
#define IDM_PAGE_SETTINGS 5004
#define IDM_PAGE_COLOURS 5005
// Encoding menus. Four purposes share one catalogue: the active document's
// encoding (applied at the next save), reopening the file in another encoding,
// and the two defaults under Settings. Commands are base + purpose * 200 +
// catalogue index; pages are base + purpose * 50 + group, with the purpose's
// root page at group kEncRootPage.
#define IDM_ENC_PURPOSE_DOC 0
#define IDM_ENC_PURPOSE_REOPEN 1
#define IDM_ENC_PURPOSE_NEW 2
#define IDM_ENC_PURPOSE_OPEN 3
#define IDM_ENC_PURPOSES 4
#define IDM_ENC_FIRST 6000
#define IDM_ENC_SPAN 200
#define IDM_ENC_OPEN_AUTO 6900
#define IDM_PAGE_ENC_FIRST 5100
#define IDM_PAGE_ENC_SPAN 50
static const int kEncRootPage = 49;
#define IDM_ABOUT 2050
#define IDM_TB_DOCK_TOP 3001
#define IDM_TB_DOCK_BOTTOM 3002
#define IDM_TB_DOCK_LEFT 3003
#define IDM_TB_DOCK_RIGHT 3004
#define IDM_TB_DOCK_FLOAT 3005
#define IDM_TB_SIZE_SMALL 3011
#define IDM_TB_SIZE_MEDIUM 3012
#define IDM_TB_SIZE_LARGE 3013
#define IDM_TAB_RENAME 4001
#define IDM_TAB_CLOSE 4002
#define IDM_TAB_CLOSE_OTHERS 4003
#define IDM_TAB_CLOSE_RIGHT 4004
#define IDM_TAB_CLOSE_ALL 4005
#define IDM_TAB_SAVE_AS 4006
#define IDM_TAB_REVEAL 4007
#define IDM_TAB_COPY_PATH 4008
#define WM_RENAME_COMMIT (WM_APP + 1)

// ---- Enums ----
enum ToolbarDock
{
    TBDOCK_TOP = 0,
    TBDOCK_BOTTOM,
    TBDOCK_LEFT,
    TBDOCK_RIGHT,
    TBDOCK_FLOAT
};
enum ToolbarSize
{
    TBSIZE_SMALL = 0,
    TBSIZE_MEDIUM,
    TBSIZE_LARGE
};

// ---- Text encoding / line endings ----

// TextEncoding comes from Encoding/Encoding.h: a code page plus a BOM flag,
// recorded when a file is read so Save writes back the same bytes.

/// Line ending reported in the status bar and applied when saving.
enum class LineEnding
{
    Crlf,
    Lf,
    Cr
};

static const wchar_t *LineEndingName(LineEnding eol)
{
    switch (eol)
    {
    case LineEnding::Lf:
        return L"Unix (LF)";
    case LineEnding::Cr:
        return L"Macintosh (CR)";
    default:
        return L"Windows (CRLF)";
    }
}

// ---- Document model ----
struct Document
{
    HWND hEdit = nullptr;
    std::wstring filePath;
    std::wstring titleOverride;
    bool modified = false;
    int zoom = 100;
    bool wordWrap = true;
    bool readOnly = false;
    TextEncoding encoding;
    LineEnding eol = LineEnding::Crlf;
    // Authorship. createdBy is the signed-in user when the document was made in
    // KOPACpad; for files from elsewhere it stays empty until a stamp is found.
    std::wstring createdBy;
    std::wstring createdAt;
    std::wstring modifiedBy;
    std::wstring modifiedAt;

    std::wstring Title() const
    {
        std::wstring name;
        if (!titleOverride.empty())
            name = titleOverride;
        else if (filePath.empty())
            name = L"Untitled";
        else
        {
            size_t p = filePath.find_last_of(L"\\/");
            name = (p == std::wstring::npos) ? filePath : filePath.substr(p + 1);
        }
        if (modified)
            name = L"\u25CF " + name;
        return name;
    }
    std::wstring RenameInitial() const
    {
        if (!titleOverride.empty())
            return titleOverride;
        if (filePath.empty())
            return L"Untitled";
        fs::path p(filePath);
        std::wstring stem = p.stem().wstring();
        return stem.empty() ? p.filename().wstring() : stem;
    }
};

// ---- Tab hit-test / menu / button types ----
struct TabRect
{
    RECT rc;
    RECT rcClose;
    int index = -1;
};

struct MenuItem
{
    int id = 0;
    std::wstring label;
    std::wstring shortcut;
    bool separator = false;
    bool checked = false;
    bool disabled = false;
    bool heading = false;   // section caption; not selectable
    bool submenu = false;   // opens another menu page; drawn with a chevron
    bool hasSwatch = false; // draws `swatch` as a colour dot before the label
    COLORREF swatch = 0;
};

struct KOPACpadInstance;

/// One open level of a themed menu: the dropdown itself, or a cascade opened
/// beside a `submenu` row of the level before it. Each level is its own popup
/// window, whose GWLP_USERDATA points here.
struct MenuLevel
{
    KOPACpadInstance *inst = nullptr; // borrowed
    HWND wnd = nullptr;               // owned; destroyed with the level
    std::vector<MenuItem> items;
    int depth = 0;         // 0 for the dropdown
    int hot = -1;          // row under the pointer or the keyboard
    int openRow = -1;      // row whose cascade is open as the next level
    bool tracking = false; // TME_LEAVE requested
};

enum class Icon
{
    New,
    Open,
    Save,
    Undo,
    Redo,
    Find,
    Menu,
    ZoomIn,
    ZoomOut,
    Wrap,
    Close,
    ChevronDown,
    Case,
    Replace,
    ReplaceAll,
    Prev,
    Next,
    Check,
    Plus,
};

struct BtnStyle
{
    Icon icon;
    bool chipBg;
    bool rail;
    bool active;
    COLORREF fg;
};

// ---- Instance context -- replaces all former globals ----
struct KOPACpadInstance
{
    // Window handles
    HWND hSelf = nullptr;
    HWND hParent = nullptr;
    HINSTANCE hInst = nullptr;
    int instanceId = 0;

    // Documents
    std::vector<Document *> docs;
    int activeDoc = -1;

    // Aliases to the active document
    HWND hEdit = nullptr;
    std::wstring currentFile;
    bool modified = false;
    int zoom = 100;
    bool wordWrap = true;
    bool readOnly = false;

    // Search bar state
    bool searchOpen = false;
    bool replaceOpen = false;
    bool searchCase = false;
    HWND hSearchFind = nullptr;
    HWND hSearchRepl = nullptr;
    HWND hSearchNext = nullptr;
    HWND hSearchPrev = nullptr;
    HWND hSearchClose = nullptr;
    HWND hSearchCase = nullptr;
    HWND hSearchReplOne = nullptr;
    HWND hSearchReplAll = nullptr;

    // Toolbar state
    ToolbarDock tbDock = TBDOCK_TOP;
    ToolbarSize tbSize = TBSIZE_MEDIUM;
    bool tbFloatHoriz = true;
    bool tbVisible = true;
    HFONT iconFont = nullptr;
    HWND hToolbarHost = nullptr;
    HWND hTbBtns[10] = {};
    HWND hotBtn = nullptr;

    // Tab bar state
    std::vector<TabRect> tabRects;
    RECT tabNewBtnRect{};
    int tabHot = -1;
    int tabCloseHot = -1;
    bool trackingMouse = false;

    // Inline rename state
    HWND hRenameEdit = nullptr;
    int renamingTab = -1;

    // Layout rects
    RECT tabBarRect{};
    RECT searchRect{};
    RECT statusRect{};
    RECT editRect{};

    // Display state
    bool showStatus = true;
    int dpi = 96;

    // Page setup margins in thousandths of an inch (PSD_INTHOUSANDTHSOFINCHES).
    RECT pageMargins = {750, 750, 750, 750};

    // Fonts
    HFONT font = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    LOGFONTW logFont{};

    // Theme
    ThemePalette theme;
    ThemeMode themeMode = ThemeMode::Dark;
    bool darkMode = true;
    bool customTheme = false;
    int accent = kDefaultAccent;

    // Notepad settings
    bool spellCheck = true;
    bool autoCorrect = true;
    bool openInNewWindow = false; // Settings > Opening files
    // Settings > Encoding. Opening either detects the encoding (BOM, UTF-16
    // pattern, strict UTF-8, then the system ANSI code page) or uses
    // openEncoding for every file. New documents are saved in newEncoding.
    bool openAutoDetect = true;
    TextEncoding openEncoding;
    TextEncoding newEncoding;
    // Set when the editor's WM_KEYDOWN ran a shortcut; the WM_CHAR that
    // TranslateMessage already queued (Ctrl+H is a backspace) is dropped.
    bool swallowChar = false;

    // Callback
    KPNOTIFYPROC notifyProc = nullptr;
    void *notifyUserData = nullptr;

    // Suppressed shortcuts
    std::unordered_set<int> suppressedCmds;

    // Menu state (transient, per ShowThemedMenu call)
    // menuLevels[0] is the dropdown; each further entry is a cascade opened
    // from a `submenu` row of the level before it. Owned; empty when closed.
    bool menuDone = false;
    int menuResult = 0;
    std::vector<MenuLevel *> menuLevels;
    std::vector<MenuItem> (*menuPages)(KOPACpadInstance *, int) = nullptr;
    int menuItemH = 0;
    int menuPadY = 0;

    // Child mode (WS_CHILD)
    bool isChild = false;

    // Host-managed settings (skip registry)
    bool hostManaged = false;

    // Static brush for WM_CTLCOLOR* (per-instance to match theme)
    HBRUSH brSearchBg = nullptr;
    HBRUSH brAppBg = nullptr;

    // Instance ID counter
    static int s_nextId;
};

int KOPACpadInstance::s_nextId = 1;

// ---- Process-global state (shared across all panel instances) ----
static HINSTANCE g_hInst = nullptr;
static bool g_classesRegistered = false;
static HMODULE g_msftedit = nullptr;

// ---- Instance resolution ----
static KOPACpadInstance *GetInstance(HWND hWnd)
{
    if (!hWnd)
        return nullptr;
    return reinterpret_cast<KOPACpadInstance *>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
}

static inline int Dpi(KOPACpadInstance *inst, int value)
{
    return ScaleMetric(value, inst->dpi);
}

// ---- String helpers ----
static std::wstring Widen(const std::string &s)
{
    if (s.empty())
        return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}
static std::string ToUtf8(const std::wstring &w)
{
    if (w.empty())
        return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}
static std::wstring BaseNameW(const std::wstring &path)
{
    size_t p = path.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? path : path.substr(p + 1);
}

// ---- Registry helpers (only used in standalone mode) ----
static std::wstring RegReadStr(const wchar_t *name, const std::wstring &def)
{
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return def;
    wchar_t buf[512];
    DWORD sz = sizeof(buf);
    DWORD type = REG_SZ;
    std::wstring out = def;
    if (RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS)
    {
        out.assign(buf, sz / sizeof(wchar_t) - 1);
    }
    RegCloseKey(k);
    return out;
}
static void RegWriteStr(const wchar_t *name, const std::wstring &val)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &k,
                        nullptr) != ERROR_SUCCESS)
        return;
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)val.c_str(),
                   (DWORD)((val.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}
static int RegReadInt(const wchar_t *name, int def)
{
    try
    {
        return std::stoi(RegReadStr(name, std::to_wstring(def)));
    }
    catch (...)
    {
        return def;
    }
}

// ---- Notification helper ----
static void FireNotify(KOPACpadInstance *inst, UINT code, int tabIndex)
{
    if (!inst)
        return;
    if (inst->notifyProc)
    {
        KPNotify n = {};
        n.hPanel = inst->hSelf;
        n.instanceId = inst->instanceId;
        n.code = code;
        n.tabIndex = tabIndex;
        n.userData = inst->notifyUserData;
        inst->notifyProc(&n);
    }
    else if (inst->hParent)
    {
        NMHDR nmh = {};
        nmh.hwndFrom = inst->hSelf;
        nmh.idFrom = (ULONG_PTR)inst->instanceId;
        nmh.code = code;
        SendMessageW(inst->hParent, WM_NOTIFY, (WPARAM)nmh.idFrom, (LPARAM)&nmh);
    }
}

// ---- GDI helpers (theme-aware via instance) ----
static void FillSolid(HDC hdc, const RECT &rc, COLORREF c)
{
    HBRUSH br = CreateSolidBrush(c);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}
static void FillRoundRect(HDC hdc, const RECT &rc, int radius, COLORREF fill)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);
}
static void StrokeRoundRect(HDC hdc, const RECT &rc, int radius, COLORREF stroke)
{
    HBRUSH br = (HBRUSH)GetStockObject(NULL_BRUSH);
    HPEN pen = CreatePen(PS_SOLID, 1, stroke);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(pen);
}

// ---- Off-screen painting ----

/// Owns a memory DC and bitmap covering `area` of a target DC. Drawing through
/// Dc() uses the target's coordinates; Present() copies the finished frame to the
/// target in one BitBlt, so a surface painted in layers never shows a half-drawn
/// state. If either GDI object cannot be created, Dc() falls back to the target and
/// painting stays direct instead of failing.
class MemoryCanvas
{
public:
    MemoryCanvas(HDC target, const RECT &area) : m_target(target), m_area(area)
    {
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        if (!target || width <= 0 || height <= 0)
            return;
        m_mem = CreateCompatibleDC(target);
        if (!m_mem)
            return;
        m_bitmap = CreateCompatibleBitmap(target, width, height);
        if (!m_bitmap)
        {
            DeleteDC(m_mem);
            m_mem = nullptr;
            return;
        }
        m_previous = SelectObject(m_mem, m_bitmap);
        SetViewportOrgEx(m_mem, -area.left, -area.top, nullptr);
    }
    ~MemoryCanvas() { Reset(); }

    MemoryCanvas(const MemoryCanvas &) = delete;
    MemoryCanvas &operator=(const MemoryCanvas &) = delete;
    MemoryCanvas(MemoryCanvas &&other) noexcept { *this = static_cast<MemoryCanvas &&>(other); }
    MemoryCanvas &operator=(MemoryCanvas &&other) noexcept
    {
        if (this != &other)
        {
            Reset();
            m_target = other.m_target;
            m_area = other.m_area;
            m_mem = other.m_mem;
            m_bitmap = other.m_bitmap;
            m_previous = other.m_previous;
            other.m_mem = nullptr;
            other.m_bitmap = nullptr;
            other.m_previous = nullptr;
        }
        return *this;
    }

    HDC Dc() const { return m_mem ? m_mem : m_target; }

    /// Copies the canvas to the target. Safe to call when the canvas fell back.
    void Present()
    {
        if (!m_mem)
            return;
        BitBlt(m_target, m_area.left, m_area.top, m_area.right - m_area.left,
               m_area.bottom - m_area.top, m_mem, m_area.left, m_area.top, SRCCOPY);
    }

    /// Releases the memory DC and bitmap without presenting.
    void Reset()
    {
        if (m_mem)
        {
            SelectObject(m_mem, m_previous);
            DeleteDC(m_mem);
            m_mem = nullptr;
        }
        if (m_bitmap)
        {
            DeleteObject(m_bitmap);
            m_bitmap = nullptr;
        }
        m_previous = nullptr;
    }

private:
    HDC m_target = nullptr; // borrowed
    RECT m_area = {};
    HDC m_mem = nullptr;       // owned
    HBITMAP m_bitmap = nullptr; // owned
    HGDIOBJ m_previous = nullptr;
};
static void Circle(HDC hdc, int cx, int cy, int r, COLORREF fill)
{
    HBRUSH br = CreateSolidBrush(fill);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
}

// ---- Branded dialogs ----
//
// The dialogs we own are painted from the same palette as the panel, so the
// brand continues past the main window: black surface, accent colour, owner-drawn
// buttons. Only one modal dialog exists at a time, so the brushes are shared and
// rebuilt for each dialog. System dialogs (Print, Page Setup, font, file) belong
// to Windows and keep their native look.

static const wchar_t kAppVersion[] = L"1.8.1";

static ThemePalette s_dialogPalette = {};
static bool s_dialogPaletteReady = false;
static HBRUSH s_dialogBgBrush = nullptr;
static HBRUSH s_dialogFieldBrush = nullptr;
static HFONT s_dialogTitleFont = nullptr;
static HBITMAP s_badgeBitmap = nullptr;  // owned; the badge as drawn, in Sky
static HBITMAP s_badgeTinted = nullptr;  // owned; the badge in s_badgeTint
static COLORREF s_badgeTint = CLR_INVALID;

static int DialogDpi(HWND hDlg)
{
    using GetDpiForWindowFn = UINT(WINAPI *)(HWND);
    static GetDpiForWindowFn getDpi = reinterpret_cast<GetDpiForWindowFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (getDpi && hDlg)
    {
        const UINT dpi = getDpi(hDlg);
        if (dpi >= 96)
            return (int)dpi;
    }
    return 96;
}

static bool PaletteIsDark(const ThemePalette &palette)
{
    const int luminance = (GetRValue(palette.BgApp) * 299 + GetGValue(palette.BgApp) * 587 +
                           GetBValue(palette.BgApp) * 114) /
                          1000;
    return luminance < 128;
}

/// Selects the palette the next dialog paints with, in the panel's accent.
/// Before any panel exists (the sign-in dialog) the default accent is used.
static void UseDialogPalette(int accent)
{
    // Branded dialogs keep the logo's black backdrop in every app theme, so the
    // badge bitmap sits on the page instead of in a visible tile. The backdrop is
    // dark, so the accent always takes its dark tuning.
    s_dialogPalette = GetPalette(true, accent);
    s_dialogPalette.BgApp = RGB(0, 0, 0);
    s_dialogPaletteReady = true;
}

/// The accent the standalone app saved last time, so the sign-in dialog, which
/// opens before any panel exists, already wears the user's colour.
static int SavedAccent()
{
    const int accent = RegReadInt(L"Accent", kDefaultAccent);
    return (accent >= 0 && accent < kAccentCount) ? accent : kDefaultAccent;
}

static const ThemePalette &DialogPalette()
{
    if (!s_dialogPaletteReady)
        UseDialogPalette(SavedAccent());
    return s_dialogPalette;
}

static void CenterDialog(HWND hDlg)
{
    RECT dialog = {};
    RECT anchor = {};
    GetWindowRect(hDlg, &dialog);
    HWND owner = GetWindow(hDlg, GW_OWNER);
    if (owner && IsWindowVisible(owner))
        GetWindowRect(owner, &anchor);
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &anchor, 0);
    const int width = dialog.right - dialog.left;
    const int height = dialog.bottom - dialog.top;
    const int x = anchor.left + ((anchor.right - anchor.left) - width) / 2;
    const int y = anchor.top + ((anchor.bottom - anchor.top) - height) / 2;
    SetWindowPos(hDlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/// The KOPAC badge recoloured to the accent of the dialog being opened, so the
/// logo always matches the colour picked in Settings. The tinted copy is kept
/// until the accent changes; only one branded dialog is open at a time, so no
/// visible dialog still shows the copy that is replaced.
static HBITMAP BadgeBitmap()
{
    if (!s_badgeBitmap)
    {
        HMODULE module = g_hInst ? g_hInst : GetModuleHandleW(nullptr);
        s_badgeBitmap = (HBITMAP)LoadImageW(module, MAKEINTRESOURCEW(IDB_BADGE), IMAGE_BITMAP, 0,
                                            0, LR_CREATEDIBSECTION);
    }
    if (!s_badgeBitmap)
        return nullptr;
    // Sky goes through the same 24-bit copy, so every accent hands the STATIC
    // the same kind of bitmap.
    const COLORREF accent = DialogPalette().Accent;
    if (!s_badgeTinted || s_badgeTint != accent)
    {
        HBITMAP tinted = CreateTintedBitmap(s_badgeBitmap, accent);
        if (!tinted)
            return s_badgeBitmap;
        if (s_badgeTinted)
            DeleteObject(s_badgeTinted);
        s_badgeTinted = tinted;
        s_badgeTint = accent;
    }
    return s_badgeTinted;
}

static HFONT DialogTitleFont(HWND hDlg)
{
    if (!s_dialogTitleFont)
    {
        const int dpi = DialogDpi(hDlg);
        s_dialogTitleFont = CreateFontW(-MulDiv(13, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                                        FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                        L"Segoe UI");
    }
    return s_dialogTitleFont;
}

// Sign-in dialogs open other dialogs on top of themselves, so the shared
// brushes live until the outermost branded dialog closes.
static int s_dialogDepth = 0;

static void BeginDialogTheme(HWND hDlg)
{
    const ThemePalette &palette = DialogPalette();
    if (s_dialogDepth++ == 0)
    {
        if (s_dialogBgBrush)
            DeleteObject(s_dialogBgBrush);
        if (s_dialogFieldBrush)
            DeleteObject(s_dialogFieldBrush);
        s_dialogBgBrush = CreateSolidBrush(palette.BgApp);
        s_dialogFieldBrush = CreateSolidBrush(palette.BgCard);
    }
    const bool dark = PaletteIsDark(palette);
    ApplyTitleBarTheme(hDlg, dark);
    for (HWND child = GetWindow(hDlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        ApplyControlTheme(child, dark);
    CenterDialog(hDlg);
}

static void EndDialogTheme()
{
    if (s_dialogDepth > 0 && --s_dialogDepth > 0)
        return;
    if (s_dialogBgBrush)
    {
        DeleteObject(s_dialogBgBrush);
        s_dialogBgBrush = nullptr;
    }
    if (s_dialogFieldBrush)
    {
        DeleteObject(s_dialogFieldBrush);
        s_dialogFieldBrush = nullptr;
    }
    if (s_dialogTitleFont)
    {
        DeleteObject(s_dialogTitleFont);
        s_dialogTitleFont = nullptr;
    }
}

/// Handles the WM_CTLCOLOR* family for a branded dialog. Returns false when the
/// message is not a colour request, so the caller falls through to its own switch.
static bool PaintDialogControl(UINT msg, WPARAM wParam, LPARAM lParam, INT_PTR &result)
{
    if (!s_dialogBgBrush || !s_dialogFieldBrush)
        return false;
    const ThemePalette &palette = DialogPalette();
    HDC dc = reinterpret_cast<HDC>(wParam);
    switch (msg)
    {
    case WM_CTLCOLORDLG:
        result = (INT_PTR)s_dialogBgBrush;
        return true;
    case WM_CTLCOLORSTATIC:
    {
        const HWND control = reinterpret_cast<HWND>(lParam);
        const int id = control ? GetDlgCtrlID(control) : 0;
        const bool field = control && id == IDC_HELP_TEXT;
        const bool subtitle =
            control && (id == IDC_LOGIN_STATIC || id == IDC_LOGIN_STATUS || id == IDC_LOGIN_OR ||
                        id == IDC_SIGNUP_STATUS || id == IDC_SETUP_NOTE || id == IDC_SETUP_MNOTE ||
                        id == IDC_SETUP_STATUS);
        SetTextColor(dc, subtitle ? palette.TextMid : palette.TextHi);
        SetBkColor(dc, field ? palette.BgCard : palette.BgApp);
        SetBkMode(dc, field ? OPAQUE : TRANSPARENT);
        result = (INT_PTR)(field ? s_dialogFieldBrush : s_dialogBgBrush);
        return true;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor(dc, palette.TextHi);
        SetBkColor(dc, palette.BgCard);
        SetBkMode(dc, OPAQUE);
        result = (INT_PTR)s_dialogFieldBrush;
        return true;
    }
    return false;
}

/// Draws an owner-draw check box: a square that fills with the accent and takes
/// a tick when checked, with its label beside it.
static void PaintDialogCheckbox(const DRAWITEMSTRUCT *item)
{
    const ThemePalette &palette = DialogPalette();
    const int dpi = DialogDpi(item->hwndItem);
    HDC dc = item->hDC;
    RECT outer = item->rcItem;
    FillSolid(dc, outer, palette.BgApp);
    const bool checked = SendMessageW(item->hwndItem, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    const int size = MulDiv(13, dpi, 96);
    RECT box = {outer.left + 1, (outer.top + outer.bottom - size) / 2, outer.left + 1 + size,
                (outer.top + outer.bottom + size) / 2};
    const int radius = MulDiv(3, dpi, 96);
    const COLORREF accent = disabled ? palette.TextLow : palette.Accent;
    const int luminance =
        (GetRValue(accent) * 299 + GetGValue(accent) * 587 + GetBValue(accent) * 114) / 1000;
    FillRoundRect(dc, box, radius, checked ? accent : palette.BgCard);
    StrokeRoundRect(dc, box, radius, checked ? accent : palette.Border);
    if (checked)
    {
        // Light accents (Sky, Amber, Green) need a dark tick to stay readable.
        const COLORREF tick = luminance > 140 ? palette.BgApp : palette.TextHi;
        HPEN pen = CreatePen(PS_SOLID, MulDiv(2, dpi, 96), tick);
        HGDIOBJ previous = pen ? SelectObject(dc, pen) : nullptr;
        if (previous)
        {
            const int inset = size / 4;
            const POINT points[3] = {{box.left + inset / 2, (box.top + box.bottom) / 2},
                                     {box.left + size / 2, box.bottom - inset},
                                     {box.right - inset / 2, box.top + inset}};
            Polyline(dc, points, 3);
            SelectObject(dc, previous);
        }
        if (pen)
            DeleteObject(pen);
    }

    wchar_t label[128] = L"";
    GetWindowTextW(item->hwndItem, label, 128);
    HFONT font = (HFONT)SendMessageW(item->hwndItem, WM_GETFONT, 0, 0);
    HGDIOBJ previousFont = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? palette.TextLow : palette.TextHi);
    RECT text = {box.right + MulDiv(7, dpi, 96), outer.top, outer.right, outer.bottom};
    DrawTextW(dc, label, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (item->itemState & ODS_FOCUS)
    {
        RECT focus = text;
        InflateRect(&focus, -MulDiv(2, dpi, 96), -MulDiv(2, dpi, 96));
        DrawFocusRect(dc, &focus);
    }
    if (previousFont)
        SelectObject(dc, previousFont);
}

/// Draws an owner-draw button: solid accent for the primary action, outlined
/// for the secondary one.
static void PaintDialogButton(const DRAWITEMSTRUCT *item)
{
    if (!item || item->CtlType != ODT_BUTTON)
        return;
    if (item->CtlID == IDC_LOGIN_REMEMBER || item->CtlID == IDC_SIGNUP_REMEMBER)
    {
        PaintDialogCheckbox(item);
        return;
    }
    const ThemePalette &palette = DialogPalette();
    const int dpi = DialogDpi(item->hwndItem);
    HDC dc = item->hDC;
    RECT outer = item->rcItem;
    FillSolid(dc, outer, palette.BgApp);
    RECT box = {outer.left + 1, outer.top + 1, outer.right - 1, outer.bottom - 1};
    const bool primary = (item->CtlID == IDOK || item->CtlID == IDC_LOGIN_OK);
    // The provider buttons follow Google's and Microsoft's outline style: a
    // light face with a border and dark text, set apart from the app's own
    // accent action.
    const bool provider = item->CtlID == IDC_LOGIN_GOOGLE || item->CtlID == IDC_LOGIN_MICROSOFT;
    const bool down = (item->itemState & ODS_SELECTED) != 0;
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    COLORREF fill = palette.BgBtn;
    if (!disabled)
    {
        if (provider)
            fill = down ? palette.TextMid : palette.TextHi;
        else if (primary)
            fill = down ? RGB(GetRValue(palette.Accent) * 80 / 100,
                              GetGValue(palette.Accent) * 80 / 100,
                              GetBValue(palette.Accent) * 80 / 100)
                         : palette.Accent;
        else if (down)
            fill = palette.BgBtnHi;
    }
    const int radius = MulDiv(7, dpi, 96);
    FillRoundRect(dc, box, radius, fill);
    if (!primary)
        StrokeRoundRect(dc, box, radius, palette.Border);

    wchar_t label[128] = L"";
    GetWindowTextW(item->hwndItem, label, 128);
    HFONT font = (HFONT)SendMessageW(item->hwndItem, WM_GETFONT, 0, 0);
    HGDIOBJ previous = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    if (provider && !disabled)
        SetTextColor(dc, palette.BgApp);
    else if (primary)
    {
        // Light accents (Sky, Amber, Green) need dark text to stay readable.
        const COLORREF accent = palette.Accent;
        const int luminance =
            (GetRValue(accent) * 299 + GetGValue(accent) * 587 + GetBValue(accent) * 114) / 1000;
        SetTextColor(dc, luminance > 140 ? palette.BgApp : palette.TextHi);
    }
    else
        SetTextColor(dc, disabled ? palette.TextLow : palette.TextHi);
    DrawTextW(dc, label, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (item->itemState & ODS_FOCUS)
    {
        RECT focus = box;
        InflateRect(&focus, -MulDiv(4, dpi, 96), -MulDiv(4, dpi, 96));
        DrawFocusRect(dc, &focus);
    }
    if (previous)
        SelectObject(dc, previous);
}

/// Shows one of the branded dialogs, owner attached and palette selected.
static INT_PTR ShowBrandDialog(KOPACpadInstance *inst, HWND hWnd, int resourceId, DLGPROC proc)
{
    UseDialogPalette(inst ? inst->accent : kDefaultAccent);
    HINSTANCE module = (inst && inst->hInst) ? inst->hInst : GetModuleHandleW(nullptr);
    HWND owner = (inst && inst->isChild) ? inst->hParent : hWnd;
    return DialogBoxW(module, MAKEINTRESOURCEW(resourceId), owner, proc);
}

static const wchar_t kHelpText[] =
    L"Ctrl+N            New window\r\n"
    L"Ctrl+T            New tab\r\n"
    L"Ctrl+O            Open\r\n"
    L"Ctrl+S            Save\r\n"
    L"Ctrl+Shift+S      Save as\r\n"
    L"Ctrl+Alt+S        Save all\r\n"
    L"Ctrl+P            Print\r\n"
    L"Ctrl+Z / Ctrl+Y   Undo / Redo\r\n"
    L"Ctrl+X / C / V    Cut / Copy / Paste\r\n"
    L"Ctrl+A            Select all\r\n"
    L"Ctrl+F            Find\r\n"
    L"Ctrl+H            Replace\r\n"
    L"F3 / Shift+F3    Find next / previous\r\n"
    L"Ctrl+G            Go to line\r\n"
    L"Ctrl+W            Close tab\r\n"
    L"Ctrl+Shift+W      Close window\r\n"
    L"Ctrl+Tab          Next tab (Shift: previous)\r\n"
    L"Ctrl+Plus / Minus Zoom in / out\r\n"
    L"Ctrl+0            Restore default zoom\r\n"
    L"F2                Rename tab\r\n"
    L"F5                Insert time and date\r\n"
    L"F1                This help\r\n"
    L"\r\n"
    L"Drag a file onto the window to open it in a new tab.";

// ---- Icon drawing ----
// Toolbar icons are hairline strokes laid out on a 16x16 grid: a page, a folder,
// a disk, return arrows, a magnifier. That is the icon language Notepad uses,
// and every shape below is built from lines and arcs in this source rather than
// copied from any other product's artwork.
class GlyphPainter
{
public:
    GlyphPainter(HDC dc, const RECT &r, COLORREF color) : dc_(dc)
    {
        const int width = r.right - r.left;
        const int height = r.bottom - r.top;
        side_ = (width < height ? width : height) - 2;
        if (side_ < 8)
            side_ = 8;
        x0_ = r.left + ((r.right - r.left) - side_) / 2;
        y0_ = r.top + ((r.bottom - r.top) - side_) / 2;
        const int weight = side_ >= 15 ? 2 : 1;
        color_ = color;
        LOGBRUSH brush = {BS_SOLID, color, 0};
        pen_ = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                            (DWORD)weight, &brush, 0, nullptr);
        previousPen_ = SelectObject(dc_, pen_);
        previousBrush_ = SelectObject(dc_, GetStockObject(NULL_BRUSH));
        SetBkMode(dc_, TRANSPARENT);
    }

    ~GlyphPainter()
    {
        SelectObject(dc_, previousBrush_);
        SelectObject(dc_, previousPen_);
        if (pen_)
            DeleteObject(pen_);
    }

    GlyphPainter(const GlyphPainter &) = delete;
    GlyphPainter &operator=(const GlyphPainter &) = delete;

    int X(double u) const { return x0_ + (int)(u * side_ / 16.0 + 0.5); }
    int Y(double v) const { return y0_ + (int)(v * side_ / 16.0 + 0.5); }
    int Span(double units) const { return (int)(units * side_ / 16.0 + 0.5); }

    void Line(double x1, double y1, double x2, double y2)
    {
        MoveToEx(dc_, X(x1), Y(y1), nullptr);
        LineTo(dc_, X(x2), Y(y2));
    }

    /// Strokes a path given as x,y pairs in grid units.
    void Path(const double *units, int points)
    {
        POINT buffer[32];
        if (points > 32)
            points = 32;
        for (int i = 0; i < points; ++i)
        {
            buffer[i].x = X(units[i * 2]);
            buffer[i].y = Y(units[i * 2 + 1]);
        }
        Polyline(dc_, buffer, points);
    }

    void Circle(double cx, double cy, double radius)
    {
        Ellipse(dc_, X(cx - radius), Y(cy - radius), X(cx + radius), Y(cy + radius));
    }

    void Box(double x1, double y1, double x2, double y2)
    {
        Rectangle(dc_, X(x1), Y(y1), X(x2), Y(y2));
    }

    void RoundBox(double x1, double y1, double x2, double y2, double radius)
    {
        RoundRect(dc_, X(x1), Y(y1), X(x2), Y(y2), Span(radius), Span(radius));
    }

    /// Solid triangular arrowhead; small arrow tips need to be filled to stay
    /// readable at 16px.
    void Head(double tipX, double tipY, double ax, double ay, double bx, double by)
    {
        POINT triangle[3] = {{X(tipX), Y(tipY)}, {X(ax), Y(ay)}, {X(bx), Y(by)}};
        HBRUSH brush = CreateSolidBrush(color_);
        HGDIOBJ previous = SelectObject(dc_, brush);
        Polygon(dc_, triangle, 3);
        SelectObject(dc_, previous);
        DeleteObject(brush);
    }

private:
    HDC dc_;
    COLORREF color_ = RGB(0, 0, 0);
    int x0_ = 0;
    int y0_ = 0;
    int side_ = 16;
    HPEN pen_ = nullptr;
    HGDIOBJ previousPen_ = nullptr;
    HGDIOBJ previousBrush_ = nullptr;
};

static void DrawIcon(HDC hdc, KOPACpadInstance *inst, Icon icon, const RECT &r, COLORREF color, int)
{
    if (!inst)
        return;
    GlyphPainter g(hdc, r, color);
    switch (icon)
    {
    case Icon::New:
    {
        static const double page[] = {4.6, 2.6, 9.4, 2.6, 11.6, 4.8,
                                      11.6, 13.4, 4.6, 13.4, 4.6, 2.6};
        g.Path(page, 6);
        static const double fold[] = {9.4, 2.6, 9.4, 4.8, 11.6, 4.8};
        g.Path(fold, 3);
        break;
    }
    case Icon::Open:
    {
        static const double folder[] = {2.6, 12.6, 2.6, 4.6, 6.2, 4.6, 7.8, 6.8,
                                        13.4, 6.8, 13.4, 12.6, 2.6, 12.6};
        g.Path(folder, 7);
        break;
    }
    case Icon::Save:
    {
        static const double shell[] = {3.0, 12.8, 3.0, 3.2, 11.2, 3.2,
                                       12.8, 4.8, 12.8, 12.8, 3.0, 12.8};
        g.Path(shell, 6);
        g.Box(6.2, 3.2, 9.8, 6.4);
        g.Box(5.2, 8.8, 10.8, 11.8);
        break;
    }
    case Icon::Undo:
    {
        static const double arc[] = {5.4, 9.8, 5.9, 7.8, 7.1, 6.3, 8.8, 5.8,
                                     10.5, 6.3, 11.7, 7.8, 12.2, 9.8};
        g.Path(arc, 7);
        g.Head(3.6, 9.8, 6.2, 8.3, 6.2, 11.3);
        break;
    }
    case Icon::Redo:
    {
        static const double arc[] = {10.6, 9.8, 10.1, 7.8, 8.9, 6.3, 7.2, 5.8,
                                     5.5, 6.3, 4.3, 7.8, 3.8, 9.8};
        g.Path(arc, 7);
        g.Head(12.4, 9.8, 9.8, 8.3, 9.8, 11.3);
        break;
    }
    case Icon::Find:
        g.Circle(6.8, 6.8, 4.3);
        g.Line(10.1, 10.1, 13.2, 13.2);
        break;
    case Icon::ZoomIn:
        g.Circle(6.6, 6.6, 4.4);
        g.Line(9.9, 9.9, 13.2, 13.2);
        g.Line(4.9, 6.6, 8.3, 6.6);
        g.Line(6.6, 4.9, 6.6, 8.3);
        break;
    case Icon::ZoomOut:
        g.Circle(6.6, 6.6, 4.4);
        g.Line(9.9, 9.9, 13.2, 13.2);
        g.Line(4.9, 6.6, 8.3, 6.6);
        break;
    case Icon::Menu:
        g.Line(3.4, 5.0, 12.6, 5.0);
        g.Line(3.4, 8.0, 12.6, 8.0);
        g.Line(3.4, 11.0, 12.6, 11.0);
        break;
    case Icon::Wrap:
    {
        g.Line(2.6, 4.4, 13.4, 4.4);
        static const double hook[] = {2.6, 7.8, 8.8, 7.8, 8.8, 11.2, 6.4, 11.2};
        g.Path(hook, 4);
        static const double head[] = {7.9, 10.0, 6.4, 11.2, 7.9, 12.4};
        g.Path(head, 3);
        break;
    }
    case Icon::Close:
        g.Line(4.6, 4.6, 11.4, 11.4);
        g.Line(11.4, 4.6, 4.6, 11.4);
        break;
    case Icon::ChevronDown:
    {
        static const double chevron[] = {5.2, 6.4, 8.0, 9.2, 10.8, 6.4};
        g.Path(chevron, 3);
        break;
    }
    case Icon::Case:
    {
        static const double letter[] = {4.8, 12.4, 8.0, 4.0, 11.2, 12.4};
        g.Path(letter, 3);
        g.Line(6.2, 9.4, 9.8, 9.4);
        break;
    }
    case Icon::Replace:
    {
        g.Line(3.0, 6.0, 12.6, 6.0);
        static const double right[] = {10.6, 4.5, 12.8, 6.0, 10.6, 7.5};
        g.Path(right, 3);
        g.Line(13.0, 10.0, 3.4, 10.0);
        static const double left[] = {5.4, 8.5, 3.2, 10.0, 5.4, 11.5};
        g.Path(left, 3);
        break;
    }
    case Icon::ReplaceAll:
    {
        g.Line(3.0, 5.4, 12.0, 5.4);
        static const double right[] = {10.0, 3.9, 12.2, 5.4, 10.0, 6.9};
        g.Path(right, 3);
        static const double right2[] = {11.8, 3.9, 14.0, 5.4, 11.8, 6.9};
        g.Path(right2, 3);
        g.Line(13.0, 10.6, 4.0, 10.6);
        static const double left[] = {6.0, 9.1, 3.8, 10.6, 6.0, 12.1};
        g.Path(left, 3);
        static const double left2[] = {4.2, 9.1, 2.0, 10.6, 4.2, 12.1};
        g.Path(left2, 3);
        break;
    }
    case Icon::Prev:
    {
        static const double chevron[] = {5.2, 10.0, 8.0, 7.2, 10.8, 10.0};
        g.Path(chevron, 3);
        break;
    }
    case Icon::Next:
    {
        static const double chevron[] = {5.2, 6.4, 8.0, 9.2, 10.8, 6.4};
        g.Path(chevron, 3);
        break;
    }
    case Icon::Check:
    {
        static const double check[] = {3.8, 8.4, 6.8, 11.4, 12.2, 4.6};
        g.Path(check, 3);
        break;
    }
    case Icon::Plus:
        g.Line(8.0, 4.0, 8.0, 12.0);
        g.Line(4.0, 8.0, 12.0, 8.0);
        break;
    }
}

// Forward declarations
LRESULT CALLBACK PanelWndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK ToolbarHostProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK MenuProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK RenameEditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK ToolbarBtnProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
INT_PTR CALLBACK LoginDialogProc(HWND, UINT, WPARAM, LPARAM);

void UpdateLayout(KOPACpadInstance *inst, HWND hWnd);

// Document management
static Document *Active(KOPACpadInstance *inst);
static void SyncFromActive(KOPACpadInstance *inst);
static void SyncToActive(KOPACpadInstance *inst);
void SetActiveDoc(KOPACpadInstance *inst, int index);
Document *CreateDoc(KOPACpadInstance *inst, const std::wstring &initialText,
                    const std::wstring &filePath);
static bool ConfirmSaveDoc(KOPACpadInstance *inst, Document *doc);
bool CloseDoc(KOPACpadInstance *inst, int index);
static bool CloseAllDocs(KOPACpadInstance *inst);

// Editor helpers
static int GetCaretLine(KOPACpadInstance *inst);
static int GetCaretCol(KOPACpadInstance *inst);
static int GetLineCount(KOPACpadInstance *inst);
static int GetCharCount(KOPACpadInstance *inst);
void ApplyZoom(KOPACpadInstance *inst);
void ApplyWordWrap(KOPACpadInstance *inst);
void ApplyEditorFont(KOPACpadInstance *inst);
static void UpdateTitle(KOPACpadInstance *inst);
void SetModified(KOPACpadInstance *inst, bool modified);

// File operations
static bool ReadFileText(const std::wstring &path, std::wstring &out, TextEncoding &encoding,
                         LineEnding &eol, const TextEncoding *forced);
static bool WriteFileText(const std::wstring &path, const std::wstring &text,
                          const TextEncoding &encoding, LineEnding eol);
static bool ReadDocumentFile(KOPACpadInstance *inst, const std::wstring &path, std::wstring &out,
                             TextEncoding &encoding, LineEnding &eol);
static std::wstring GetEditorText(KOPACpadInstance *inst);
void DoSave(KOPACpadInstance *inst, bool saveAs);
static void DoNewTab(KOPACpadInstance *inst);
static void DoOpen(KOPACpadInstance *inst);

// Search / Replace
static std::wstring ReadControlText(HWND h);
static bool FindNext(KOPACpadInstance *inst, bool backwards);
static int ReplaceOne(KOPACpadInstance *inst);
static int ReplaceAll(KOPACpadInstance *inst);

// Tab bar layout + paint
static void LayoutTabs(KOPACpadInstance *inst);
static void PaintTabs(KOPACpadInstance *inst, HDC hdc);
static int HitTestTab(KOPACpadInstance *inst, int x, int y, bool &onClose);

// Inline rename
LRESULT CALLBACK RenameEditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR);
void BeginRenameTab(KOPACpadInstance *inst, int index);
void CommitRename(KOPACpadInstance *inst, bool accept);

// Layout
static void LayoutSearchBar(KOPACpadInstance *inst, HDWP &batch);
static int BtnSizeFor(KOPACpadInstance *inst, ToolbarSize s);
static int GapFor(KOPACpadInstance *inst, ToolbarSize s);
static SIZE ToolbarDesiredClientSize(KOPACpadInstance *inst);
static void LayoutToolbarChildren(KOPACpadInstance *inst);
void UpdateLayout(KOPACpadInstance *inst, HWND hWnd);

// Toolbar context menu
void SetToolbarSize(KOPACpadInstance *inst, ToolbarSize size);
void SetToolbarDock(KOPACpadInstance *inst, ToolbarDock dock);
void ShowToolbarMenu(KOPACpadInstance *inst, HWND owner, int x, int y);

// Themed popup menu
LRESULT CALLBACK MenuProc(HWND h, UINT m, WPARAM w, LPARAM l);
static void EnsureMenuClass();
int ShowThemedMenuInst(KOPACpadInstance *inst, HWND owner, int x, int y,
                       const std::vector<MenuItem> &items);

// Owner-draw buttons
static bool ButtonStyleFor(KOPACpadInstance *inst, int id, BtnStyle &st);
static void DrawButton(KOPACpadInstance *inst, const DRAWITEMSTRUCT *d);
static void UpdateHotButton(KOPACpadInstance *inst, HWND parent, LPARAM lParam);
static HWND MakeButton(KOPACpadInstance *inst, HWND parent, int id, const wchar_t *text = L"");
LRESULT CALLBACK ToolbarBtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK ToolbarHostProc(HWND h, UINT m, WPARAM w, LPARAM l);

// Search visibility
void ShowSearch(KOPACpadInstance *inst, bool open, bool withReplace);

// Tab context menu
void ShowTabMenu(KOPACpadInstance *inst, int index, int x, int y);

// Command dispatch
void DispatchCommand(KOPACpadInstance *inst, HWND hWnd, int cmd);
void ShowMainMenu(KOPACpadInstance *inst, HWND hWnd);

// Editor subclass
LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR refData);

// Paint helpers
static void PaintSearchBar(KOPACpadInstance *inst, HDC hdc, const RECT &rc);
static void PaintStatusBar(KOPACpadInstance *inst, HDC hdc, const RECT &rc);

// Theme application (defined after the command dispatch; forward declared here)
static void RefreshTheme(KOPACpadInstance *inst);
static void ApplyThemeMode(KOPACpadInstance *inst, ThemeMode mode);

// WndProc
LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// DLL initialization + class registration
static void RegisterClasses();
KP_API BOOL InitializeKOPACpadPanel(HINSTANCE hInstance);

// Fonts + settings
static void CreateInstanceFonts(KOPACpadInstance *inst);
static void LoadAppSettings(KOPACpadInstance *inst);
static void InitInstance(KOPACpadInstance *inst, HWND hWnd, HWND hParent, HINSTANCE hInst,
                         KPNOTIFYPROC notifyProc, void *userData, DWORD flags);
static void ApplyProofing(KOPACpadInstance *inst, HWND hEdit);
static void OnEditorChanged(KOPACpadInstance *inst);
static bool HandleShortcut(KOPACpadInstance *inst, HWND hWnd, WPARAM key);
static void DoSaveAll(KOPACpadInstance *inst);
static void DoDocumentInfo(KOPACpadInstance *inst);
KP_API BOOL QueryCloseKOPACpadPanel(HWND hPanel);
static void LaunchWindow(KOPACpadInstance *inst, const std::wstring &path);

// DLL entry point
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID);

// Exported API
KP_API HWND CreateKOPACpadPanel(HWND hParent, const RECT *rc, int id, KPNOTIFYPROC notifyProc,
                                void *userData);
KP_API BOOL DestroyKOPACpadPanel(HWND hPanel);
KP_API BOOL ResizeKOPACpadPanel(HWND hPanel, const RECT *rc);
KP_API int GetTextW(HWND hPanel, wchar_t *buf, int bufLen);
KP_API BOOL SetTextW(HWND hPanel, const wchar_t *text);
KP_API int GetTextLengthW(HWND hPanel);
KP_API int GetSelectedTextW(HWND hPanel, wchar_t *buf, int bufLen);
KP_API BOOL SetSelectedTextW(HWND hPanel, const wchar_t *text);
KP_API int GetTabCount(HWND hPanel);
KP_API int GetActiveTab(HWND hPanel);
KP_API BOOL SetActiveTab(HWND hPanel, int index);
KP_API int OpenDocument(HWND hPanel, const wchar_t *path);
KP_API BOOL CloseTab(HWND hPanel, int index, BOOL promptSave);
KP_API int GetTabFilePathW(HWND hPanel, int index, wchar_t *buf, int bufLen);
KP_API int GetTabTitleW(HWND hPanel, int index, wchar_t *buf, int bufLen);
KP_API BOOL IsTabModified(HWND hPanel, int index);
KP_API BOOL SaveTab(HWND hPanel, int index, BOOL saveAs);
KP_API BOOL SetTheme(HWND hPanel, const KPTheme *theme);
KP_API BOOL GetTheme(HWND hPanel, KPTheme *outTheme);
KP_API BOOL SetThemeMode(HWND hPanel, int mode);
KP_API int GetThemeMode(HWND hPanel);
KP_API BOOL SetAccentColor(HWND hPanel, int accent);
KP_API BOOL SetSpellCheck(HWND hPanel, BOOL enabled);
KP_API BOOL SetAutoCorrect(HWND hPanel, BOOL enabled);
KP_API BOOL SetFontW(HWND hPanel, const LOGFONTW *logFont);
KP_API BOOL GetFontW(HWND hPanel, LOGFONTW *outLogFont);
KP_API BOOL SetWordWrap(HWND hPanel, BOOL wrap);
KP_API BOOL GetWordWrap(HWND hPanel);
KP_API BOOL SetZoom(HWND hPanel, int percent);
KP_API int GetZoom(HWND hPanel);
KP_API BOOL SetStatusBarVisible(HWND hPanel, BOOL visible);
KP_API BOOL GetStatusBarVisible(HWND hPanel);
KP_API BOOL SetToolbarVisible(HWND hPanel, BOOL visible);
KP_API BOOL GetToolbarVisible(HWND hPanel);
KP_API BOOL SetReadOnly(HWND hPanel, BOOL readOnly);
KP_API BOOL GetReadOnly(HWND hPanel);
KP_API BOOL SetNotifyProc(HWND hPanel, KPNOTIFYPROC proc, void *userData);
KP_API int GetAccelerators(KPAccel *outAccels, int maxCount);
KP_API void SetSuppressedShortcuts(HWND hPanel, const int *cmdIds, int count);

// Authentication API
KP_API BOOL KPSetCredentials(const wchar_t *user, const wchar_t *pass)
{
    if (user)
    {
        wcsncpy_s(g_loginUser, user, _TRUNCATE);
    }
    else
    {
        g_loginUser[0] = L'\0';
    }
    if (pass)
    {
        wcsncpy_s(g_loginPass, pass, _TRUNCATE);
    }
    else
    {
        g_loginPass[0] = L'\0';
    }
    g_authenticated = false;
    return TRUE;
}

KP_API BOOL KPAuthenticated(void)
{
    return g_authenticated;
}

// ========================================================================
//  Document management
// ========================================================================

static Document *Active(KOPACpadInstance *inst)
{
    if (inst->activeDoc < 0 || inst->activeDoc >= (int)inst->docs.size())
        return nullptr;
    return inst->docs[inst->activeDoc];
}

static void SyncFromActive(KOPACpadInstance *inst)
{
    Document *d = Active(inst);
    if (!d)
        return;
    inst->hEdit = d->hEdit;
    inst->currentFile = d->filePath;
    inst->modified = d->modified;
    inst->zoom = d->zoom;
    inst->wordWrap = d->wordWrap;
    inst->readOnly = d->readOnly;
}

static void SyncToActive(KOPACpadInstance *inst)
{
    Document *d = Active(inst);
    if (!d)
        return;
    d->filePath = inst->currentFile;
    d->modified = inst->modified;
    d->zoom = inst->zoom;
    d->wordWrap = inst->wordWrap;
    d->readOnly = inst->readOnly;
}

void SetActiveDoc(KOPACpadInstance *inst, int index)
{
    if (index < 0 || index >= (int)inst->docs.size())
        return;
    if (index == inst->activeDoc)
        return;
    Document *previous = nullptr;
    if (inst->activeDoc >= 0 && inst->activeDoc < (int)inst->docs.size())
    {
        SyncToActive(inst);
        previous = inst->docs[inst->activeDoc];
    }
    inst->activeDoc = index;
    SyncFromActive(inst);
    // Wrap and zoom re-render the editor, so apply them while it is still hidden,
    // then show the new editor on top before hiding the old one. Hiding first
    // exposed the bare panel for a frame on every tab switch.
    ApplyWordWrap(inst);
    ApplyZoom(inst);
    Document *doc = Active(inst);
    if (doc && doc->hEdit)
        SetWindowPos(doc->hEdit, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (previous && previous->hEdit && previous != doc)
        ShowWindow(previous->hEdit, SW_HIDE);
    if (!inst->isChild && inst->hSelf)
    {
        std::wstring title;
        if (inst->currentFile.empty())
            title = L"Untitled";
        else
            title = BaseNameW(inst->currentFile);
        if (inst->modified)
            title = L"\u25CF " + title;
        title += L"  \u2014  " + std::wstring(APP_NAME);
        SetWindowTextW(inst->hSelf, title.c_str());
    }
    if (inst->hSelf)
    {
        UpdateLayout(inst, inst->hSelf);
        InvalidateRect(inst->hSelf, nullptr, TRUE);
    }
    if (inst->hEdit)
        SetFocus(inst->hEdit);
    FireNotify(inst, KP_NOTIFY_TAB_CHANGED, index);
}

// ---- Authorship stamp ----
//
// Every document KOPACpad saves carries a small NTFS alternate data stream,
// "<file>:KOPACpad.Author", that names who created it and who saved it last.
// The stream does not change the text, so the file still opens anywhere as a
// plain text file. Copying the file to a non-NTFS drive or attaching it to an
// email drops the stream; the text is untouched either way.

static const wchar_t kAuthorStream[] = L":KOPACpad.Author";

static void ReadAuthorship(Document *doc)
{
    if (!doc || doc->filePath.empty())
        return;
    HANDLE file = CreateFileW((doc->filePath + kAuthorStream).c_str(), GENERIC_READ,
                              FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    char buffer[4096];
    DWORD got = 0;
    const BOOL ok = ReadFile(file, buffer, sizeof(buffer) - 1, &got, nullptr);
    CloseHandle(file);
    if (!ok)
        return;
    std::wstring text = Widen(std::string(buffer, got));
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos)
            end = text.size();
        std::wstring line = text.substr(start, end - start);
        if (!line.empty() && line.back() == L'\r')
            line.pop_back();
        const size_t colon = line.find(L": ");
        if (colon != std::wstring::npos)
        {
            const std::wstring key = line.substr(0, colon), value = line.substr(colon + 2);
            if (key == L"Created-By")
                doc->createdBy = value;
            else if (key == L"Created-At")
                doc->createdAt = value;
            else if (key == L"Modified-By")
                doc->modifiedBy = value;
            else if (key == L"Modified-At")
                doc->modifiedAt = value;
        }
        start = end + 1;
    }
}

static bool WriteAuthorship(const Document *doc)
{
    if (!doc || doc->filePath.empty())
        return false;
    std::wstring text = L"KOPACpad-Authorship: 1\r\n";
    if (!doc->createdBy.empty())
        text += L"Created-By: " + doc->createdBy + L"\r\nCreated-At: " + doc->createdAt + L"\r\n";
    if (!doc->modifiedBy.empty())
        text += L"Modified-By: " + doc->modifiedBy + L"\r\nModified-At: " + doc->modifiedAt +
                L"\r\n";
    const std::string bytes = ToUtf8(text);
    HANDLE file = CreateFileW((doc->filePath + kAuthorStream).c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false; // FAT, network shares without streams, read-only media
    DWORD written = 0;
    const BOOL ok = WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
    CloseHandle(file);
    return ok && written == bytes.size();
}

/// Spell check and autocorrect come from the Windows spelling service, which
/// Rich Edit reaches through the Text Services Framework.
static void ApplyProofing(KOPACpadInstance *inst, HWND hEdit)
{
    if (!hEdit)
        return;
    const LPARAM tsf = SES_USECTF | SES_CTFALLOWPROOFING;
    SendMessageW(hEdit, EM_SETEDITSTYLE, (inst->spellCheck || inst->autoCorrect) ? tsf : 0, tsf);
    LRESULT options = SendMessageW(hEdit, EM_GETLANGOPTIONS, 0, 0);
    options &= ~(LRESULT)(IMF_SPELLCHECKING | IMF_TKBAUTOCORRECTION);
    if (inst->spellCheck)
        options |= IMF_SPELLCHECKING;
    if (inst->autoCorrect)
        options |= IMF_TKBAUTOCORRECTION;
    SendMessageW(hEdit, EM_SETLANGOPTIONS, 0, options);
}

static void OnEditorChanged(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return;
    bool modified = SendMessageW(inst->hEdit, EM_GETMODIFY, 0, 0) != 0;
    if (modified != inst->modified)
    {
        inst->modified = modified;
        Document *d = Active(inst);
        if (d)
            d->modified = modified;
        UpdateTitle(inst);
        InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
        FireNotify(inst, KP_NOTIFY_MODIFIED_CHANGED, inst->activeDoc);
    }
    InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
    FireNotify(inst, KP_NOTIFY_CONTENT_CHANGED, inst->activeDoc);
}

Document *CreateDoc(KOPACpadInstance *inst, const std::wstring &initialText,
                    const std::wstring &filePath)
{
    Document *doc = new Document();
    doc->filePath = filePath;
    doc->encoding = inst->newEncoding; // a file that is read overrides this
    if (filePath.empty())
    {
        doc->createdBy = g_currentUser;
        doc->createdAt = AuthUtcNow();
    }
    else
        ReadAuthorship(doc);
    doc->zoom = inst->zoom;
    doc->wordWrap = inst->wordWrap;
    doc->readOnly = inst->readOnly;
    HWND hParent = inst->hSelf;
    doc->hEdit = CreateWindowExW(0, L"RICHEDIT50W", L"",
                                 WS_CHILD | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                                     ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                                 0, 0, 100, 100, hParent, nullptr, inst->hInst, nullptr);
    SendMessageW(doc->hEdit, EM_SETBKGNDCOLOR, 0, inst->theme.BgApp);
    SendMessageW(doc->hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(Dpi(inst, 16), Dpi(inst, 16)));
    SendMessageW(doc->hEdit, EM_SETUNDOLIMIT, 500, 0);
    // Without ENM_CHANGE Rich Edit never reports edits, so the dirty marker and
    // the save prompt on close would never see typed changes.
    SendMessageW(doc->hEdit, EM_SETEVENTMASK, 0, ENM_CHANGE);
    ApplyProofing(inst, doc->hEdit);
    ApplyControlTheme(doc->hEdit, inst->darkMode);
    SetWindowSubclass(doc->hEdit, EditProc, 1, (DWORD_PTR)inst);
    if (inst->readOnly)
        SendMessageW(doc->hEdit, EM_SETREADONLY, TRUE, 0);
    if (!initialText.empty())
    {
        SETTEXTEX st{};
        st.flags = ST_DEFAULT;
        st.codepage = 1200;
        std::wstring normalized;
        normalized.reserve(initialText.size() + 16);
        for (wchar_t c : initialText)
        {
            if (c == L'\r')
                continue;
            if (c == L'\n')
                normalized += L"\r\n";
            else
                normalized += c;
        }
        SendMessageW(doc->hEdit, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)normalized.c_str());
    }
    SendMessageW(doc->hEdit, EM_SETMODIFY, FALSE, 0);
    doc->modified = false;
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
    cf.crTextColor = inst->theme.TextHi;
    cf.yHeight = (LONG)(MulDiv(inst->logFont.lfHeight, 1440, inst->dpi));
    if (cf.yHeight < 0)
        cf.yHeight = -cf.yHeight;
    wcscpy_s(cf.szFaceName, inst->logFont.lfFaceName);
    SendMessageW(doc->hEdit, EM_SETCHARFORMAT, SCF_DEFAULT | SCF_ALL, (LPARAM)&cf);
    if (doc->wordWrap)
        SendMessageW(doc->hEdit, EM_SETTARGETDEVICE, 0, 0);
    else
        SendMessageW(doc->hEdit, EM_SETTARGETDEVICE, 0, 1);
    SendMessageW(doc->hEdit, EM_SETZOOM, (WPARAM)doc->zoom, (WPARAM)100);
    inst->docs.push_back(doc);
    return doc;
}

static bool ConfirmSaveDoc(KOPACpadInstance *inst, Document *doc)
{
    if (!doc || !doc->modified)
        return true;
    std::wstring name = doc->filePath.empty()
                            ? (doc->titleOverride.empty() ? L"Untitled" : doc->titleOverride)
                            : BaseNameW(doc->filePath);
    std::wstring msg = L"Save changes to " + name + L"?";
    HWND hOwner = inst->isChild ? inst->hParent : inst->hSelf;
    int r = MessageBoxW(hOwner, msg.c_str(), APP_NAME, MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL)
        return false;
    if (r == IDNO)
        return true;
    DoSave(inst, false);
    return !inst->modified;
}

bool CloseDoc(KOPACpadInstance *inst, int index)
{
    if (index < 0 || index >= (int)inst->docs.size())
        return false;
    if (inst->hRenameEdit && inst->renamingTab == index)
        CommitRename(inst, true);
    Document *doc = inst->docs[index];
    bool wasActive = (index == inst->activeDoc);
    if (!wasActive)
        SetActiveDoc(inst, index);
    if (doc->modified)
    {
        if (!ConfirmSaveDoc(inst, doc))
            return false;
    }
    // Raise the tab that will take over before destroying this editor, so the
    // panel background is never exposed between the two.
    if (inst->docs.size() > 1)
    {
        const int next = (index + 1 < (int)inst->docs.size()) ? index + 1 : index - 1;
        if (HWND nextEdit = inst->docs[next]->hEdit)
            SetWindowPos(nextEdit, HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    HWND h = doc->hEdit;
    doc->hEdit = nullptr;
    if (h)
        DestroyWindow(h);
    inst->docs.erase(inst->docs.begin() + index);
    delete doc;
    FireNotify(inst, KP_NOTIFY_TAB_CLOSED, index);
    if (inst->docs.empty())
    {
        inst->activeDoc = -1;
        inst->hEdit = nullptr;
        CreateDoc(inst, L"", L"");
        SetActiveDoc(inst, 0);
        return true;
    }
    int newActive;
    if (inst->activeDoc == index)
        newActive = (index < (int)inst->docs.size()) ? index : (int)inst->docs.size() - 1;
    else if (inst->activeDoc > index)
        newActive = inst->activeDoc - 1;
    else
        newActive = inst->activeDoc;
    inst->activeDoc = -1;
    SetActiveDoc(inst, newActive);
    return true;
}

static bool CloseAllDocs(KOPACpadInstance *inst)
{
    while (!inst->docs.empty())
    {
        if (!CloseDoc(inst, 0))
            return false;
    }
    return true;
}

// ========================================================================
//  Editor helpers
// ========================================================================

static int GetCaretLine(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return 1;
    DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
    return (int)SendMessageW(inst->hEdit, EM_LINEFROMCHAR, LOWORD(sel), 0) + 1;
}
static int GetCaretCol(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return 1;
    DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
    int pos = LOWORD(sel);
    int line = (int)SendMessageW(inst->hEdit, EM_LINEFROMCHAR, pos, 0);
    return pos - (int)SendMessageW(inst->hEdit, EM_LINEINDEX, line, 0) + 1;
}
static int GetLineCount(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return 1;
    int n = (int)SendMessageW(inst->hEdit, EM_GETLINECOUNT, 0, 0);
    return n < 1 ? 1 : n;
}
static int GetCharCount(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return 0;
    GETTEXTLENGTHEX gt{};
    gt.flags = GTL_NUMCHARS | GTL_PRECISE;
    gt.codepage = 1200;
    LRESULT n = SendMessageW(inst->hEdit, EM_GETTEXTLENGTHEX, (WPARAM)&gt, 0);
    return n < 0 ? 0 : (int)n;
}
void ApplyZoom(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return;
    SendMessageW(inst->hEdit, EM_SETZOOM, (WPARAM)inst->zoom, (WPARAM)100);
}
void ApplyWordWrap(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return;
    if (inst->wordWrap)
        SendMessageW(inst->hEdit, EM_SETTARGETDEVICE, 0, 0);
    else
        SendMessageW(inst->hEdit, EM_SETTARGETDEVICE, 0, 1);
}
void ApplyEditorFont(KOPACpadInstance *inst)
{
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
    cf.crTextColor = inst->theme.TextHi;
    cf.yHeight = (LONG)(MulDiv(inst->logFont.lfHeight, 1440, inst->dpi));
    if (cf.yHeight < 0)
        cf.yHeight = -cf.yHeight;
    wcscpy_s(cf.szFaceName, inst->logFont.lfFaceName);
    for (Document *d : inst->docs)
        if (d->hEdit)
            SendMessageW(d->hEdit, EM_SETCHARFORMAT, SCF_DEFAULT | SCF_ALL, (LPARAM)&cf);
}
static void UpdateTitle(KOPACpadInstance *inst)
{
    if (inst->isChild || !inst->hSelf)
        return;
    std::wstring title;
    if (inst->currentFile.empty())
        title = L"Untitled";
    else
        title = BaseNameW(inst->currentFile);
    if (inst->modified)
        title = L"\u25CF " + title;
    title += L"  \u2014  " + std::wstring(APP_NAME);
    SetWindowTextW(inst->hSelf, title.c_str());
}
void SetModified(KOPACpadInstance *inst, bool modified)
{
    bool prev = inst->modified;
    inst->modified = modified;
    Document *d = Active(inst);
    if (d)
        d->modified = modified;
    if (inst->hEdit)
        SendMessageW(inst->hEdit, EM_SETMODIFY, modified ? TRUE : FALSE, 0);
    UpdateTitle(inst);
    if (inst->hSelf)
        InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
    if (prev != modified)
        FireNotify(inst, KP_NOTIFY_MODIFIED_CHANGED, inst->activeDoc);
}

// ========================================================================
//  File operations
// ========================================================================

/// Reads a file into text. `forced` names the encoding to use; nullptr detects
/// it (see DetectEncoding). Bytes that are invalid in the encoding become
/// U+FFFD instead of failing the open.
static bool ReadFileText(const std::wstring &path, std::wstring &out, TextEncoding &encoding,
                         LineEnding &eol, const TextEncoding *forced)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    encoding = forced ? *forced : DetectEncoding(data, GetACP());
    bool lossy = false;
    if (!DecodeText(data, encoding, out, lossy))
        return false;
    // Record a BOM only when the file really has one, so a forced reopen in a
    // Unicode form writes back what was read.
    if (forced && IsUnicodeEncoding(encoding.codePage))
    {
        TextEncoding probe = DetectEncoding(data, GetACP());
        encoding.bom = probe.bom && probe.codePage == encoding.codePage;
    }

    // Classify the dominant line ending; the editor itself always holds CRLF.
    size_t crlf = 0, lf = 0, cr = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        if (out[i] == L'\r')
        {
            if (i + 1 < out.size() && out[i + 1] == L'\n')
            {
                ++crlf;
                ++i;
            }
            else
                ++cr;
        }
        else if (out[i] == L'\n')
            ++lf;
    }
    eol = LineEnding::Crlf;
    if (lf > crlf && lf >= cr)
        eol = LineEnding::Lf;
    else if (cr > crlf && cr > lf)
        eol = LineEnding::Cr;
    return true;
}

/// Line endings of `text` converted from the editor's CR or CRLF to `eol`.
static std::wstring NormalizeLineEndings(const std::wstring &text, LineEnding eol)
{
    std::wstring normalized;
    normalized.reserve(text.size() + text.size() / 32);
    for (size_t i = 0; i < text.size(); ++i)
    {
        const wchar_t c = text[i];
        if (c == L'\r' || c == L'\n')
        {
            if (c == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n')
                ++i;
            if (eol == LineEnding::Lf)
                normalized += L'\n';
            else if (eol == LineEnding::Cr)
                normalized += L'\r';
            else
                normalized += L"\r\n";
        }
        else
            normalized += c;
    }
    return normalized;
}

static bool WriteFileText(const std::wstring &path, const std::wstring &text,
                          const TextEncoding &encoding, LineEnding eol)
{
    std::string bytes;
    bool lossy = false;
    if (!EncodeText(NormalizeLineEndings(text, eol), encoding, bytes, lossy))
        return false;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f)
        return false;
    f.write(bytes.data(), (std::streamsize)bytes.size());
    return (bool)f;
}

/// True when every character of `text` survives a save in `encoding`.
static bool EncodesLosslessly(const std::wstring &text, const TextEncoding &encoding)
{
    if (IsUnicodeEncoding(encoding.codePage))
        return true;
    std::string bytes;
    bool lossy = false;
    return EncodeText(text, encoding, bytes, lossy) && !lossy;
}

/// Reads a file for a new tab with the panel's Settings > Encoding choice.
static bool ReadDocumentFile(KOPACpadInstance *inst, const std::wstring &path, std::wstring &out,
                             TextEncoding &encoding, LineEnding &eol)
{
    return ReadFileText(path, out, encoding, eol,
                        inst->openAutoDetect ? nullptr : &inst->openEncoding);
}
static std::wstring GetEditorText(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return L"";
    int len = GetWindowTextLengthW(inst->hEdit);
    if (len <= 0)
        return L"";
    std::vector<wchar_t> buf(len + 2, 0);
    GETTEXTEX gt{};
    gt.cb = (DWORD)((len + 2) * sizeof(wchar_t));
    gt.flags = GT_USECRLF;
    gt.codepage = 1200;
    SendMessageW(inst->hEdit, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)buf.data());
    return std::wstring(buf.data());
}
void DoSave(KOPACpadInstance *inst, bool saveAs)
{
    if (!inst->hEdit)
        return;
    std::wstring target = inst->currentFile;
    if (target.empty() || saveAs)
    {
        wchar_t file[MAX_PATH] = L"";
        if (!inst->currentFile.empty())
            wcsncpy_s(file, BaseNameW(inst->currentFile).c_str(), _TRUNCATE);
        else
        {
            Document *d = Active(inst);
            if (d && !d->titleOverride.empty())
            {
                std::wstring suggested = d->titleOverride + L".txt";
                wcsncpy_s(file, suggested.c_str(), _TRUNCATE);
            }
        }
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = inst->isChild ? inst->hParent : inst->hSelf;
        ofn.lpstrFilter = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"txt";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_EXPLORER;
        if (!GetSaveFileNameW(&ofn))
            return;
        target = file;
    }
    Document *saving = Active(inst);
    TextEncoding encoding = saving ? saving->encoding : inst->newEncoding;
    const LineEnding eol = saving ? saving->eol : LineEnding::Crlf;
    const bool newFile = GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES;
    const std::wstring text = GetEditorText(inst);
    if (!EncodesLosslessly(text, encoding))
    {
        // Notepad warns the same way: a legacy code page cannot hold every
        // character, and a silent save would turn them into '?'.
        const std::wstring message =
            L"Some characters in this document cannot be stored in " +
            EncodingShortName(encoding) +
            L" and would be replaced.\r\n\r\nYes: save as UTF-8 instead.\r\n"
            L"No: save in " + EncodingShortName(encoding) +
            L" anyway.\r\nCancel: do not save.";
        const int answer = MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf,
                                       message.c_str(), APP_NAME,
                                       MB_YESNOCANCEL | MB_ICONWARNING);
        if (answer == IDCANCEL)
            return;
        if (answer == IDYES)
        {
            encoding = TextEncoding{};
            if (saving)
                saving->encoding = encoding;
        }
    }
    if (!WriteFileText(target, text, encoding, eol))
    {
        MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf, L"Could not save the file.",
                    APP_NAME, MB_OK | MB_ICONWARNING);
        return;
    }
    inst->currentFile = target;
    Document *d = saving;
    if (d)
    {
        d->filePath = target;
        d->titleOverride.clear();
        // A file this save brings into being is created by the signed-in user;
        // an existing file keeps the creator its stamp already names.
        if (d->createdBy.empty() && newFile)
        {
            d->createdBy = g_currentUser;
            d->createdAt = AuthUtcNow();
        }
        if (!g_currentUser.empty())
        {
            d->modifiedBy = g_currentUser;
            d->modifiedAt = AuthUtcNow();
        }
        WriteAuthorship(d);
    }
    SetModified(inst, false);
    if (inst->hSelf)
        InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
    FireNotify(inst, KP_NOTIFY_FILE_SAVED, inst->activeDoc);
}

static void DoNewTab(KOPACpadInstance *inst)
{
    if (inst->hRenameEdit)
        CommitRename(inst, true);
    CreateDoc(inst, L"", L"");
    SetActiveDoc(inst, (int)inst->docs.size() - 1);
    UpdateLayout(inst, inst->hSelf);
    InvalidateRect(inst->hSelf, nullptr, TRUE);
    FireNotify(inst, KP_NOTIFY_TAB_OPENED, (int)inst->docs.size() - 1);
}

static void DoOpen(KOPACpadInstance *inst)
{
    if (inst->hRenameEdit)
        CommitRename(inst, true);
    std::vector<wchar_t> big(32768, 0);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = inst->isChild ? inst->hParent : inst->hSelf;
    ofn.lpstrFilter = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = big.data();
    ofn.nMaxFile = (DWORD)big.size();
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&ofn))
        return;
    std::vector<std::wstring> paths;
    if (big[0])
    {
        std::wstring first(big.data());
        size_t pos = first.size() + 1;
        if (pos < big.size() && big[pos] != 0)
        {
            std::wstring dir = first;
            while (pos < big.size() && big[pos] != 0)
            {
                std::wstring fn(big.data() + pos);
                paths.push_back(dir + L"\\" + fn);
                pos += fn.size() + 1;
            }
        }
        else
            paths.push_back(first);
    }
    // Settings > Opening files > Open in a new window. Only the standalone
    // application owns its process, so embedded panels always use tabs.
    if (inst->openInNewWindow && !inst->hostManaged)
    {
        for (const std::wstring &p : paths)
            LaunchWindow(inst, p);
        return;
    }
    for (const std::wstring &p : paths)
    {
        std::wstring text;
        TextEncoding encoding;
        LineEnding eol = LineEnding::Crlf;
        if (!ReadDocumentFile(inst, p, text, encoding, eol))
        {
            std::wstring m = L"Could not read:\r\n" + p;
            MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf, m.c_str(), APP_NAME,
                        MB_OK | MB_ICONWARNING);
            continue;
        }
        Document *doc = CreateDoc(inst, text, p);
        doc->encoding = encoding;
        doc->eol = eol;
    }
    if (!paths.empty())
    {
        SetActiveDoc(inst, (int)inst->docs.size() - 1);
        UpdateLayout(inst, inst->hSelf);
        InvalidateRect(inst->hSelf, nullptr, TRUE);
        FireNotify(inst, KP_NOTIFY_TAB_OPENED, (int)inst->docs.size() - 1);
    }
}

// ========================================================================
//  Search / Replace
// ========================================================================

static std::wstring ReadControlText(HWND h)
{
    int len = GetWindowTextLengthW(h);
    if (len <= 0)
        return L"";
    std::vector<wchar_t> buf(len + 1, 0);
    GetWindowTextW(h, buf.data(), len + 1);
    return std::wstring(buf.data());
}
static bool FindNext(KOPACpadInstance *inst, bool backwards)
{
    if (!inst->hEdit || !inst->hSearchFind)
        return false;
    std::wstring needle = ReadControlText(inst->hSearchFind);
    if (needle.empty())
        return false;
    DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
    int start = LOWORD(sel), end = HIWORD(sel);
    FINDTEXTEXW ft{};
    ft.lpstrText = (LPWSTR)needle.c_str();
    if (backwards)
    {
        ft.chrg.cpMin = 0;
        ft.chrg.cpMax = start;
    }
    else
    {
        ft.chrg.cpMin = end;
        ft.chrg.cpMax = -1;
    }
    DWORD flags = backwards ? 0 : FR_DOWN;
    if (inst->searchCase)
        flags |= FR_MATCHCASE;
    LRESULT pos = SendMessageW(inst->hEdit, EM_FINDTEXTEXW, (WPARAM)flags, (LPARAM)&ft);
    if (pos < 0)
    {
        if (backwards)
        {
            ft.chrg.cpMin = -1;
            ft.chrg.cpMax = 0;
        }
        else
        {
            ft.chrg.cpMin = 0;
            ft.chrg.cpMax = -1;
        }
        pos = SendMessageW(inst->hEdit, EM_FINDTEXTEXW, (WPARAM)flags, (LPARAM)&ft);
        if (pos < 0)
            return false;
    }
    SendMessageW(inst->hEdit, EM_SETSEL, ft.chrgText.cpMin, ft.chrgText.cpMax);
    SendMessageW(inst->hEdit, EM_SCROLLCARET, 0, 0);
    SetFocus(inst->hEdit);
    return true;
}
static int ReplaceOne(KOPACpadInstance *inst)
{
    if (!inst->hEdit || !inst->hSearchFind || !inst->hSearchRepl)
        return 0;
    std::wstring needle = ReadControlText(inst->hSearchFind);
    std::wstring repl = ReadControlText(inst->hSearchRepl);
    if (needle.empty())
        return 0;
    DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
    int s = LOWORD(sel), e = HIWORD(sel);
    if (e - s == (int)needle.size())
    {
        std::wstring cur(e - s, 0);
        TEXTRANGEW tr{};
        tr.chrg.cpMin = s;
        tr.chrg.cpMax = e;
        tr.lpstrText = cur.data();
        SendMessageW(inst->hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
        bool match = inst->searchCase ? (cur == needle)
                                      : std::equal(cur.begin(), cur.end(), needle.begin(),
                                                     [](wchar_t a, wchar_t b)
                                                     { return towlower(a) == towlower(b); });
        if (!match)
        {
            FindNext(inst, false);
            return 0;
        }
        SendMessageW(inst->hEdit, EM_REPLACESEL, TRUE, (LPARAM)repl.c_str());
    }
    else
    {
        FindNext(inst, false);
        return 0;
    }
    FindNext(inst, false);
    return 1;
}
static int ReplaceAll(KOPACpadInstance *inst)
{
    if (!inst->hEdit || !inst->hSearchFind || !inst->hSearchRepl)
        return 0;
    std::wstring needle = ReadControlText(inst->hSearchFind);
    std::wstring repl = ReadControlText(inst->hSearchRepl);
    if (needle.empty())
        return 0;
    SendMessageW(inst->hEdit, WM_SETREDRAW, FALSE, 0);
    int count = 0;
    FINDTEXTEXW ft{};
    ft.chrg.cpMin = 0;
    ft.chrg.cpMax = -1;
    ft.lpstrText = (LPWSTR)needle.c_str();
    DWORD flags = FR_DOWN;
    if (inst->searchCase)
        flags |= FR_MATCHCASE;
    for (;;)
    {
        LRESULT pos = SendMessageW(inst->hEdit, EM_FINDTEXTEXW, (WPARAM)flags, (LPARAM)&ft);
        if (pos < 0)
            break;
        SendMessageW(inst->hEdit, EM_SETSEL, ft.chrgText.cpMin, ft.chrgText.cpMax);
        SendMessageW(inst->hEdit, EM_REPLACESEL, TRUE, (LPARAM)repl.c_str());
        ft.chrg.cpMin = ft.chrgText.cpMin + (LONG)repl.size();
        ft.chrg.cpMax = -1;
        ++count;
        if (count > 100000)
            break;
    }
    SendMessageW(inst->hEdit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(inst->hEdit, nullptr, TRUE);
    if (count)
        SetModified(inst, true);
    return count;
}

// ========================================================================
//  Tab bar layout + paint
// ========================================================================

static void LayoutTabs(KOPACpadInstance *inst)
{
    inst->tabRects.clear();
    inst->tabNewBtnRect = {};
    if (inst->docs.empty())
        return;
    HDC hdc = CreateCompatibleDC(nullptr);
    HFONT old = (HFONT)SelectObject(hdc, inst->font);
    SetBkMode(hdc, TRANSPARENT);
    int pad = Dpi(inst, 8), gap = Dpi(inst, 4);
    int x = inst->tabBarRect.left + pad;
    int y = inst->tabBarRect.top + Dpi(inst, 4);
    int h = inst->tabBarRect.bottom - inst->tabBarRect.top - Dpi(inst, 8);
    if (h < Dpi(inst, 20))
        h = Dpi(inst, 20);
    int minTabW = Dpi(inst, 110), maxTabW = Dpi(inst, 220);
    int rightLimit = inst->tabBarRect.right - Dpi(inst, 8) - h - Dpi(inst, 8);
    for (size_t i = 0; i < inst->docs.size(); ++i)
    {
        std::wstring title = inst->docs[i]->Title();
        SIZE sz{};
        GetTextExtentPoint32W(hdc, title.c_str(), (int)title.size(), &sz);
        int w = sz.cx + Dpi(inst, 10) + Dpi(inst, 22) + Dpi(inst, 10);
        if (w < minTabW)
            w = minTabW;
        if (w > maxTabW)
            w = maxTabW;
        if (x + w > rightLimit)
            break;
        TabRect tr{};
        tr.index = (int)i;
        tr.rc = {x, y, x + w, y + h};
        tr.rcClose = {tr.rc.right - Dpi(inst, 20), tr.rc.top + Dpi(inst, 4),
                      tr.rc.right - Dpi(inst, 4), tr.rc.bottom - Dpi(inst, 4)};
        inst->tabRects.push_back(tr);
        x += w + gap;
    }
    SelectObject(hdc, old);
    DeleteDC(hdc);
    inst->tabNewBtnRect = {x, y, x + h, y + h};
    if (inst->hRenameEdit && inst->renamingTab >= 0)
    {
        for (const TabRect &tr : inst->tabRects)
        {
            if (tr.index == inst->renamingTab)
            {
                SetWindowPos(inst->hRenameEdit, nullptr, tr.rc.left + Dpi(inst, 8),
                             tr.rc.top + Dpi(inst, 6),
                             tr.rcClose.left - Dpi(inst, 2) - (tr.rc.left + Dpi(inst, 8)),
                             tr.rc.bottom - Dpi(inst, 6) - (tr.rc.top + Dpi(inst, 6)),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                break;
            }
        }
    }
}

static void PaintTabs(KOPACpadInstance *inst, HDC hdc)
{
    RECT rc = inst->tabBarRect;
    FillSolid(hdc, rc, inst->theme.BgPanel);
    RECT sep = {rc.left, rc.bottom - 1, rc.right, rc.bottom};
    FillSolid(hdc, sep, inst->theme.BorderSoft);
    if (inst->docs.empty())
        return;
    LayoutTabs(inst);
    int saved = SaveDC(hdc);
    IntersectClipRect(hdc, rc.left, rc.top, rc.right, rc.bottom);
    for (const TabRect &tr : inst->tabRects)
    {
        bool active = (tr.index == inst->activeDoc);
        bool hover = (tr.index == inst->tabHot) && !active;
        COLORREF bg =
            active ? inst->theme.BgCard : (hover ? inst->theme.BgRailHi : inst->theme.BgPanel);
        FillRoundRect(hdc, tr.rc, Dpi(inst, 6), bg);
        if (!active && !hover)
            StrokeRoundRect(hdc, tr.rc, Dpi(inst, 6), inst->theme.BorderSoft);
        if (active)
        {
            RECT bar = {tr.rc.left + Dpi(inst, 6), tr.rc.bottom - Dpi(inst, 2),
                        tr.rc.right - Dpi(inst, 6), tr.rc.bottom};
            FillSolid(hdc, bar, inst->theme.Accent);
        }
        Document *d = inst->docs[tr.index];
        std::wstring title = d->Title();
        bool renamingThis = (tr.index == inst->renamingTab && inst->hRenameEdit);
        if (!renamingThis)
        {
            HFONT old = (HFONT)SelectObject(hdc, inst->font);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, active ? inst->theme.TextHi : inst->theme.TextMid);
            RECT txt = {tr.rc.left + Dpi(inst, 10), tr.rc.top, tr.rcClose.left - Dpi(inst, 2),
                        tr.rc.bottom};
            DrawTextW(hdc, title.c_str(), -1, &txt,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(hdc, old);
        }
        bool showClose =
            (active || tr.index == inst->tabHot || tr.index == inst->tabCloseHot) && !renamingThis;
        if (showClose)
        {
            RECT x = tr.rcClose;
            if (tr.index == inst->tabCloseHot)
                Circle(hdc, (x.left + x.right) / 2, (x.top + x.bottom) / 2, (x.right - x.left) / 2,
                       inst->theme.BgRailHi);
            DrawIcon(hdc, inst, Icon::Close, x,
                     (tr.index == inst->tabCloseHot) ? inst->theme.TextHi : inst->theme.TextMid, 2);
        }
    }
    {
        bool newHover = (inst->tabHot == -2);
        if (newHover)
            FillRoundRect(hdc, inst->tabNewBtnRect, Dpi(inst, 6), inst->theme.BgRailHi);
        RECT ir = inst->tabNewBtnRect;
        int inset = (ir.right - ir.left) / 4;
        RECT i2 = {ir.left + inset, ir.top + inset, ir.right - inset, ir.bottom - inset};
        DrawIcon(hdc, inst, Icon::Plus, i2, newHover ? inst->theme.TextHi : inst->theme.TextMid, 2);
    }
    RestoreDC(hdc, saved);
}

static int HitTestTab(KOPACpadInstance *inst, int x, int y, bool &onClose)
{
    onClose = false;
    POINT pt = {x, y};
    if (PtInRect(&inst->tabNewBtnRect, pt))
        return -2;
    for (const TabRect &tr : inst->tabRects)
    {
        if (PtInRect(&tr.rc, pt))
        {
            if (PtInRect(&tr.rcClose, pt))
                onClose = true;
            return tr.index;
        }
    }
    return -1;
}

// ========================================================================
//  Inline rename
// ========================================================================

LRESULT CALLBACK RenameEditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR)
{
    switch (m)
    {
    case WM_KEYDOWN:
        if (w == VK_RETURN)
        {
            PostMessageW(GetParent(h), WM_RENAME_COMMIT, 1, 0);
            return 0;
        }
        if (w == VK_ESCAPE)
        {
            PostMessageW(GetParent(h), WM_RENAME_COMMIT, 0, 0);
            return 0;
        }
        break;
    case WM_KILLFOCUS:
        PostMessageW(GetParent(h), WM_RENAME_COMMIT, 1, 0);
        break;
    case WM_CHAR:
        if (w == VK_RETURN || w == VK_ESCAPE)
            return 0;
        break;
    }
    return DefSubclassProc(h, m, w, l);
}

void BeginRenameTab(KOPACpadInstance *inst, int index)
{
    if (index < 0 || index >= (int)inst->docs.size())
        return;
    if (inst->hRenameEdit)
        CommitRename(inst, true);
    LayoutTabs(inst);
    TabRect foundTab{};
    bool found = false;
    for (const TabRect &tr : inst->tabRects)
    {
        if (tr.index == index)
        {
            foundTab = tr;
            found = true;
            break;
        }
    }
    if (!found)
        return;
    Document *d = inst->docs[index];
    std::wstring initial = d->RenameInitial();
    RECT r;
    r.left = foundTab.rc.left + Dpi(inst, 8);
    r.right = foundTab.rcClose.left - Dpi(inst, 2);
    r.top = foundTab.rc.top + Dpi(inst, 6);
    r.bottom = foundTab.rc.bottom - Dpi(inst, 6);
    if (r.right <= r.left + Dpi(inst, 20))
        return;
    inst->hRenameEdit = CreateWindowExW(
        0, L"EDIT", initial.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_CENTER, r.left,
        r.top, r.right - r.left, r.bottom - r.top, inst->hSelf, nullptr, inst->hInst, nullptr);
    SendMessageW(inst->hRenameEdit, WM_SETFONT, (WPARAM)inst->font, TRUE);
    ApplyControlTheme(inst->hRenameEdit, inst->darkMode);
    SetWindowSubclass(inst->hRenameEdit, RenameEditProc, 200, 0);
    inst->renamingTab = index;
    SetFocus(inst->hRenameEdit);
    SendMessageW(inst->hRenameEdit, EM_SETSEL, 0, -1);
    InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
}

void CommitRename(KOPACpadInstance *inst, bool accept)
{
    if (!inst->hRenameEdit)
        return;
    int index = inst->renamingTab;
    std::wstring newName;
    if (accept)
    {
        int len = GetWindowTextLengthW(inst->hRenameEdit);
        std::vector<wchar_t> buf(len + 2, 0);
        GetWindowTextW(inst->hRenameEdit, buf.data(), len + 1);
        newName.assign(buf.data());
        size_t a = 0, b = newName.size();
        while (a < b && (newName[a] == L' ' || newName[a] == L'\t'))
            ++a;
        while (b > a && (newName[b - 1] == L' ' || newName[b - 1] == L'\t'))
            --b;
        newName = (a < b) ? newName.substr(a, b - a) : L"";
    }
    HWND edit = inst->hRenameEdit;
    inst->hRenameEdit = nullptr;
    inst->renamingTab = -1;
    if (edit)
    {
        RemoveWindowSubclass(edit, RenameEditProc, 200);
        DestroyWindow(edit);
    }
    if (!accept || newName.empty())
    {
        InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
        if (inst->hEdit)
            SetFocus(inst->hEdit);
        return;
    }
    Document *d = (index >= 0 && index < (int)inst->docs.size()) ? inst->docs[index] : nullptr;
    if (!d)
    {
        if (inst->hEdit)
            SetFocus(inst->hEdit);
        return;
    }
    if (d->filePath.empty())
    {
        d->titleOverride = newName;
    }
    else
    {
        fs::path oldP(d->filePath);
        std::wstring ext = oldP.extension().wstring();
        if (ext.empty())
            ext = L".txt";
        fs::path newP = oldP.parent_path() / (newName + ext);
        if (newP != oldP)
        {
            std::error_code ec;
            if (fs::exists(newP, ec))
            {
                MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf,
                            L"A file with that name already exists in this folder.", APP_NAME,
                            MB_OK | MB_ICONWARNING);
            }
            else
            {
                fs::rename(oldP, newP, ec);
                if (ec)
                {
                    MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf,
                                L"Could not rename the file on disk.", APP_NAME,
                                MB_OK | MB_ICONWARNING);
                }
                else
                {
                    d->filePath = newP.wstring();
                    d->titleOverride.clear();
                    if (index == inst->activeDoc)
                    {
                        inst->currentFile = d->filePath;
                        UpdateTitle(inst);
                    }
                }
            }
        }
    }
    InvalidateRect(inst->hSelf, &inst->tabBarRect, FALSE);
    UpdateWindow(inst->hSelf);
    if (inst->hEdit)
        SetFocus(inst->hEdit);
}

// ========================================================================
//  Layout
// ========================================================================

/// Queues a child move in `batch` so every child of the panel lands in one
/// atomic update; moving them one by one repaints each child in turn and the
/// editor visibly lags the chrome while the window is resized. If the batch
/// cannot grow, the move falls back to an immediate SetWindowPos.
static void PlaceChild(HDWP &batch, HWND child, int x, int y, int width, int height)
{
    if (!child)
        return;
    const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    if (batch)
    {
        batch = DeferWindowPos(batch, child, nullptr, x, y, width, height, flags);
        if (batch)
            return;
    }
    SetWindowPos(child, nullptr, x, y, width, height, flags);
}

static void LayoutSearchBar(KOPACpadInstance *inst, HDWP &batch)
{
    if (!inst->searchOpen)
        return;
    RECT sr = inst->searchRect;
    const int pad = Dpi(inst, 10), btn = Dpi(inst, 28), rowH = Dpi(inst, 30);
    int x = sr.left + pad, y = sr.top + Dpi(inst, 8);
    int rightLimit = sr.right - pad;
    int buttonsW = btn * 4 + Dpi(inst, 3) * 3;
    int inputW = rightLimit - x - buttonsW - Dpi(inst, 12);
    if (inputW < Dpi(inst, 100))
        inputW = Dpi(inst, 100);
    PlaceChild(batch, inst->hSearchFind, x, y + Dpi(inst, 1), inputW, rowH);
    x += inputW + Dpi(inst, 12);
    PlaceChild(batch, inst->hSearchCase, x, y + Dpi(inst, 1), btn, btn);
    x += btn + Dpi(inst, 3);
    PlaceChild(batch, inst->hSearchPrev, x, y + Dpi(inst, 1), btn, btn);
    x += btn + Dpi(inst, 3);
    PlaceChild(batch, inst->hSearchNext, x, y + Dpi(inst, 1), btn, btn);
    x += btn + Dpi(inst, 3);
    PlaceChild(batch, inst->hSearchClose, x, y + Dpi(inst, 1), btn, btn);
    if (inst->replaceOpen)
    {
        int y2 = sr.top + Dpi(inst, 8) + rowH + Dpi(inst, 8);
        int x2 = sr.left + pad;
        int buttons2W = btn * 2 + Dpi(inst, 3);
        int input2W = rightLimit - x2 - buttons2W - Dpi(inst, 12);
        if (input2W < Dpi(inst, 100))
            input2W = Dpi(inst, 100);
        PlaceChild(batch, inst->hSearchRepl, x2, y2, input2W, rowH);
        x2 += input2W + Dpi(inst, 12);
        PlaceChild(batch, inst->hSearchReplOne, x2, y2 + Dpi(inst, 1), btn, btn);
        x2 += btn + Dpi(inst, 3);
        PlaceChild(batch, inst->hSearchReplAll, x2, y2 + Dpi(inst, 1), btn, btn);
    }
}

static int BtnSizeFor(KOPACpadInstance *inst, ToolbarSize s)
{
    switch (s)
    {
    case TBSIZE_SMALL:
        return Dpi(inst, 26);
    case TBSIZE_LARGE:
        return Dpi(inst, 42);
    default:
        return Dpi(inst, 32);
    }
}
static int GapFor(KOPACpadInstance *inst, ToolbarSize s)
{
    switch (s)
    {
    case TBSIZE_SMALL:
        return Dpi(inst, 3);
    case TBSIZE_LARGE:
        return Dpi(inst, 6);
    default:
        return Dpi(inst, 4);
    }
}
static SIZE ToolbarDesiredClientSize(KOPACpadInstance *inst)
{
    int btn = BtnSizeFor(inst, inst->tbSize), gap = GapFor(inst, inst->tbSize), pad = Dpi(inst, 10),
        n = 10;
    SIZE sz{};
    bool horiz = (inst->tbDock == TBDOCK_TOP || inst->tbDock == TBDOCK_BOTTOM);
    if (inst->tbDock == TBDOCK_FLOAT)
        horiz = inst->tbFloatHoriz;
    if (horiz)
    {
        sz.cx = pad * 2 + n * btn + (n - 1) * gap;
        sz.cy = pad * 2 + btn;
    }
    else
    {
        sz.cx = pad * 2 + btn;
        sz.cy = pad * 2 + n * btn + (n - 1) * gap;
    }
    return sz;
}
static void LayoutToolbarChildren(KOPACpadInstance *inst)
{
    if (!inst->hToolbarHost)
        return;
    int btn = BtnSizeFor(inst, inst->tbSize), gap = GapFor(inst, inst->tbSize), pad = Dpi(inst, 10);
    bool horiz = (inst->tbDock == TBDOCK_TOP || inst->tbDock == TBDOCK_BOTTOM);
    if (inst->tbDock == TBDOCK_FLOAT)
        horiz = inst->tbFloatHoriz;
    int cx = pad, cy = pad;
    for (int i = 0; i < 10; ++i)
    {
        if (!inst->hTbBtns[i])
            continue;
        SetWindowPos(inst->hTbBtns[i], nullptr, cx, cy, btn, btn, SWP_NOZORDER);
        if (horiz)
            cx += btn + gap;
        else
            cy += btn + gap;
    }
}

void UpdateLayout(KOPACpadInstance *inst, HWND hWnd)
{
    RECT rc;
    GetClientRect(hWnd, &rc);
    HDWP batch = BeginDeferWindowPos(static_cast<int>(inst->docs.size()) + 9);
    int topInset = 0, bottomInset = 0, leftInset = 0, rightInset = 0;
    SIZE tbsz{0, 0};
    if (inst->hToolbarHost && inst->tbVisible && inst->tbDock != TBDOCK_FLOAT)
    {
        tbsz = ToolbarDesiredClientSize(inst);
        switch (inst->tbDock)
        {
        case TBDOCK_TOP:
            topInset = tbsz.cy;
            break;
        case TBDOCK_BOTTOM:
            bottomInset = tbsz.cy;
            break;
        case TBDOCK_LEFT:
            leftInset = tbsz.cx;
            break;
        case TBDOCK_RIGHT:
            rightInset = tbsz.cx;
            break;
        default:
            break;
        }
    }
    const int statusH = inst->showStatus ? Dpi(inst, 26) : 0;
    if (inst->hToolbarHost && inst->tbVisible && inst->tbDock != TBDOCK_FLOAT)
    {
        RECT tb{};
        switch (inst->tbDock)
        {
        case TBDOCK_TOP:
            tb = {0, 0, rc.right, tbsz.cy};
            break;
        case TBDOCK_BOTTOM:
            tb = {0, rc.bottom - statusH - tbsz.cy, rc.right, rc.bottom - statusH};
            break;
        case TBDOCK_LEFT:
            tb = {0, 0, tbsz.cx, rc.bottom};
            break;
        case TBDOCK_RIGHT:
            tb = {rc.right - tbsz.cx, 0, rc.right, rc.bottom};
            break;
        case TBDOCK_FLOAT:
            break; // excluded by the condition above; floating toolbars place themselves
        }
        PlaceChild(batch, inst->hToolbarHost, tb.left, tb.top, tb.right - tb.left,
                   tb.bottom - tb.top);
        LayoutToolbarChildren(inst);
    }
    int top = topInset;
    if (inst->searchOpen)
    {
        int searchH = inst->replaceOpen ? Dpi(inst, 84) : Dpi(inst, 46);
        inst->searchRect = {leftInset, top, rc.right - rightInset, top + searchH};
        top += searchH;
    }
    else
        inst->searchRect = {};
    const int tabH = Dpi(inst, 36);
    inst->tabBarRect = {leftInset, top, rc.right - rightInset, top + tabH};
    top += tabH;
    inst->statusRect = {leftInset, rc.bottom - statusH, rc.right - rightInset, rc.bottom};
    inst->editRect = {leftInset, top, rc.right - rightInset, rc.bottom - statusH - bottomInset};
    for (Document *d : inst->docs)
    {
        if (!d->hEdit)
            continue;
        PlaceChild(batch, d->hEdit, inst->editRect.left, inst->editRect.top,
                   inst->editRect.right - inst->editRect.left,
                   inst->editRect.bottom - inst->editRect.top);
    }
    if (inst->searchOpen)
        LayoutSearchBar(inst, batch);
    if (batch)
        EndDeferWindowPos(batch);
}

// ========================================================================
//  Toolbar context menu
// ========================================================================

void SetToolbarSize(KOPACpadInstance *inst, ToolbarSize size)
{
    if (size == inst->tbSize)
        return;
    inst->tbSize = size;
    if (!inst->hostManaged)
        RegWriteStr(L"ToolbarSize", std::to_wstring((int)inst->tbSize));
    if (inst->tbDock == TBDOCK_FLOAT && inst->hToolbarHost)
    {
        SIZE sz = ToolbarDesiredClientSize(inst);
        RECT wr = {0, 0, sz.cx, sz.cy};
        DWORD st = (DWORD)GetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE);
        DWORD ex = (DWORD)GetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE);
        AdjustWindowRectEx(&wr, st, FALSE, ex);
        SetWindowPos(inst->hToolbarHost, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    if (inst->hSelf)
        UpdateLayout(inst, inst->hSelf);
    if (inst->hToolbarHost)
        InvalidateRect(inst->hToolbarHost, nullptr, TRUE);
}

void SetToolbarDock(KOPACpadInstance *inst, ToolbarDock dock)
{
    if (inst->isChild && dock == TBDOCK_FLOAT)
        return;
    if (dock == inst->tbDock)
        return;
    if (dock == TBDOCK_FLOAT)
        inst->tbFloatHoriz = (inst->tbDock == TBDOCK_TOP || inst->tbDock == TBDOCK_BOTTOM);
    inst->tbDock = dock;
    if (!inst->hToolbarHost)
        return;
    LONG_PTR style = GetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE);
    bool wasChild = (style & WS_CHILD) != 0, willBeChild = (dock != TBDOCK_FLOAT);
    if (wasChild && !willBeChild)
    {
        SetParent(inst->hToolbarHost, nullptr);
        SetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE,
                          (style & ~(LONG_PTR)WS_CHILD) | WS_POPUP | WS_CAPTION | WS_SYSMENU |
                              WS_CLIPCHILDREN);
        SetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE,
                          GetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE) | WS_EX_TOOLWINDOW);
        SetWindowLongPtrW(inst->hToolbarHost, GWLP_HWNDPARENT, (LONG_PTR)inst->hSelf);
        SetWindowTextW(inst->hToolbarHost, L"Toolbar");
        SIZE sz = ToolbarDesiredClientSize(inst);
        RECT wr = {0, 0, sz.cx, sz.cy};
        AdjustWindowRectEx(&wr, (DWORD)GetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE), FALSE,
                           (DWORD)GetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE));
        RECT mr;
        GetWindowRect(inst->hSelf, &mr);
        SetWindowPos(inst->hToolbarHost, HWND_TOP, mr.left + Dpi(inst, 80), mr.top + Dpi(inst, 80),
                     wr.right - wr.left, wr.bottom - wr.top, SWP_FRAMECHANGED);
        LayoutToolbarChildren(inst);
    }
    else if (!wasChild && willBeChild)
    {
        SetParent(inst->hToolbarHost, inst->hSelf);
        SetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE,
                          (GetWindowLongPtrW(inst->hToolbarHost, GWL_STYLE) &
                           ~(LONG_PTR)(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)) |
                              WS_CHILD | WS_CLIPCHILDREN);
        SetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE,
                          GetWindowLongPtrW(inst->hToolbarHost, GWL_EXSTYLE) &
                              ~(LONG_PTR)WS_EX_TOOLWINDOW);
        SetWindowTextW(inst->hToolbarHost, L"");
        SetWindowPos(inst->hToolbarHost, nullptr, 0, 0, 100, 100, SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    if (!inst->hostManaged)
        RegWriteStr(L"ToolbarDock", std::to_wstring((int)inst->tbDock));
    if (inst->hSelf)
        UpdateLayout(inst, inst->hSelf);
    if (inst->hToolbarHost)
        InvalidateRect(inst->hToolbarHost, nullptr, TRUE);
    if (inst->hSelf)
        InvalidateRect(inst->hSelf, nullptr, TRUE);
}

void ShowToolbarMenu(KOPACpadInstance *inst, HWND owner, int x, int y)
{
    std::vector<MenuItem> items;
    auto add = [&](int id, const wchar_t *label, bool checked = false)
    {
        MenuItem it;
        it.id = id;
        it.label = label;
        it.checked = checked;
        items.push_back(it);
    };
    auto sep = [&]()
    {
        MenuItem it;
        it.separator = true;
        items.push_back(it);
    };
    add(IDM_TB_DOCK_TOP, L"Dock to Top", inst->tbDock == TBDOCK_TOP);
    add(IDM_TB_DOCK_BOTTOM, L"Dock to Bottom", inst->tbDock == TBDOCK_BOTTOM);
    add(IDM_TB_DOCK_LEFT, L"Dock to Left", inst->tbDock == TBDOCK_LEFT);
    add(IDM_TB_DOCK_RIGHT, L"Dock to Right", inst->tbDock == TBDOCK_RIGHT);
    if (!inst->isChild)
        add(IDM_TB_DOCK_FLOAT, L"Floating", inst->tbDock == TBDOCK_FLOAT);
    sep();
    add(IDM_TB_SIZE_SMALL, L"Small icons", inst->tbSize == TBSIZE_SMALL);
    add(IDM_TB_SIZE_MEDIUM, L"Medium icons", inst->tbSize == TBSIZE_MEDIUM);
    add(IDM_TB_SIZE_LARGE, L"Large icons", inst->tbSize == TBSIZE_LARGE);
    extern int ShowThemedMenuInst(KOPACpadInstance *, HWND, int, int, const std::vector<MenuItem> &);
    int chosen = ShowThemedMenuInst(inst, owner, x, y, items);
    switch (chosen)
    {
    case IDM_TB_DOCK_TOP:
        SetToolbarDock(inst, TBDOCK_TOP);
        break;
    case IDM_TB_DOCK_BOTTOM:
        SetToolbarDock(inst, TBDOCK_BOTTOM);
        break;
    case IDM_TB_DOCK_LEFT:
        SetToolbarDock(inst, TBDOCK_LEFT);
        break;
    case IDM_TB_DOCK_RIGHT:
        SetToolbarDock(inst, TBDOCK_RIGHT);
        break;
    case IDM_TB_DOCK_FLOAT:
        SetToolbarDock(inst, TBDOCK_FLOAT);
        break;
    case IDM_TB_SIZE_SMALL:
        SetToolbarSize(inst, TBSIZE_SMALL);
        break;
    case IDM_TB_SIZE_MEDIUM:
        SetToolbarSize(inst, TBSIZE_MEDIUM);
        break;
    case IDM_TB_SIZE_LARGE:
        SetToolbarSize(inst, TBSIZE_LARGE);
        break;
    }
}

// ========================================================================
//  Themed popup menu
// ========================================================================

static int MenuRowHeight(KOPACpadInstance *inst, const MenuItem &it)
{
    if (it.separator)
        return Dpi(inst, 9);
    if (it.heading)
        return Dpi(inst, 26);
    return inst->menuItemH;
}

static bool MenuItemSelectable(const MenuItem &it)
{
    return !it.separator && !it.heading && !it.disabled;
}

static int MenuItemAtY(KOPACpadInstance *inst, const std::vector<MenuItem> &items, int y)
{
    int top = inst->menuPadY;
    for (size_t i = 0; i < items.size(); ++i)
    {
        int h = MenuRowHeight(inst, items[i]);
        if (y >= top && y < top + h)
            return (int)i;
        top += h;
    }
    return -1;
}

/// Top of row `row` in the level's client coordinates.
static int MenuRowTop(KOPACpadInstance *inst, const std::vector<MenuItem> &items, int row)
{
    int top = inst->menuPadY;
    for (int i = 0; i < row && i < (int)items.size(); ++i)
        top += MenuRowHeight(inst, items[i]);
    return top;
}

// Fires on a level window after the pointer rests on a row, so a cascade opens
// (or closes) only once the pointer stops, as in Windows menus.
static const UINT_PTR kMenuHoverTimer = 1;

static UINT MenuHoverDelay()
{
    UINT delay = 400;
    SystemParametersInfoW(SPI_GETMENUSHOWDELAY, 0, &delay, 0);
    return delay < 50 ? 50 : delay;
}

static MenuLevel *MenuLevelFromWindow(HWND h)
{
    return reinterpret_cast<MenuLevel *>(GetWindowLongPtrW(h, GWLP_USERDATA));
}

/// Closes every cascade deeper than `depth` and clears that level's open row.
static void CloseMenuLevelsAbove(KOPACpadInstance *inst, size_t depth)
{
    while (inst->menuLevels.size() > depth + 1)
    {
        MenuLevel *level = inst->menuLevels.back();
        inst->menuLevels.pop_back();
        if (level->wnd)
            DestroyWindow(level->wnd);
        delete level;
    }
    if (depth < inst->menuLevels.size())
    {
        MenuLevel *level = inst->menuLevels[depth];
        if (level->openRow >= 0)
        {
            level->openRow = -1;
            InvalidateRect(level->wnd, nullptr, FALSE);
        }
    }
}

static void FitMenuWindow(MenuLevel *level, int x, int y, int flipRight);

/// Opens the page behind `row` of `level` as a new level beside it: to the
/// right of the parent menu, or to its left when the right edge of the monitor
/// is too close.
static void OpenMenuCascade(MenuLevel *level, int row)
{
    KOPACpadInstance *inst = level->inst;
    if (!inst->menuPages || row < 0 || row >= (int)level->items.size() ||
        !level->items[row].submenu || level->openRow == row)
        return;
    CloseMenuLevelsAbove(inst, (size_t)level->depth);
    std::vector<MenuItem> items = inst->menuPages(inst, level->items[row].id);
    if (items.empty())
        return;

    MenuLevel *child = new MenuLevel();
    child->inst = inst;
    child->depth = level->depth + 1;
    child->items = std::move(items);
    // WS_EX_NOACTIVATE keeps keyboard focus on the root level, whose
    // WM_KILLFOCUS is what closes the menu when the user clicks elsewhere.
    child->wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, MENU_CLASS,
                                 L"", WS_POPUP, 0, 0, 1, 1, level->wnd, nullptr, g_hInst, nullptr);
    if (!child->wnd)
    {
        delete child;
        return;
    }
    SetWindowLongPtrW(child->wnd, GWLP_USERDATA, (LONG_PTR)child);
    inst->menuLevels.push_back(child);
    level->openRow = row;
    InvalidateRect(level->wnd, nullptr, FALSE);

    RECT parent{};
    GetWindowRect(level->wnd, &parent);
    const int overlap = Dpi(inst, 4);
    const int y = parent.top + MenuRowTop(inst, level->items, row) - inst->menuPadY;
    FitMenuWindow(child, parent.right - overlap, y, parent.left + overlap);
    ShowWindow(child->wnd, SW_SHOWNOACTIVATE);
}

/// Called when the pointer has rested: opens the cascade under the hot row, or
/// closes the open one when the pointer rests on a plain command instead.
static void SyncMenuCascade(MenuLevel *level)
{
    if (level->hot >= 0 && level->hot < (int)level->items.size())
    {
        if (level->items[level->hot].submenu)
            OpenMenuCascade(level, level->hot);
        else if (level->openRow >= 0)
            CloseMenuLevelsAbove(level->inst, (size_t)level->depth);
    }
}

static void SetMenuHot(MenuLevel *level, int idx)
{
    if (idx == level->hot)
        return;
    level->hot = idx;
    InvalidateRect(level->wnd, nullptr, FALSE);
    KillTimer(level->wnd, kMenuHoverTimer);
    if (idx < 0)
        return;
    const MenuItem &it = level->items[idx];
    if ((it.submenu && idx != level->openRow) || (!it.submenu && level->openRow >= 0))
        SetTimer(level->wnd, kMenuHoverTimer, MenuHoverDelay(), nullptr);
}

/// Next selectable row from `from` in direction `step` (+1 / -1), wrapping.
static int NextMenuRow(const MenuLevel *level, int from, int step)
{
    const int count = (int)level->items.size();
    if (count == 0)
        return -1;
    int idx = from;
    for (int n = 0; n < count; ++n)
    {
        idx = (idx + step + count) % count;
        if (MenuItemSelectable(level->items[idx]))
            return idx;
    }
    return -1;
}

static void ChooseMenuRow(MenuLevel *level, int idx)
{
    KOPACpadInstance *inst = level->inst;
    if (idx < 0 || idx >= (int)level->items.size() || !MenuItemSelectable(level->items[idx]))
        return;
    const MenuItem &it = level->items[idx];
    if (it.submenu)
    {
        KillTimer(level->wnd, kMenuHoverTimer);
        OpenMenuCascade(level, idx);
        return;
    }
    inst->menuResult = it.id;
    inst->menuDone = true;
    PostMessageW(level->wnd, WM_NULL, 0, 0);
}

LRESULT CALLBACK MenuProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    MenuLevel *level = MenuLevelFromWindow(h);
    KOPACpadInstance *inst = level ? level->inst : nullptr;
    switch (m)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        // Clicking a cascade must not take activation from the root level.
        return MA_NOACTIVATE;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC target = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (!inst)
        {
            EndPaint(h, &ps);
            return 0;
        }
        // Hover repaints every row; compose off-screen so the highlight never
        // flashes through the card fill.
        MemoryCanvas canvas(target, rc);
        HDC hdc = canvas.Dc();
        FillSolid(hdc, rc, inst->theme.BgCard);
        RECT card = {rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1};
        StrokeRoundRect(hdc, card, Dpi(inst, 8), inst->theme.Border);
        int top = inst->menuPadY;
        for (size_t i = 0; i < level->items.size(); ++i)
        {
            const MenuItem &it = level->items[i];
            if (it.separator)
            {
                int y = top + Dpi(inst, 4);
                RECT sep = {rc.left + Dpi(inst, 10), y, rc.right - Dpi(inst, 10), y + 1};
                FillSolid(hdc, sep, inst->theme.BorderSoft);
                top += Dpi(inst, 9);
                continue;
            }
            if (it.heading)
            {
                RECT hr = {rc.left + Dpi(inst, 14), top + Dpi(inst, 6), rc.right - Dpi(inst, 14),
                           top + Dpi(inst, 26)};
                HFONT oh = (HFONT)SelectObject(hdc, inst->fontSmall);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, inst->theme.TextLow);
                DrawTextW(hdc, it.label.c_str(), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(hdc, oh);
                top += Dpi(inst, 26);
                continue;
            }
            RECT row = {rc.left + Dpi(inst, 4), top, rc.right - Dpi(inst, 4),
                        top + inst->menuItemH};
            // The row whose cascade is open stays lit while the pointer is in
            // the cascade, so the path through the menus stays visible.
            const bool open = (int)i == level->openRow;
            const bool hot = ((int)i == level->hot || open) && !it.disabled;
            if (hot)
                FillRoundRect(hdc, row, Dpi(inst, 6), inst->theme.BgRailHi);
            if (open)
            {
                RECT mark = {row.left, row.top + Dpi(inst, 8), row.left + Dpi(inst, 3),
                             row.bottom - Dpi(inst, 8)};
                FillRoundRect(hdc, mark, Dpi(inst, 2), inst->theme.Accent);
            }
            COLORREF fg = it.disabled ? inst->theme.TextLow : inst->theme.TextHi;
            if (it.checked)
            {
                RECT ir = {row.left + Dpi(inst, 8), row.top + Dpi(inst, 6),
                           row.left + Dpi(inst, 22), row.bottom - Dpi(inst, 6)};
                DrawIcon(hdc, inst, Icon::Check, ir, inst->theme.Accent, 2);
            }
            int textLeft = row.left + Dpi(inst, 28);
            if (it.hasSwatch)
            {
                // The swatch carries the colour; the label and the check carry the
                // meaning, so nothing relies on colour alone.
                const int r = Dpi(inst, 7);
                const int cx = textLeft + r;
                const int cy = (row.top + row.bottom) / 2;
                Circle(hdc, cx, cy, r + 1, inst->theme.Border);
                Circle(hdc, cx, cy, r, it.swatch);
                textLeft += r * 2 + Dpi(inst, 10);
            }
            HFONT of = (HFONT)SelectObject(hdc, inst->font);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, fg);
            if (it.submenu)
            {
                RECT cr = {row.right - Dpi(inst, 28), row.top, row.right - Dpi(inst, 12), row.bottom};
                SetTextColor(hdc, open ? inst->theme.Accent : inst->theme.TextMid);
                DrawTextW(hdc, L"\u203A", -1, &cr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(hdc, fg);
            }
            RECT tr = {textLeft, row.top, row.right - Dpi(inst, 80), row.bottom};
            DrawTextW(hdc, it.label.c_str(), -1, &tr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (!it.shortcut.empty())
            {
                SetTextColor(hdc, inst->theme.TextLow);
                HFONT os = (HFONT)SelectObject(hdc, inst->fontSmall);
                RECT sr = {row.right - Dpi(inst, 80), row.top, row.right - Dpi(inst, 12),
                           row.bottom};
                DrawTextW(hdc, it.shortcut.c_str(), -1, &sr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(hdc, os);
            }
            SelectObject(hdc, of);
            top += inst->menuItemH;
        }
        canvas.Present();
        canvas.Reset();
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        if (!level)
            return 0;
        if (!level->tracking)
        {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, h, 0};
            level->tracking = TrackMouseEvent(&track) != FALSE;
        }
        // The pointer reached this level, so the path to it is settled: keep
        // the parent on the row that opened it instead of the last row crossed.
        if (level->depth > 0)
        {
            MenuLevel *parent = inst->menuLevels[level->depth - 1];
            KillTimer(parent->wnd, kMenuHoverTimer);
            if (parent->hot != parent->openRow)
            {
                parent->hot = parent->openRow;
                InvalidateRect(parent->wnd, nullptr, FALSE);
            }
        }
        int idx = MenuItemAtY(inst, level->items, GET_Y_LPARAM(l));
        if (idx >= 0 && !MenuItemSelectable(level->items[idx]))
            idx = -1;
        SetMenuHot(level, idx);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (level)
        {
            level->tracking = false;
            KillTimer(h, kMenuHoverTimer);
            if (level->hot >= 0)
            {
                level->hot = -1;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_TIMER:
        if (level && w == kMenuHoverTimer)
        {
            KillTimer(h, kMenuHoverTimer);
            SyncMenuCascade(level);
            return 0;
        }
        break;
    case WM_LBUTTONDOWN:
        if (level)
            ChooseMenuRow(level, MenuItemAtY(inst, level->items, GET_Y_LPARAM(l)));
        return 0;
    case WM_LBUTTONUP:
        return 0;
    case WM_KILLFOCUS:
        if (inst)
        {
            inst->menuDone = true;
            PostMessageW(h, WM_NULL, 0, 0);
        }
        return 0;
    case WM_KEYDOWN:
    {
        // Only the root level has focus; keys act on the deepest open level.
        if (!inst || inst->menuLevels.empty())
            return 0;
        MenuLevel *deep = inst->menuLevels.back();
        switch (w)
        {
        case VK_ESCAPE:
        case VK_LEFT:
            if (inst->menuLevels.size() > 1)
            {
                MenuLevel *parent = inst->menuLevels[inst->menuLevels.size() - 2];
                const int row = parent->openRow;
                CloseMenuLevelsAbove(inst, (size_t)parent->depth);
                SetMenuHot(parent, row);
                KillTimer(parent->wnd, kMenuHoverTimer);
            }
            else if (w == VK_ESCAPE)
            {
                inst->menuResult = 0;
                inst->menuDone = true;
                PostMessageW(h, WM_NULL, 0, 0);
            }
            return 0;
        case VK_UP:
        case VK_DOWN:
        {
            const int start = deep->hot >= 0 ? deep->hot : (w == VK_DOWN ? -1 : 0);
            SetMenuHot(deep, NextMenuRow(deep, start, w == VK_DOWN ? 1 : -1));
            KillTimer(deep->wnd, kMenuHoverTimer);
            return 0;
        }
        case VK_RIGHT:
            if (deep->hot >= 0 && deep->items[deep->hot].submenu)
            {
                OpenMenuCascade(deep, deep->hot);
                MenuLevel *child = inst->menuLevels.back();
                if (child != deep)
                    SetMenuHot(child, NextMenuRow(child, -1, 1));
            }
            return 0;
        case VK_RETURN:
        case VK_SPACE:
            if (deep->hot >= 0)
            {
                const bool cascade = deep->items[deep->hot].submenu;
                ChooseMenuRow(deep, deep->hot);
                MenuLevel *child = inst->menuLevels.back();
                if (cascade && child != deep)
                    SetMenuHot(child, NextMenuRow(child, -1, 1));
            }
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        if (inst)
        {
            inst->menuResult = 0;
            inst->menuDone = true;
            PostMessageW(h, WM_NULL, 0, 0);
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void EnsureMenuClass()
{
    static bool registered = false;
    if (registered)
        return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = MenuProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = MENU_CLASS;
    RegisterClassW(&wc);
    registered = true;
}

/// Sizes a level's window to its items, anchored at (x, y) and kept inside the
/// work area of the monitor it opens on. When the menu would cross the right
/// edge and `flipRight` is not INT_MIN, it opens leftwards with its right edge
/// at `flipRight` instead (a cascade beside its parent); otherwise it is pushed
/// back on screen.
static void FitMenuWindow(MenuLevel *level, int x, int y, int flipRight)
{
    KOPACpadInstance *inst = level->inst;
    HDC hdc = GetDC(nullptr);
    HFONT of = (HFONT)SelectObject(hdc, inst->font);
    int maxW = Dpi(inst, 160);
    for (const auto &it : level->items)
    {
        if (it.separator)
            continue;
        SIZE sz{};
        GetTextExtentPoint32W(hdc, it.label.c_str(), (int)it.label.size(), &sz);
        int need = sz.cx + Dpi(inst, 28 + 80 + 32) + (it.hasSwatch ? Dpi(inst, 24) : 0);
        if (need > maxW)
            maxW = need;
    }
    SelectObject(hdc, of);
    ReleaseDC(nullptr, hdc);
    int totalH = inst->menuPadY * 2;
    for (const auto &it : level->items)
        totalH += MenuRowHeight(inst, it);

    RECT wa{};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    const POINT anchor = {x, y};
    if (GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi))
        wa = mi.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (x + maxW > wa.right)
        x = (flipRight != INT_MIN && flipRight - maxW >= wa.left) ? flipRight - maxW
                                                                  : wa.right - maxW;
    if (y + totalH > wa.bottom)
        y = wa.bottom - totalH;
    if (x < wa.left)
        x = wa.left;
    if (y < wa.top)
        y = wa.top;
    SetWindowPos(level->wnd, HWND_TOPMOST, x, y, maxW, totalH, SWP_NOACTIVATE);
    const int radius = Dpi(inst, 8);
    if (HRGN region = CreateRoundRectRgn(0, 0, maxW + 1, totalH + 1, radius * 2, radius * 2))
    {
        // The window owns the region once SetWindowRgn succeeds.
        if (!SetWindowRgn(level->wnd, region, TRUE))
            DeleteObject(region);
    }
    InvalidateRect(level->wnd, nullptr, FALSE);
}

using MenuPageBuilder = std::vector<MenuItem> (*)(KOPACpadInstance *, int);

/// Runs a themed menu modally and returns the chosen command, or 0. When
/// `pages` is set, an item marked `submenu` opens the page that `pages` builds
/// for its id as a cascade to the right of the menu (to the left when there is
/// no room), on hover after the system menu delay, on click, or with the Right
/// arrow key. Cascades never take activation, so the root keeps the focus and
/// a click anywhere else still closes the whole menu.
static int RunThemedMenu(KOPACpadInstance *inst, HWND owner, int x, int y,
                         const std::vector<MenuItem> &items, MenuPageBuilder pages)
{
    EnsureMenuClass();
    CloseMenuLevelsAbove(inst, 0);
    for (MenuLevel *stale : inst->menuLevels)
    {
        if (stale->wnd)
            DestroyWindow(stale->wnd);
        delete stale;
    }
    inst->menuLevels.clear();
    inst->menuPages = pages;
    inst->menuItemH = Dpi(inst, 32);
    inst->menuPadY = Dpi(inst, 6);

    MenuLevel *root = new MenuLevel();
    root->inst = inst;
    root->items = items;
    root->wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, MENU_CLASS, L"", WS_POPUP, x, y,
                                1, 1, owner, nullptr, g_hInst, nullptr);
    if (!root->wnd)
    {
        delete root;
        inst->menuPages = nullptr;
        return 0;
    }
    SetWindowLongPtrW(root->wnd, GWLP_USERDATA, (LONG_PTR)root);
    inst->menuLevels.push_back(root);
    inst->menuResult = 0;
    inst->menuDone = false;
    FitMenuWindow(root, x, y, INT_MIN);
    ShowWindow(root->wnd, SW_SHOW);
    SetForegroundWindow(root->wnd);
    SetFocus(root->wnd);

    MSG msg;
    while (!inst->menuDone && GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    const int result = inst->menuResult;

    // Cascades first, so no level outlives the window that owns it.
    while (!inst->menuLevels.empty())
    {
        MenuLevel *level = inst->menuLevels.back();
        inst->menuLevels.pop_back();
        if (level->wnd)
            DestroyWindow(level->wnd);
        delete level;
    }
    inst->menuPages = nullptr;
    return result;
}

int ShowThemedMenuInst(KOPACpadInstance *inst, HWND owner, int x, int y,
                       const std::vector<MenuItem> &items)
{
    return RunThemedMenu(inst, owner, x, y, items, nullptr);
}

// ========================================================================
//  Owner-draw buttons
// ========================================================================

static bool ButtonStyleFor(KOPACpadInstance *inst, int id, BtnStyle &st)
{
    switch (id)
    {
    case IDC_TB_MENU:
        st = {Icon::Menu, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_NEW:
        st = {Icon::New, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_OPEN:
        st = {Icon::Open, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_SAVE:
        st = {Icon::Save, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_UNDO:
        st = {Icon::Undo, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_REDO:
        st = {Icon::Redo, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_FIND:
        st = {Icon::Find, false, true, inst->searchOpen, inst->theme.IconIdle};
        return true;
    case IDC_TB_ZOOM_IN:
        st = {Icon::ZoomIn, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_ZOOM_OUT:
        st = {Icon::ZoomOut, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_TB_WRAP:
        st = {Icon::Wrap, false, true, inst->wordWrap, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_NEXT:
        st = {Icon::Next, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_PREV:
        st = {Icon::Prev, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_CLOSE:
        st = {Icon::Close, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_CASE:
        st = {Icon::Case, false, true, inst->searchCase, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_REPL_ONE:
        st = {Icon::Replace, false, true, false, inst->theme.IconIdle};
        return true;
    case IDC_SEARCH_REPL_ALL:
        st = {Icon::ReplaceAll, false, true, false, inst->theme.IconIdle};
        return true;
    }
    return false;
}

static void DrawButtonFace(KOPACpadInstance *inst, const DRAWITEMSTRUCT *d, HDC hdc);

static void DrawButton(KOPACpadInstance *inst, const DRAWITEMSTRUCT *d)
{
    // The face is a fill, a rounded chip and a stroked glyph. Drawn straight to
    // the button DC each hover shows the bare fill for a frame; compose it first.
    MemoryCanvas canvas(d->hDC, d->rcItem);
    DrawButtonFace(inst, d, canvas.Dc());
    canvas.Present();
}

static void DrawButtonFace(KOPACpadInstance *inst, const DRAWITEMSTRUCT *d, HDC hdc)
{
    BtnStyle st{};
    if (!ButtonStyleFor(inst, (int)d->CtlID, st))
    {
        FillSolid(hdc, d->rcItem, inst->theme.BgApp);
        return;
    }
    RECT rc = d->rcItem;
    bool down = (d->itemState & ODS_SELECTED) != 0;
    bool hot = !down && (d->hwndItem == inst->hotBtn);
    bool disabled = (d->itemState & ODS_DISABLED) != 0;
    if (inst->readOnly)
    {
        int id = (int)d->CtlID;
        if (id == IDC_TB_UNDO || id == IDC_TB_REDO)
            disabled = true;
    }
    COLORREF parentBg = inst->theme.BgApp;
    bool onPanel = (d->CtlID >= IDC_SEARCH_NEXT && d->CtlID <= IDC_SEARCH_REPL_ALL) ||
                   (d->CtlID >= IDC_TB_MENU && d->CtlID <= IDC_TB_WRAP);
    if (onPanel)
        parentBg = inst->theme.BgPanel;
    FillSolid(hdc, rc, parentBg);
    COLORREF fg = st.fg;
    if (disabled)
        fg = inst->theme.TextLow;
    else if (st.active)
        fg = inst->theme.IconActive;
    else if (hot)
        fg = inst->theme.IconActive;
    bool drawBg = hot || st.active || down;
    if (st.chipBg)
        FillRoundRect(hdc, rc, Dpi(inst, 10), down ? inst->theme.BgBtnHi : inst->theme.BgBtn);
    else if (st.rail)
    {
        if (drawBg)
            FillRoundRect(hdc, rc, Dpi(inst, 10),
                          down ? inst->theme.BgBtnHi : inst->theme.BgRailHi);
    }
    else
    {
        if (drawBg)
            FillRoundRect(hdc, rc, Dpi(inst, 8),
                          down ? inst->theme.BgBtnHi : inst->theme.BgRailHi);
    }
    int minDim = (std::min)(rc.right - rc.left, rc.bottom - rc.top);
    int inset = minDim / 5;
    RECT ir = {rc.left + inset, rc.top + inset, rc.right - inset, rc.bottom - inset};
    DrawIcon(hdc, inst, st.icon, ir, fg, 2);
}

static void UpdateHotButton(KOPACpadInstance *inst, HWND parent, LPARAM lParam)
{
    POINT p = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    HWND child = ChildWindowFromPointEx(parent, p,
                                        CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
    if (child == parent)
        child = nullptr;
    if (child != inst->hotBtn)
    {
        HWND old = inst->hotBtn;
        inst->hotBtn = child;
        if (old)
            InvalidateRect(old, nullptr, FALSE);
        if (child)
            InvalidateRect(child, nullptr, FALSE);
    }
}

static HWND MakeButton(KOPACpadInstance *inst, HWND parent, int id, const wchar_t *text)
{
    HWND h = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0,
                           10, 10, parent, (HMENU)(INT_PTR)id, inst->hInst, nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)inst->font, TRUE);
    SetWindowSubclass(h, ToolbarBtnProc, static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(inst));
    return h;
}

/// Subclass shared by every owner-drawn button. refData is the owning instance:
/// a toolbar button's parent is the toolbar host, which carries no instance.
LRESULT CALLBACK ToolbarBtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR refData)
{
    KOPACpadInstance *inst = reinterpret_cast<KOPACpadInstance *>(refData);
    const bool onToolbar = inst && GetParent(h) == inst->hToolbarHost;
    switch (m)
    {
    case WM_ERASEBKGND:
        // WM_DRAWITEM paints every pixel; erasing first flashes the class brush.
        return 1;
    case WM_LBUTTONDBLCLK:
        // BUTTON turns a fast second click into a double-click and drops it;
        // zoom and undo should repeat as quickly as the user clicks.
        return DefSubclassProc(h, WM_LBUTTONDOWN, w, l);
    case WM_MOUSEMOVE:
    {
        if (inst && inst->hotBtn != h)
        {
            HWND old = inst->hotBtn;
            inst->hotBtn = h;
            if (old)
                InvalidateRect(old, nullptr, FALSE);
            InvalidateRect(h, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = h;
        TrackMouseEvent(&tme);
        break;
    }
    case WM_MOUSELEAVE:
        if (inst && inst->hotBtn == h)
        {
            inst->hotBtn = nullptr;
            InvalidateRect(h, nullptr, FALSE);
        }
        break;
    case WM_RBUTTONUP:
    {
        if (!onToolbar)
            break;
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ClientToScreen(h, &pt);
        ShowToolbarMenu(inst, inst->hSelf, pt.x, pt.y);
        return 0;
    }
    case WM_CONTEXTMENU:
    {
        if (!onToolbar)
            break;
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        if (x == -1 && y == -1)
        {
            RECT br;
            GetWindowRect(h, &br);
            x = br.left + 10;
            y = br.top + 10;
        }
        ShowToolbarMenu(inst, inst->hSelf, x, y);
        return 0;
    }
    }
    return DefSubclassProc(h, m, w, l);
}

LRESULT CALLBACK ToolbarHostProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    KOPACpadInstance *inst = GetInstance(GetParent(h));
    switch (m)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC target = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        MemoryCanvas canvas(target, rc);
        HDC hdc = canvas.Dc();
        if (inst)
        {
            FillSolid(hdc, rc, inst->theme.BgPanel);
            RECT sep = rc;
            switch (inst->tbDock)
            {
            case TBDOCK_TOP:
                sep.top = rc.bottom - 1;
                break;
            case TBDOCK_BOTTOM:
                sep.bottom = rc.top + 1;
                break;
            case TBDOCK_LEFT:
                sep.left = rc.right - 1;
                break;
            case TBDOCK_RIGHT:
                sep.right = rc.left + 1;
                break;
            default:
                sep.top = rc.bottom - 1;
                break;
            }
            FillSolid(hdc, sep, inst->theme.BorderSoft);
        }
        canvas.Present();
        canvas.Reset();
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        if (inst)
            UpdateHotButton(inst, h, l);
        return 0;
    }
    case WM_CONTEXTMENU:
    {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        if (x == -1 && y == -1)
        {
            RECT br;
            GetWindowRect(h, &br);
            x = br.left + 20;
            y = br.top + 20;
        }
        if (inst)
            ShowToolbarMenu(inst, inst->hSelf, x, y);
        return 0;
    }
    case WM_CLOSE:
        if (inst && inst->tbDock == TBDOCK_FLOAT)
        {
            SetToolbarDock(inst, TBDOCK_TOP);
            return 0;
        }
        break;
    case WM_COMMAND:
    case WM_DRAWITEM:
    case WM_NOTIFY:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORBTN:
        if (inst && inst->hSelf)
            return SendMessageW(inst->hSelf, m, w, l);
        return 0;
    case WM_SETFOCUS:
        if (inst && inst->hSelf)
            SetFocus(inst->hSelf);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ========================================================================
//  Search visibility
// ========================================================================

void ShowSearch(KOPACpadInstance *inst, bool open, bool withReplace)
{
    inst->searchOpen = open;
    inst->replaceOpen = open && withReplace;
    int cmdShow = open ? SW_SHOW : SW_HIDE;
    HWND firstRow[5] = {inst->hSearchFind, inst->hSearchNext, inst->hSearchPrev, inst->hSearchClose,
                        inst->hSearchCase};
    for (HWND h : firstRow)
        if (h)
            ShowWindow(h, cmdShow);
    HWND secondRow[3] = {inst->hSearchRepl, inst->hSearchReplOne, inst->hSearchReplAll};
    for (HWND h : secondRow)
        if (h)
            ShowWindow(h, (open && withReplace) ? SW_SHOW : SW_HIDE);
    if (inst->hTbBtns[6])
        InvalidateRect(inst->hTbBtns[6], nullptr, TRUE);
    UpdateLayout(inst, inst->hSelf);
    InvalidateRect(inst->hSelf, nullptr, TRUE);
    if (open)
    {
        SetFocus(inst->hSearchFind);
        DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
        int s = LOWORD(sel), e = HIWORD(sel);
        if (e > s && (e - s) < 128)
        {
            std::wstring cur(e - s, 0);
            TEXTRANGEW tr{};
            tr.chrg.cpMin = s;
            tr.chrg.cpMax = e;
            tr.lpstrText = cur.data();
            SendMessageW(inst->hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
            if (!cur.empty() && cur.find(L"\r\n") == std::wstring::npos &&
                cur.find(L'\r') == std::wstring::npos)
            {
                SetWindowTextW(inst->hSearchFind, cur.c_str());
                SendMessageW(inst->hSearchFind, EM_SETSEL, 0, -1);
            }
        }
    }
    else
        SetFocus(inst->hEdit);
}

// ========================================================================
//  Tab context menu
// ========================================================================

void ShowTabMenu(KOPACpadInstance *inst, int index, int x, int y)
{
    std::vector<MenuItem> items;
    auto add = [&](int id, const wchar_t *label, const wchar_t *sc = L"", bool disabled = false)
    {
        MenuItem it;
        it.id = id;
        it.label = label;
        it.shortcut = sc;
        it.disabled = disabled;
        items.push_back(it);
    };
    auto sep = [&]()
    {
        MenuItem it;
        it.separator = true;
        items.push_back(it);
    };
    bool hasTab = (index >= 0 && index < (int)inst->docs.size());
    bool hasFile = hasTab && !inst->docs[index]->filePath.empty();
    add(IDM_TAB_RENAME, L"Rename...", L"F2", !hasTab);
    sep();
    add(IDM_TAB_CLOSE, L"Close", L"Ctrl+W", !hasTab);
    add(IDM_TAB_CLOSE_OTHERS, L"Close others", L"", !hasTab || inst->docs.size() <= 1);
    add(IDM_TAB_CLOSE_RIGHT, L"Close to the right", L"",
        !hasTab || index >= (int)inst->docs.size() - 1);
    add(IDM_TAB_CLOSE_ALL, L"Close all", L"");
    sep();
    add(IDM_TAB_SAVE_AS, L"Save as...", L"Ctrl+Shift+S", !hasTab);
    add(IDM_TAB_COPY_PATH, L"Copy full path", L"", !hasFile);
    add(IDM_TAB_REVEAL, L"Open file location", L"", !hasFile);
    int chosen = ShowThemedMenuInst(inst, inst->hSelf, x, y, items);
    switch (chosen)
    {
    case IDM_TAB_RENAME:
        BeginRenameTab(inst, index);
        break;
    case IDM_TAB_CLOSE:
        CloseDoc(inst, index);
        break;
    case IDM_TAB_CLOSE_OTHERS:
    {
        if (!hasTab)
            break;
        for (int i = (int)inst->docs.size() - 1; i >= 0; --i)
        {
            if (i == index)
                continue;
            if (!CloseDoc(inst, i))
                break;
            if (i < index)
                index--;
        }
        SetActiveDoc(inst, index);
        break;
    }
    case IDM_TAB_CLOSE_RIGHT:
    {
        if (!hasTab)
            break;
        for (int i = (int)inst->docs.size() - 1; i > index; --i)
            if (!CloseDoc(inst, i))
                break;
        break;
    }
    case IDM_TAB_CLOSE_ALL:
        CloseAllDocs(inst);
        break;
    case IDM_TAB_SAVE_AS:
        SetActiveDoc(inst, index);
        DoSave(inst, true);
        break;
    case IDM_TAB_COPY_PATH:
    {
        if (!hasFile)
            break;
        const std::wstring &path = inst->docs[index]->filePath;
        if (!OpenClipboard(inst->isChild ? inst->hParent : inst->hSelf))
            break;
        EmptyClipboard();
        const size_t bytes = (path.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes))
        {
            if (void *dst = GlobalLock(mem))
            {
                memcpy(dst, path.c_str(), bytes);
                GlobalUnlock(mem);
                if (!SetClipboardData(CF_UNICODETEXT, mem))
                    GlobalFree(mem);
            }
            else
                GlobalFree(mem);
        }
        CloseClipboard();
        break;
    }
    case IDM_TAB_REVEAL:
    {
        if (!hasFile)
            break;
        Document *d = inst->docs[index];
        std::wstring arg = L"/select,\"" + d->filePath + L"\"";
        ShellExecuteW(inst->isChild ? inst->hParent : inst->hSelf, L"open", L"explorer.exe",
                      arg.c_str(), nullptr, SW_SHOWNORMAL);
        break;
    }
    }
}

// ========================================================================
//  Page setup, print, go to, help
// ========================================================================

/// Starts a second copy of the executable, the way File > New Window does.
/// Shows who created the active document and who saved it last.
static void DoDocumentInfo(KOPACpadInstance *inst)
{
    Document *d = Active(inst);
    if (!d)
        return;
    auto orUnknown = [](const std::wstring &value) {
        return value.empty() ? std::wstring(L"unknown") : value;
    };
    std::wstring text = L"Document: " + d->Title() + L"\r\n";
    text += L"File: " + (d->filePath.empty() ? std::wstring(L"not saved yet") : d->filePath) +
            L"\r\n\r\n";
    text += L"Encoding: " + EncodingShortName(d->encoding) + L"\r\n";
    text += L"Line endings: " + std::wstring(LineEndingName(d->eol)) + L"\r\n\r\n";
    text += L"Created by: " + orUnknown(d->createdBy) + L"\r\n";
    text += L"Created at (UTC): " + orUnknown(d->createdAt) + L"\r\n";
    text += L"Last saved by: " + orUnknown(d->modifiedBy) + L"\r\n";
    text += L"Last saved at (UTC): " + orUnknown(d->modifiedAt) + L"\r\n\r\n";
    text += L"Signed in as: " + orUnknown(g_currentUser);
    if (d->createdBy.empty() && !d->filePath.empty())
        text += L"\r\n\r\nThis file carries no KOPACpad authorship stamp: it was made "
                L"elsewhere, or the stamp was lost when it was copied off an NTFS drive.";
    MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf, text.c_str(), L"Document info",
                MB_OK | MB_ICONINFORMATION);
}

/// Saves every tab with unsaved changes, asking for a name where a tab has
/// none. Stops at the first Save As the user cancels.
static void DoSaveAll(KOPACpadInstance *inst)
{
    SyncToActive(inst);
    const int original = inst->activeDoc;
    for (int i = 0; i < (int)inst->docs.size(); ++i)
    {
        if (!inst->docs[i]->modified)
            continue;
        SetActiveDoc(inst, i);
        DoSave(inst, false);
        if (inst->modified)
            return;
    }
    if (original >= 0 && original < (int)inst->docs.size())
        SetActiveDoc(inst, original);
}

/// Starts another KOPACpad process, optionally opening `path` in it.
static void LaunchWindow(KOPACpadInstance *inst, const std::wstring &path)
{
    wchar_t exe[MAX_PATH] = L"";
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
        return;
    const std::wstring args = path.empty() ? std::wstring() : L"\"" + path + L"\"";
    ShellExecuteW(inst->isChild ? inst->hParent : inst->hSelf, L"open", exe,
                  args.empty() ? nullptr : args.c_str(), nullptr, SW_SHOWNORMAL);
}

static void DoNewWindow(KOPACpadInstance *inst)
{
    wchar_t exe[MAX_PATH] = L"";
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
        return;
    ShellExecuteW(inst->isChild ? inst->hParent : inst->hSelf, L"open", exe, nullptr, nullptr,
                  SW_SHOWNORMAL);
}

/// Collects printer margins in thousandths of an inch; Print uses them.
static void DoPageSetup(KOPACpadInstance *inst)
{
    PAGESETUPDLGW ps{};
    ps.lStructSize = sizeof(ps);
    ps.hwndOwner = inst->isChild ? inst->hParent : inst->hSelf;
    ps.Flags = PSD_MARGINS | PSD_INTHOUSANDTHSOFINCHES;
    ps.rtMargin = inst->pageMargins;
    if (PageSetupDlgW(&ps))
        inst->pageMargins = ps.rtMargin;
}

/// Renders the active tab through EM_FORMATRANGE, one page at a time, with a
/// file-name header and a page-number footer.
static void DoPrint(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return;
    PRINTDLGW pd{};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = inst->isChild ? inst->hParent : inst->hSelf;
    pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
    if (!PrintDlgW(&pd) || !pd.hDC)
        return;
    HDC hdc = pd.hDC;
    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = APP_NAME;
    if (StartDocW(hdc, &di) <= 0)
    {
        DeleteDC(hdc);
        GlobalFree(pd.hDevMode);
        GlobalFree(pd.hDevNames);
        return;
    }

    const int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
    const int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    RECT pageRect = {0, 0, GetDeviceCaps(hdc, HORZRES), GetDeviceCaps(hdc, VERTRES)};
    RECT bodyRect = {MulDiv(inst->pageMargins.left, dpiX, 1000),
                     MulDiv(inst->pageMargins.top, dpiY, 1000),
                     pageRect.right - MulDiv(inst->pageMargins.right, dpiX, 1000),
                     pageRect.bottom - MulDiv(inst->pageMargins.bottom, dpiY, 1000)};
    if (bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
        bodyRect = {pageRect.right / 10, pageRect.top / 10, pageRect.right - pageRect.right / 10,
                    pageRect.bottom - pageRect.bottom / 10};

    FORMATRANGE fr{};
    fr.hdc = hdc;
    fr.hdcTarget = hdc;
    fr.rc = bodyRect;
    fr.rcPage = pageRect;
    const LONG total = (LONG)SendMessageW(inst->hEdit, WM_GETTEXTLENGTH, 0, 0);
    std::wstring headerName = inst->currentFile.empty() ? L"Untitled" : BaseNameW(inst->currentFile);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));

    LONG start = 0;
    int pageNo = 0;
    bool ok = true;
    while (start <= total)
    {
        fr.chrg.cpMin = start;
        fr.chrg.cpMax = -1;
        const LONG fit = (LONG)SendMessageW(inst->hEdit, EM_FORMATRANGE, FALSE, (LPARAM)&fr);
        if (fit <= start)
            break;
        fr.chrg.cpMin = start;
        fr.chrg.cpMax = fit;
        if (StartPage(hdc) <= 0)
        {
            ok = false;
            break;
        }
        ++pageNo;
        SendMessageW(inst->hEdit, EM_FORMATRANGE, TRUE, (LPARAM)&fr);
        RECT headerRect = {bodyRect.left, pageRect.top, bodyRect.right, bodyRect.top};
        DrawTextW(hdc, headerName.c_str(), (int)headerName.size(), &headerRect,
                  DT_CENTER | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        wchar_t footer[64];
        wsprintfW(footer, L"Page %d", pageNo);
        RECT footerRect = {bodyRect.left, bodyRect.bottom, bodyRect.right, pageRect.bottom};
        DrawTextW(hdc, footer, -1, &footerRect, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
        if (EndPage(hdc) <= 0)
        {
            ok = false;
            break;
        }
        if (fit >= total)
            break;
        start = fit;
    }
    SendMessageW(inst->hEdit, EM_FORMATRANGE, FALSE, 0);
    if (ok)
        EndDoc(hdc);
    else
        AbortDoc(hdc);
    DeleteDC(hdc);
    GlobalFree(pd.hDevMode);
    GlobalFree(pd.hDevNames);
}

static int s_gotoLine = 1;

static INT_PTR CALLBACK GoToDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        BeginDialogTheme(hDlg);
        wchar_t buf[32];
        wsprintfW(buf, L"%d", s_gotoLine);
        SetDlgItemTextW(hDlg, IDC_GOTO_LINE, buf);
        SendDlgItemMessageW(hDlg, IDC_GOTO_LINE, EM_SETSEL, 0, -1);
        SendMessageW(hDlg, DM_SETDEFID, IDOK, 0);
        SetFocus(GetDlgItem(hDlg, IDC_GOTO_LINE));
        return FALSE;
    }
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            wchar_t buf[32] = L"";
            GetDlgItemTextW(hDlg, IDC_GOTO_LINE, buf, 32);
            s_gotoLine = (int)wcstol(buf, nullptr, 10);
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    }
    return FALSE;
}

/// Moves the caret to the requested 1-based line.
static void DoGoTo(KOPACpadInstance *inst)
{
    if (!inst->hEdit)
        return;
    s_gotoLine = GetCaretLine(inst);
    if (ShowBrandDialog(inst, inst->hSelf, IDD_GOTO, GoToDialogProc) != IDOK)
        return;
    const int line = s_gotoLine < 1 ? 1 : s_gotoLine;
    const LONG charIndex = (LONG)SendMessageW(inst->hEdit, EM_LINEINDEX, line - 1, 0);
    if (charIndex < 0)
    {
        MessageBoxW(inst->isChild ? inst->hParent : inst->hSelf,
                    L"The line number is beyond the end of the file.", APP_NAME,
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    SendMessageW(inst->hEdit, EM_SETSEL, charIndex, charIndex);
    SendMessageW(inst->hEdit, EM_SCROLLCARET, 0, 0);
    SetFocus(inst->hEdit);
}

static INT_PTR CALLBACK HelpDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
        BeginDialogTheme(hDlg);
        SendDlgItemMessageW(hDlg, IDC_HELP_TITLE, WM_SETFONT, (WPARAM)DialogTitleFont(hDlg), TRUE);
        SetDlgItemTextW(hDlg, IDC_HELP_TEXT, kHelpText);
        SendMessageW(hDlg, DM_SETDEFID, IDOK, 0);
        return TRUE;
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(hDlg, IDOK);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK AboutDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        BeginDialogTheme(hDlg);
        SendDlgItemMessageW(hDlg, IDC_ABOUT_LOGO, STM_SETIMAGE, IMAGE_BITMAP,
                            (LPARAM)BadgeBitmap());
        SendDlgItemMessageW(hDlg, IDC_ABOUT_TITLE, WM_SETFONT, (WPARAM)DialogTitleFont(hDlg),
                            TRUE);
        wchar_t version[64];
        wsprintfW(version, L"Version %s", kAppVersion);
        SetDlgItemTextW(hDlg, IDC_ABOUT_VERSION, version);
        SetDlgItemTextW(hDlg, IDC_ABOUT_BODY,
                        L"A native Win32 text editor with the full Microsoft Notepad "
                        L"command set, built on Rich Edit and the Windows SDK.\r\n\r\n"
                        L"MIT License\r\n"
                        L"Copyright (c) 2026 Vane Karamitrov");
        SendMessageW(hDlg, DM_SETDEFID, IDOK, 0);
        return TRUE;
    }
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(hDlg, IDOK);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    }
    return FALSE;
}

static void DoHelp(KOPACpadInstance *inst, HWND hWnd)
{
    ShowBrandDialog(inst, hWnd, IDD_HELP, HelpDialogProc);
}

static void DoAbout(KOPACpadInstance *inst, HWND hWnd)
{
    ShowBrandDialog(inst, hWnd, IDD_ABOUT, AboutDialogProc);
}

// ========================================================================
//  Command dispatch
// ========================================================================

// ---- Encoding commands ----

static int EncodingPageId(int purpose, int group)
{
    return IDM_PAGE_ENC_FIRST + purpose * IDM_PAGE_ENC_SPAN + group;
}

static bool IsEncodingPage(int page)
{
    return page >= IDM_PAGE_ENC_FIRST &&
           page < IDM_PAGE_ENC_FIRST + IDM_ENC_PURPOSES * IDM_PAGE_ENC_SPAN;
}

/// The encoding a purpose currently stands at; `none` when there is nothing to
/// mark (Auto-detect is on, or no document is open).
static TextEncoding SelectedEncoding(KOPACpadInstance *inst, int purpose, bool &none)
{
    none = false;
    switch (purpose)
    {
    case IDM_ENC_PURPOSE_NEW:
        return inst->newEncoding;
    case IDM_ENC_PURPOSE_OPEN:
        none = inst->openAutoDetect;
        return inst->openEncoding;
    default:
    {
        const Document *doc = Active(inst);
        none = doc == nullptr;
        return doc ? doc->encoding : TextEncoding{};
    }
    }
}

static void InvalidateStatus(KOPACpadInstance *inst)
{
    if (inst->hSelf)
        InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
}

/// Reloads the active document's file, decoding it as `encoding`.
static void ReopenWithEncoding(KOPACpadInstance *inst, const TextEncoding &encoding)
{
    Document *doc = Active(inst);
    if (!doc || doc->filePath.empty())
        return;
    HWND owner = inst->isChild ? inst->hParent : inst->hSelf;
    if (doc->modified &&
        MessageBoxW(owner, L"Reopening the file discards the unsaved changes in this tab. Continue?",
                    APP_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::wstring text;
    TextEncoding read;
    LineEnding eol = LineEnding::Crlf;
    if (!ReadFileText(doc->filePath, text, read, eol, &encoding))
    {
        const std::wstring message = L"Could not read the file as " + EncodingShortName(encoding) +
                                     L":\r\n" + doc->filePath;
        MessageBoxW(owner, message.c_str(), APP_NAME, MB_OK | MB_ICONWARNING);
        return;
    }
    SetTextW(inst->hSelf, text.c_str());
    doc->encoding = read;
    doc->eol = eol;
    InvalidateStatus(inst);
}

/// Runs one of the encoding commands (see IDM_ENC_FIRST).
static void ApplyEncodingCommand(KOPACpadInstance *inst, int cmd)
{
    if (cmd == IDM_ENC_OPEN_AUTO)
    {
        inst->openAutoDetect = true;
        if (!inst->hostManaged)
            RegWriteStr(L"EncodingOpen", L"auto");
        return;
    }
    const int purpose = (cmd - IDM_ENC_FIRST) / IDM_ENC_SPAN;
    const int index = (cmd - IDM_ENC_FIRST) % IDM_ENC_SPAN;
    const std::vector<EncodingInfo> &list = EncodingCatalogue();
    if (index < 0 || index >= (int)list.size())
        return;
    const TextEncoding encoding = list[index].encoding;
    switch (purpose)
    {
    case IDM_ENC_PURPOSE_DOC:
        if (Document *doc = Active(inst); doc && doc->encoding != encoding)
        {
            // Takes effect at the next save, so the tab shows it as changed.
            doc->encoding = encoding;
            SetModified(inst, true);
            InvalidateStatus(inst);
        }
        break;
    case IDM_ENC_PURPOSE_REOPEN:
        ReopenWithEncoding(inst, encoding);
        break;
    case IDM_ENC_PURPOSE_NEW:
        inst->newEncoding = encoding;
        if (!inst->hostManaged)
            RegWriteStr(L"EncodingNew", EncodingToKey(encoding));
        break;
    case IDM_ENC_PURPOSE_OPEN:
        inst->openAutoDetect = false;
        inst->openEncoding = encoding;
        if (!inst->hostManaged)
            RegWriteStr(L"EncodingOpen", EncodingToKey(encoding));
        break;
    }
}

/// One encoding page: the purpose's root lists Unicode forms directly and every
/// other group as a cascade; a group page lists that group's code pages.
static std::vector<MenuItem> BuildEncodingPage(KOPACpadInstance *inst, int page)
{
    std::vector<MenuItem> items;
    const int purpose = (page - IDM_PAGE_ENC_FIRST) / IDM_PAGE_ENC_SPAN;
    const int group = (page - IDM_PAGE_ENC_FIRST) % IDM_PAGE_ENC_SPAN;
    bool none = false;
    const TextEncoding selected = SelectedEncoding(inst, purpose, none);
    const std::vector<EncodingInfo> &list = EncodingCatalogue();
    auto addEncoding = [&](int index)
    {
        MenuItem it;
        it.id = IDM_ENC_FIRST + purpose * IDM_ENC_SPAN + index;
        it.label = list[index].name;
        it.checked = !none && list[index].encoding == selected;
        items.push_back(it);
    };
    auto heading = [&](const wchar_t *label)
    {
        MenuItem it;
        it.heading = true;
        it.label = label;
        items.push_back(it);
    };

    if (group != kEncRootPage)
    {
        heading(EncodingGroupName(group));
        for (int i = 0; i < (int)list.size(); ++i)
        {
            if (list[i].group == group)
                addEncoding(i);
        }
        return items;
    }

    if (purpose == IDM_ENC_PURPOSE_OPEN)
    {
        MenuItem autoItem;
        autoItem.id = IDM_ENC_OPEN_AUTO;
        autoItem.label = L"Auto-detect";
        autoItem.checked = inst->openAutoDetect;
        items.push_back(autoItem);
        MenuItem sep;
        sep.separator = true;
        items.push_back(sep);
    }
    heading(EncodingGroupName(0));
    for (int i = 0; i < (int)list.size(); ++i)
    {
        if (list[i].group == 0)
            addEncoding(i);
    }
    heading(L"Code pages");
    for (int g = 1; g < EncodingGroupCount(); ++g)
    {
        bool any = false;
        bool holdsSelected = false;
        for (const EncodingInfo &info : list)
        {
            if (info.group != g)
                continue;
            any = true;
            holdsSelected = holdsSelected || (!none && info.encoding == selected);
        }
        if (!any)
            continue;
        MenuItem it;
        it.id = EncodingPageId(purpose, g);
        it.label = EncodingGroupName(g);
        it.submenu = true;
        it.checked = holdsSelected;
        items.push_back(it);
    }
    // A code page outside the catalogue (from an older setting or a forced
    // open) is still named, so the current choice is never invisible.
    if (!none && FindEncoding(selected) < 0)
    {
        MenuItem it;
        it.heading = true;
        it.label = L"Current: " + EncodingShortName(selected);
        items.push_back(it);
    }
    return items;
}

/// Label of a menu row that opens an encoding page: "Encoding: UTF-8".
static std::wstring EncodingRowLabel(KOPACpadInstance *inst, const wchar_t *prefix, int purpose)
{
    bool none = false;
    const TextEncoding selected = SelectedEncoding(inst, purpose, none);
    return std::wstring(prefix) + (none ? std::wstring(L"Auto-detect") : EncodingShortName(selected));
}

void DispatchCommand(KOPACpadInstance *inst, HWND hWnd, int cmd)
{
    switch (cmd)
    {
    case IDM_NEW:
        DoNewTab(inst);
        return;
    case IDM_OPEN:
        DoOpen(inst);
        return;
    case IDM_SAVE:
        DoSave(inst, false);
        return;
    case IDM_SAVEAS:
        DoSave(inst, true);
        return;
    case IDM_NEW_WINDOW:
        DoNewWindow(inst);
        return;
    case IDM_PAGE_SETUP:
        DoPageSetup(inst);
        return;
    case IDM_PRINT:
        DoPrint(inst);
        return;
    case IDM_GOTO:
        DoGoTo(inst);
        return;
    case IDM_FIND_PREV:
        ShowSearch(inst, true, false);
        FindNext(inst, true);
        return;
    case IDM_HELP:
        DoHelp(inst, hWnd);
        return;
    case IDM_EXIT:
        SendMessageW(hWnd, WM_CLOSE, 0, 0);
        return;
    case IDM_UNDO:
        if (inst->hEdit && !inst->readOnly)
            SendMessageW(inst->hEdit, EM_UNDO, 0, 0);
        return;
    case IDM_REDO:
        if (inst->hEdit && !inst->readOnly)
            SendMessageW(inst->hEdit, EM_REDO, 0, 0);
        return;
    case IDM_CUT:
        if (inst->hEdit && !inst->readOnly)
            SendMessageW(inst->hEdit, WM_CUT, 0, 0);
        return;
    case IDM_COPY:
        if (inst->hEdit)
            SendMessageW(inst->hEdit, WM_COPY, 0, 0);
        return;
    case IDM_PASTE:
        if (inst->hEdit && !inst->readOnly)
            SendMessageW(inst->hEdit, WM_PASTE, 0, 0);
        return;
    case IDM_DELETE:
        if (inst->hEdit && !inst->readOnly)
            SendMessageW(inst->hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
        return;
    case IDM_SELECTALL:
        if (inst->hEdit)
            SendMessageW(inst->hEdit, EM_SETSEL, 0, -1);
        return;
    case IDM_DATETIME:
    {
        if (inst->hEdit && !inst->readOnly)
        {
            SYSTEMTIME st;
            GetLocalTime(&st);
            wchar_t t[64];
            wsprintfW(t, L"%d:%02d %s %d/%d/%d", (st.wHour % 12) ? (st.wHour % 12) : 12, st.wMinute,
                      st.wHour < 12 ? L"AM" : L"PM", st.wMonth, st.wDay, st.wYear);
            SendMessageW(inst->hEdit, EM_REPLACESEL, TRUE, (LPARAM)t);
        }
        return;
    }
    case IDM_FIND:
        ShowSearch(inst, true, false);
        return;
    case IDM_REPLACE:
        ShowSearch(inst, true, true);
        return;
    case IDM_FINDNEXT:
        FindNext(inst, false);
        return;
    case IDM_WRAP:
        inst->wordWrap = !inst->wordWrap;
        SyncToActive(inst);
        if (!inst->hostManaged)
            RegWriteStr(L"WordWrap", inst->wordWrap ? L"1" : L"0");
        ApplyWordWrap(inst);
        if (inst->hTbBtns[9])
            InvalidateRect(inst->hTbBtns[9], nullptr, TRUE);
        return;
    case IDM_ZOOM_IN:
        if (inst->zoom < 500)
        {
            inst->zoom += 10;
            SyncToActive(inst);
            ApplyZoom(inst);
            if (!inst->hostManaged)
                RegWriteStr(L"Zoom", std::to_wstring(inst->zoom));
            if (inst->hSelf)
                InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
            FireNotify(inst, KP_NOTIFY_ZOOM_CHANGED, inst->activeDoc);
        }
        return;
    case IDM_ZOOM_OUT:
        if (inst->zoom > 30)
        {
            inst->zoom -= 10;
            SyncToActive(inst);
            ApplyZoom(inst);
            if (!inst->hostManaged)
                RegWriteStr(L"Zoom", std::to_wstring(inst->zoom));
            if (inst->hSelf)
                InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
            FireNotify(inst, KP_NOTIFY_ZOOM_CHANGED, inst->activeDoc);
        }
        return;
    case IDM_ZOOM_RESET:
        inst->zoom = 100;
        SyncToActive(inst);
        ApplyZoom(inst);
        if (!inst->hostManaged)
            RegWriteStr(L"Zoom", L"100");
        if (inst->hSelf)
            InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
        FireNotify(inst, KP_NOTIFY_ZOOM_CHANGED, inst->activeDoc);
        return;
    case IDM_STATUS:
        inst->showStatus = !inst->showStatus;
        if (!inst->hostManaged)
            RegWriteStr(L"ShowStatus", inst->showStatus ? L"1" : L"0");
        UpdateLayout(inst, hWnd);
        InvalidateRect(hWnd, nullptr, TRUE);
        return;
    case IDM_TOOLBAR:
        if (inst->hToolbarHost)
        {
            inst->tbVisible = !inst->tbVisible;
            ShowWindow(inst->hToolbarHost, inst->tbVisible ? SW_SHOW : SW_HIDE);
            UpdateLayout(inst, hWnd);
            InvalidateRect(hWnd, nullptr, TRUE);
        }
        return;
    case IDM_FONT:
    {
        CHOOSEFONTW cf{};
        cf.lStructSize = sizeof(cf);
        cf.hwndOwner = inst->isChild ? inst->hParent : hWnd;
        cf.lpLogFont = &inst->logFont;
        cf.Flags = CF_INITTOLOGFONTSTRUCT | CF_SCREENFONTS | CF_NOVERTFONTS;
        if (ChooseFontW(&cf))
        {
            ApplyEditorFont(inst);
            if (!inst->hostManaged)
            {
                RegWriteStr(L"FontFace", inst->logFont.lfFaceName);
                RegWriteStr(L"FontSize", std::to_wstring(inst->logFont.lfHeight));
            }
        }
        return;
    }
    case IDM_THEME_SYSTEM:
        SetThemeMode(hWnd, KP_THEME_SYSTEM);
        return;
    case IDM_THEME_LIGHT:
        SetThemeMode(hWnd, KP_THEME_LIGHT);
        return;
    case IDM_THEME_DARK:
        SetThemeMode(hWnd, KP_THEME_DARK);
        return;
    case IDM_SAVE_ALL:
        DoSaveAll(inst);
        return;
    case IDM_DOC_INFO:
        DoDocumentInfo(inst);
        return;
    case IDM_SIGN_OUT:
        // Save prompts first; then a fresh process starts at the sign-in dialog.
        if (!inst->hostManaged && QueryCloseKOPACpadPanel(hWnd))
        {
            LaunchWindow(inst, L"");
            SendMessageW(hWnd, WM_CLOSE, 0, 0);
        }
        return;
    case IDM_CLOSE_TAB:
        if (inst->activeDoc >= 0)
            CloseDoc(inst, inst->activeDoc);
        return;
    case IDM_CLOSE_WINDOW:
        SendMessageW(hWnd, WM_CLOSE, 0, 0);
        return;
    case IDM_SPELLCHECK:
        SetSpellCheck(hWnd, !inst->spellCheck);
        return;
    case IDM_AUTOCORRECT:
        SetAutoCorrect(hWnd, !inst->autoCorrect);
        return;
    case IDM_OPEN_IN_TAB:
    case IDM_OPEN_IN_WINDOW:
        inst->openInNewWindow = (cmd == IDM_OPEN_IN_WINDOW);
        if (!inst->hostManaged)
            RegWriteStr(L"OpenFilesIn", inst->openInNewWindow ? L"window" : L"tab");
        return;
    case IDM_ABOUT:
        DoAbout(inst, hWnd);
        return;
    default:
        if (cmd >= IDM_ACCENT_FIRST && cmd < IDM_ACCENT_FIRST + kAccentCount)
            SetAccentColor(hWnd, cmd - IDM_ACCENT_FIRST);
        else if (cmd == IDM_ENC_OPEN_AUTO ||
                 (cmd >= IDM_ENC_FIRST && cmd < IDM_ENC_FIRST + IDM_ENC_PURPOSES * IDM_ENC_SPAN))
            ApplyEncodingCommand(inst, cmd);
        return;
    }
}

/// Builds one page of the main menu. The pages mirror Notepad's File, Edit,
/// View and Settings, so every page stays short enough to fit on screen.
static std::vector<MenuItem> BuildMenuPage(KOPACpadInstance *inst, int page)
{
    std::vector<MenuItem> items;
    auto add = [&](int id, const wchar_t *label, const wchar_t *sc, bool checked = false,
                   bool disabled = false) -> MenuItem &
    {
        MenuItem it;
        it.id = id;
        it.label = label;
        it.shortcut = sc;
        it.checked = checked;
        it.disabled = disabled;
        items.push_back(it);
        return items.back();
    };
    auto sep = [&]()
    {
        MenuItem it;
        it.separator = true;
        items.push_back(it);
    };
    auto heading = [&](const wchar_t *label)
    {
        MenuItem it;
        it.heading = true;
        it.label = label;
        items.push_back(it);
    };
    auto pageLink = [&](int id, const wchar_t *label) { add(id, label, L"").submenu = true; };
    const bool ownsWindow = !inst->hostManaged || !inst->isChild;

    switch (page)
    {
    case IDM_PAGE_FILE:
        add(IDM_NEW, L"New tab", L"Ctrl+T");
        add(IDM_NEW_WINDOW, L"New window", L"Ctrl+N");
        add(IDM_OPEN, L"Open...", L"Ctrl+O");
        add(IDM_SAVE, L"Save", L"Ctrl+S");
        add(IDM_SAVEAS, L"Save as...", L"Ctrl+Shift+S");
        add(IDM_SAVE_ALL, L"Save all", L"Ctrl+Alt+S");
        sep();
        {
            MenuItem &encoding = add(EncodingPageId(IDM_ENC_PURPOSE_DOC, kEncRootPage), L"", L"",
                                     false, Active(inst) == nullptr);
            encoding.label = EncodingRowLabel(inst, L"Encoding: ", IDM_ENC_PURPOSE_DOC);
            encoding.submenu = true;
            const Document *doc = Active(inst);
            add(EncodingPageId(IDM_ENC_PURPOSE_REOPEN, kEncRootPage), L"Reopen with encoding", L"",
                false, !doc || doc->filePath.empty())
                .submenu = true;
        }
        sep();
        add(IDM_PAGE_SETUP, L"Page setup...", L"");
        add(IDM_PRINT, L"Print...", L"Ctrl+P");
        sep();
        add(IDM_DOC_INFO, L"Document info...", L"");
        sep();
        add(IDM_CLOSE_TAB, L"Close tab", L"Ctrl+W");
        if (ownsWindow)
        {
            add(IDM_CLOSE_WINDOW, L"Close window", L"Ctrl+Shift+W");
            add(IDM_EXIT, L"Exit", L"Alt+F4");
        }
        break;
    case IDM_PAGE_EDIT:
        add(IDM_UNDO, L"Undo", L"Ctrl+Z", false, inst->readOnly);
        add(IDM_REDO, L"Redo", L"Ctrl+Y", false, inst->readOnly);
        sep();
        add(IDM_CUT, L"Cut", L"Ctrl+X", false, inst->readOnly);
        add(IDM_COPY, L"Copy", L"Ctrl+C");
        add(IDM_PASTE, L"Paste", L"Ctrl+V", false, inst->readOnly);
        add(IDM_DELETE, L"Delete", L"Del", false, inst->readOnly);
        sep();
        add(IDM_FIND, L"Find...", L"Ctrl+F");
        add(IDM_FINDNEXT, L"Find next", L"F3");
        add(IDM_FIND_PREV, L"Find previous", L"Shift+F3");
        add(IDM_REPLACE, L"Replace...", L"Ctrl+H");
        add(IDM_GOTO, L"Go to...", L"Ctrl+G");
        sep();
        add(IDM_SELECTALL, L"Select all", L"Ctrl+A");
        add(IDM_DATETIME, L"Time/Date", L"F5", false, inst->readOnly);
        sep();
        add(IDM_FONT, L"Font...", L"");
        break;
    case IDM_PAGE_VIEW:
        add(IDM_ZOOM_IN, L"Zoom in", L"Ctrl+Plus");
        add(IDM_ZOOM_OUT, L"Zoom out", L"Ctrl+Minus");
        add(IDM_ZOOM_RESET, L"Restore default zoom", L"Ctrl+0");
        sep();
        add(IDM_STATUS, L"Status bar", L"", inst->showStatus);
        add(IDM_WRAP, L"Word wrap", L"", inst->wordWrap);
        add(IDM_TOOLBAR, L"Toolbar", L"", inst->tbVisible);
        break;
    case IDM_PAGE_SETTINGS:
    {
        const bool builtIn = !inst->customTheme;
        heading(L"App theme");
        add(IDM_THEME_LIGHT, L"Light", L"", builtIn && inst->themeMode == ThemeMode::Light);
        add(IDM_THEME_DARK, L"Dark", L"", builtIn && inst->themeMode == ThemeMode::Dark);
        add(IDM_THEME_SYSTEM, L"Use system setting", L"",
            builtIn && inst->themeMode == ThemeMode::System);
        std::wstring colour = L"Colour: ";
        colour += AccentName(inst->accent);
        MenuItem &accent = add(IDM_PAGE_COLOURS, L"", L"");
        accent.label = colour;
        accent.submenu = true;
        accent.hasSwatch = true;
        accent.swatch = AccentSwatch(inst->accent, inst->darkMode);
        heading(L"Encoding");
        {
            MenuItem &open = add(EncodingPageId(IDM_ENC_PURPOSE_OPEN, kEncRootPage), L"", L"");
            open.label = EncodingRowLabel(inst, L"Open files as: ", IDM_ENC_PURPOSE_OPEN);
            open.submenu = true;
            MenuItem &fresh = add(EncodingPageId(IDM_ENC_PURPOSE_NEW, kEncRootPage), L"", L"");
            fresh.label = EncodingRowLabel(inst, L"Save new files as: ", IDM_ENC_PURPOSE_NEW);
            fresh.submenu = true;
        }
        heading(L"Text formatting");
        add(IDM_FONT, L"Font...", L"");
        add(IDM_WRAP, L"Word wrap", L"", inst->wordWrap);
        heading(L"Spelling");
        add(IDM_SPELLCHECK, L"Spell check", L"", inst->spellCheck);
        add(IDM_AUTOCORRECT, L"Autocorrect", L"", inst->autoCorrect);
        if (!inst->hostManaged)
        {
            heading(L"Opening files");
            add(IDM_OPEN_IN_TAB, L"Open in a new tab", L"", !inst->openInNewWindow);
            add(IDM_OPEN_IN_WINDOW, L"Open in a new window", L"", inst->openInNewWindow);
        }
        break;
    }
    case IDM_PAGE_COLOURS:
        heading(L"Colour");
        for (int i = 0; i < kAccentCount; ++i)
        {
            MenuItem &it = add(IDM_ACCENT_FIRST + i, AccentName(i), L"", i == inst->accent);
            it.hasSwatch = true;
            it.swatch = AccentSwatch(i, inst->darkMode);
        }
        break;
    default:
        if (IsEncodingPage(page))
            return BuildEncodingPage(inst, page);
        pageLink(IDM_PAGE_FILE, L"File");
        pageLink(IDM_PAGE_EDIT, L"Edit");
        pageLink(IDM_PAGE_VIEW, L"View");
        sep();
        pageLink(IDM_PAGE_SETTINGS, L"Settings");
        sep();
        add(IDM_HELP, L"Help", L"F1");
        add(IDM_ABOUT, L"About KOPACpad", L"");
        if (ownsWindow)
        {
            sep();
            if (!g_currentUser.empty() && !inst->hostManaged)
            {
                std::wstring who = g_currentUser;
                if (!g_currentDisplayName.empty() && g_currentDisplayName != g_currentUser)
                    who = g_currentDisplayName + L" (" + g_currentUser + L")";
                heading((L"Signed in as " + who).c_str());
                add(IDM_SIGN_OUT, L"Sign out", L"");
            }
            add(IDM_EXIT, L"Exit", L"Alt+F4");
        }
        break;
    }
    return items;
}

void ShowMainMenu(KOPACpadInstance *inst, HWND hWnd)
{
    RECT br{};
    if (inst->hTbBtns[0])
        GetWindowRect(inst->hTbBtns[0], &br);
    else
        GetWindowRect(hWnd, &br);
    // A page item swaps the menu to that page in place; any other item runs its
    // command. Escape or a click outside closes the menu.
    const int chosen = RunThemedMenu(inst, hWnd, br.left, br.bottom + Dpi(inst, 6),
                                     BuildMenuPage(inst, 0), BuildMenuPage);
    if (chosen)
        DispatchCommand(inst, hWnd, chosen);
}

// ========================================================================
//  Editor subclass
// ========================================================================

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR refData)
{
    KOPACpadInstance *inst = reinterpret_cast<KOPACpadInstance *>(refData);
    if (!inst)
        inst = GetInstance(GetParent(h));
    switch (m)
    {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (w == VK_ESCAPE && inst && inst->searchOpen)
        {
            ShowSearch(inst, false, false);
            return 0;
        }
        if (inst && inst->hSelf && HandleShortcut(inst, inst->hSelf, w))
        {
            inst->swallowChar = true;
            return 0;
        }
        break;
    case WM_CHAR:
    case WM_SYSCHAR:
        if (inst && inst->swallowChar)
        {
            inst->swallowChar = false;
            return 0;
        }
        if (w == VK_TAB)
        {
            SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"    ");
            return 0;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        if (inst && inst->hSelf)
            InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
        if (inst)
            FireNotify(inst, KP_NOTIFY_FOCUS_CHANGED, inst->activeDoc);
        break;
    }
    if (inst && (m == WM_KEYUP || m == WM_SYSKEYUP))
        inst->swallowChar = false;
    LRESULT r = DefSubclassProc(h, m, w, l);
    if (inst && inst->hSelf && (m == WM_KEYUP || m == WM_LBUTTONUP || m == WM_CHAR))
        InvalidateRect(inst->hSelf, &inst->statusRect, FALSE);
    return r;
}

// ========================================================================
//  Paint helpers
// ========================================================================

static void PaintSearchBar(KOPACpadInstance *inst, HDC hdc, const RECT &rc)
{
    FillSolid(hdc, rc, inst->theme.BgPanel);
    RECT line = {rc.left, rc.bottom - 1, rc.right, rc.bottom};
    FillSolid(hdc, line, inst->theme.BorderSoft);
    RECT card = rc;
    card.left += Dpi(inst, 6);
    card.right -= Dpi(inst, 6);
    card.top += Dpi(inst, 6);
    card.bottom -= Dpi(inst, 6);
    StrokeRoundRect(hdc, card, Dpi(inst, 8), inst->theme.BorderSoft);
}

static void PaintStatusBar(KOPACpadInstance *inst, HDC hdc, const RECT &rc)
{
    FillSolid(hdc, rc, inst->theme.BgPanel);
    RECT sep = {rc.left, rc.top, rc.right, rc.top + 1};
    FillSolid(hdc, sep, inst->theme.BorderSoft);
    if (!inst->hEdit)
        return;
    // Notepad's status bar: caret position, zoom, line ending, encoding.
    Document *doc = Active(inst);
    const TextEncoding encoding = doc ? doc->encoding : inst->newEncoding;
    const LineEnding eol = doc ? doc->eol : LineEnding::Crlf;
    wchar_t buf[256];
    HFONT of = (HFONT)SelectObject(hdc, inst->fontSmall);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, inst->theme.TextMid);

    int right = rc.right - Dpi(inst, 14);
    RECT rEncoding = {right - Dpi(inst, 130), rc.top, right, rc.bottom};
    DrawTextW(hdc, EncodingShortName(encoding).c_str(), -1, &rEncoding,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    right -= Dpi(inst, 140);
    RECT rEol = {right - Dpi(inst, 120), rc.top, right, rc.bottom};
    DrawTextW(hdc, LineEndingName(eol), -1, &rEol, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    right -= Dpi(inst, 128);
    wsprintfW(buf, L"%d%%", inst->zoom);
    RECT rZoom = {right - Dpi(inst, 56), rc.top, right, rc.bottom};
    DrawTextW(hdc, buf, -1, &rZoom, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    wsprintfW(buf, L"Ln %d, Col %d", GetCaretLine(inst), GetCaretCol(inst));
    RECT rCaret = {rc.left + Dpi(inst, 14), rc.top, rc.left + Dpi(inst, 134), rc.bottom};
    DrawTextW(hdc, buf, -1, &rCaret, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Who created the document, from its authorship stamp.
    if (doc)
    {
        const std::wstring by = doc->createdBy.empty() ? std::wstring(L"Creator unknown")
                                                       : L"Created by " + doc->createdBy;
        RECT rBy = {rc.left + Dpi(inst, 140), rc.top, right - Dpi(inst, 64), rc.bottom};
        DrawTextW(hdc, by.c_str(), -1, &rBy, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SelectObject(hdc, of);
}

// ========================================================================
//  Keyboard shortcuts
// ========================================================================

static bool KeyDown(int vk)
{
    return (GetKeyState(vk) & 0x8000) != 0;
}

/// Runs the panel shortcut for `key` with the current modifier state. Called
/// from the panel and from every editor, because the editor holds the focus
/// while the user types and would otherwise swallow Ctrl+O, Ctrl+S, F3 and the
/// rest. Clipboard, undo and select-all keys are left to Rich Edit.
static bool HandleShortcut(KOPACpadInstance *inst, HWND hWnd, WPARAM key)
{
    const bool ctrl = KeyDown(VK_CONTROL);
    const bool shift = KeyDown(VK_SHIFT);
    // AltGr arrives as Ctrl+Alt; leave it to text entry so characters such
    // as AltGr+S still type on keyboards that use it.
    const bool altGr = KeyDown(VK_RMENU);
    const bool alt = KeyDown(VK_MENU) && !altGr;
    int cmd = 0;
    if (ctrl && !alt && !altGr)
    {
        switch (key)
        {
        case 'N':
            cmd = IDM_NEW_WINDOW;
            break;
        case 'T':
            cmd = IDM_NEW;
            break;
        case 'P':
            cmd = IDM_PRINT;
            break;
        case 'G':
            cmd = IDM_GOTO;
            break;
        case 'W':
            cmd = shift ? IDM_CLOSE_WINDOW : IDM_CLOSE_TAB;
            break;
        case 'O':
            cmd = IDM_OPEN;
            break;
        case 'S':
            cmd = shift ? IDM_SAVEAS : IDM_SAVE;
            break;
        case 'F':
            cmd = IDM_FIND;
            break;
        case 'H':
            cmd = IDM_REPLACE;
            break;
        case VK_OEM_PLUS:
        case VK_ADD:
            cmd = IDM_ZOOM_IN;
            break;
        case VK_OEM_MINUS:
        case VK_SUBTRACT:
            cmd = IDM_ZOOM_OUT;
            break;
        case '0':
        case VK_NUMPAD0:
            cmd = IDM_ZOOM_RESET;
            break;
        case VK_TAB:
            if (inst->docs.size() > 1)
            {
                const int count = (int)inst->docs.size();
                const int step = shift ? count - 1 : 1;
                SetActiveDoc(inst, (inst->activeDoc + step) % count);
            }
            return true;
        default:
            return false;
        }
    }
    else if (ctrl && alt && !shift && key == 'S')
    {
        cmd = IDM_SAVE_ALL;
    }
    else if (!ctrl && !alt && !altGr)
    {
        switch (key)
        {
        case VK_F1:
            cmd = IDM_HELP;
            break;
        case VK_F2:
            if (inst->activeDoc >= 0)
                BeginRenameTab(inst, inst->activeDoc);
            return true;
        case VK_F3:
            cmd = shift ? IDM_FIND_PREV : IDM_FINDNEXT;
            break;
        case VK_F5:
            cmd = IDM_DATETIME;
            break;
        default:
            return false;
        }
    }
    if (!cmd)
        return false;
    // Ctrl+W keeps its historic suppression id, IDM_EXIT, for existing hosts.
    if (inst->suppressedCmds.count(cmd) ||
        (cmd == IDM_CLOSE_TAB && inst->suppressedCmds.count(IDM_EXIT)))
        return false;
    DispatchCommand(inst, hWnd, cmd);
    return true;
}

// ========================================================================
//  WndProc (instance-aware)
// ========================================================================

static bool MouseOverTabBar(KOPACpadInstance *inst, LPARAM lParam)
{
    int y = GET_Y_LPARAM(lParam);
    return (y >= inst->tabBarRect.top && y < inst->tabBarRect.bottom);
}

LRESULT CALLBACK PanelWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    KOPACpadInstance *inst = GetInstance(hWnd);
    switch (msg)
    {
    case WM_CREATE:
        return 0;

    case WM_DROPFILES:
    {
        if (!inst)
            return 0;
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i)
        {
            wchar_t path[MAX_PATH] = L"";
            if (!DragQueryFileW(drop, i, path, MAX_PATH))
                continue;
            std::wstring text;
            TextEncoding encoding;
            LineEnding eol = LineEnding::Crlf;
            if (!ReadDocumentFile(inst, path, text, encoding, eol))
                continue;
            Document *doc = CreateDoc(inst, text, path);
            doc->encoding = encoding;
            doc->eol = eol;
        }
        DragFinish(drop);
        if (count)
        {
            SetActiveDoc(inst, (int)inst->docs.size() - 1);
            UpdateLayout(inst, hWnd);
            InvalidateRect(hWnd, nullptr, TRUE);
        }
        return 0;
    }

    case WM_SETTINGCHANGE:
        if (inst && inst->themeMode == ThemeMode::System && !inst->customTheme && lParam &&
            wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0)
        {
            ApplyThemeMode(inst, ThemeMode::System);
            RefreshTheme(inst);
        }
        return 0;

    case WM_SIZE:
        if (inst)
        {
            UpdateLayout(inst, hWnd);
            InvalidateRect(hWnd, nullptr, TRUE);
        }
        return 0;

    case WM_GETMINMAXINFO:
        if (inst && inst->isChild)
            return 0;
        if (inst)
        {
            MINMAXINFO *p = (MINMAXINFO *)lParam;
            p->ptMinTrackSize.x = Dpi(inst, 560);
            p->ptMinTrackSize.y = Dpi(inst, 360);
        }
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);
        if (!inst)
        {
            EndPaint(hWnd, &ps);
            return 0;
        }
        // Only the invalid region is rebuilt: the status bar repaints on every
        // keystroke, and a full-client bitmap per keystroke is wasted work.
        MemoryCanvas canvas(hdc, ps.rcPaint);
        HDC mem = canvas.Dc();
        FillSolid(mem, rc, inst->theme.BgApp);
        if (inst->searchOpen)
            PaintSearchBar(inst, mem, inst->searchRect);
        PaintTabs(inst, mem);
        if (inst->showStatus)
            PaintStatusBar(inst, mem, inst->statusRect);
        canvas.Present();
        canvas.Reset();
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_DRAWITEM:
    {
        if (inst)
        {
            DrawButton(inst, (const DRAWITEMSTRUCT *)lParam);
            return TRUE;
        }
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        if (!inst)
            return 0;
        if (!inst->trackingMouse)
        {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hWnd;
            TrackMouseEvent(&tme);
            inst->trackingMouse = true;
        }
        if (MouseOverTabBar(inst, lParam))
        {
            bool onClose = false;
            int idx = HitTestTab(inst, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), onClose);
            int newClose = onClose ? idx : -1;
            if (idx != inst->tabHot || newClose != inst->tabCloseHot)
            {
                inst->tabHot = idx;
                inst->tabCloseHot = newClose;
                InvalidateRect(hWnd, &inst->tabBarRect, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, onClose ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        if (inst->tabHot != -1 || inst->tabCloseHot != -1)
        {
            inst->tabHot = -1;
            inst->tabCloseHot = -1;
            InvalidateRect(hWnd, &inst->tabBarRect, FALSE);
        }
        UpdateHotButton(inst, hWnd, lParam);
        return 0;
    }

    case WM_MOUSELEAVE:
        if (inst)
        {
            inst->trackingMouse = false;
            if (inst->tabHot != -1 || inst->tabCloseHot != -1)
            {
                inst->tabHot = -1;
                inst->tabCloseHot = -1;
                InvalidateRect(hWnd, &inst->tabBarRect, FALSE);
            }
        }
        return 0;

    case WM_LBUTTONDOWN:
    {
        if (!inst)
            return 0;
        if (MouseOverTabBar(inst, lParam))
        {
            if (inst->hRenameEdit)
            {
                POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                RECT r;
                GetWindowRect(inst->hRenameEdit, &r);
                POINT tl = {r.left, r.top};
                ScreenToClient(hWnd, &tl);
                RECT er = {tl.x, tl.y, tl.x + (r.right - r.left), tl.y + (r.bottom - r.top)};
                if (!PtInRect(&er, pt))
                    CommitRename(inst, true);
            }
            bool onClose = false;
            int idx = HitTestTab(inst, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), onClose);
            if (idx == -2)
                DoNewTab(inst);
            else if (idx >= 0)
            {
                if (onClose)
                    CloseDoc(inst, idx);
                else
                    SetActiveDoc(inst, idx);
            }
            return 0;
        }
        break;
    }

    case WM_MBUTTONDOWN:
        if (inst && MouseOverTabBar(inst, lParam))
        {
            if (inst->hRenameEdit)
                CommitRename(inst, true);
            bool onClose = false;
            int idx = HitTestTab(inst, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), onClose);
            if (idx >= 0)
                CloseDoc(inst, idx);
            return 0;
        }
        break;

    case WM_RBUTTONUP:
        if (inst && MouseOverTabBar(inst, lParam))
        {
            if (inst->hRenameEdit)
                CommitRename(inst, true);
            bool onClose = false;
            int idx = HitTestTab(inst, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), onClose);
            POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClientToScreen(hWnd, &pt);
            ShowTabMenu(inst, idx, pt.x, pt.y);
            return 0;
        }
        break;

    case WM_LBUTTONDBLCLK:
        if (inst && MouseOverTabBar(inst, lParam))
        {
            bool onClose = false;
            int idx = HitTestTab(inst, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), onClose);
            if (idx < 0)
                DoNewTab(inst);
            return 0;
        }
        break;

    case WM_RENAME_COMMIT:
        if (inst)
            CommitRename(inst, wParam != 0);
        return 0;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    {
        if (!inst)
            return DefWindowProcW(hWnd, msg, wParam, lParam);
        HDC hdc = (HDC)wParam;
        HWND child = (HWND)lParam;
        if (child == inst->hSearchFind || child == inst->hSearchRepl || child == inst->hRenameEdit)
        {
            SetTextColor(hdc, inst->theme.TextHi);
            SetBkColor(hdc, inst->theme.BgCard);
            // Created once per palette; RefreshTheme deletes it on a theme change.
            // Recreating it on every WM_CTLCOLOREDIT churned GDI on each caret blink.
            if (!inst->brSearchBg)
                inst->brSearchBg = CreateSolidBrush(inst->theme.BgCard);
            return (LRESULT)inst->brSearchBg;
        }
        SetTextColor(hdc, inst->theme.TextMid);
        SetBkColor(hdc, inst->theme.BgApp);
        if (!inst->brAppBg)
            inst->brAppBg = CreateSolidBrush(inst->theme.BgApp);
        return (LRESULT)inst->brAppBg;
    }

    case WM_COMMAND:
    {
        if (!inst)
            return 0;
        int id = LOWORD(wParam), code = HIWORD(wParam);
        // Rich Edit reports EN_CHANGE through WM_COMMAND, not WM_NOTIFY.
        if (code == EN_CHANGE && lParam && (HWND)lParam == inst->hEdit)
        {
            OnEditorChanged(inst);
            return 0;
        }
        switch (id)
        {
        case IDC_TB_MENU:
            ShowMainMenu(inst, hWnd);
            return 0;
        case IDC_TB_NEW:
            DoNewTab(inst);
            return 0;
        case IDC_TB_OPEN:
            DoOpen(inst);
            return 0;
        case IDC_TB_SAVE:
            DoSave(inst, false);
            return 0;
        case IDC_TB_UNDO:
            if (inst->hEdit && !inst->readOnly)
                SendMessageW(inst->hEdit, EM_UNDO, 0, 0);
            return 0;
        case IDC_TB_REDO:
            if (inst->hEdit && !inst->readOnly)
                SendMessageW(inst->hEdit, EM_REDO, 0, 0);
            return 0;
        case IDC_TB_FIND:
            ShowSearch(inst, !inst->searchOpen, false);
            return 0;
        case IDC_TB_ZOOM_IN:
            DispatchCommand(inst, hWnd, IDM_ZOOM_IN);
            return 0;
        case IDC_TB_ZOOM_OUT:
            DispatchCommand(inst, hWnd, IDM_ZOOM_OUT);
            return 0;
        case IDC_TB_WRAP:
            DispatchCommand(inst, hWnd, IDM_WRAP);
            return 0;
        case IDC_SEARCH_NEXT:
            FindNext(inst, false);
            return 0;
        case IDC_SEARCH_PREV:
            FindNext(inst, true);
            return 0;
        case IDC_SEARCH_CLOSE:
            ShowSearch(inst, false, false);
            return 0;
        case IDC_SEARCH_CASE:
            inst->searchCase = !inst->searchCase;
            if (inst->hSearchCase)
                InvalidateRect(inst->hSearchCase, nullptr, TRUE);
            return 0;
        case IDC_SEARCH_REPL_ONE:
            ReplaceOne(inst);
            return 0;
        case IDC_SEARCH_REPL_ALL:
        {
            int n = ReplaceAll(inst);
            if (n == 0)
                MessageBeep(MB_OK);
            return 0;
        }
        case IDC_SEARCH_FIND:
            (void)code;
            return 0;
        }
        return 0;
    }

    case WM_NOTIFY:
    {
        if (!inst)
            return 0;
        NMHDR *p = (NMHDR *)lParam;
        if (p->hwndFrom == inst->hEdit && p->code == EN_CHANGE)
            OnEditorChanged(inst);
        return 0;
    }

    case WM_SETFOCUS:
        if (inst && inst->hEdit)
            SetFocus(inst->hEdit);
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (inst && HandleShortcut(inst, hWnd, wParam))
            return 0;
        break;

    case WM_CLOSE:
        if (!inst)
            return 0;
        if (inst->isChild)
        {
            FireNotify(inst, KP_NOTIFY_TAB_CLOSED, -1);
            FireNotify(inst, KP_NOTIFY_CLOSE_REQUESTED, -1);
            return 0;
        }
        if (!CloseAllDocs(inst))
            return 0;
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
    {
        if (inst)
        {
            if (!inst->hostManaged)
            {
                SyncToActive(inst);
                RegWriteStr(L"ShowStatus", inst->showStatus ? L"1" : L"0");
                RegWriteStr(L"Zoom", std::to_wstring(inst->zoom));
                RegWriteStr(L"WordWrap", inst->wordWrap ? L"1" : L"0");
                RegWriteStr(L"FontFace", inst->logFont.lfFaceName);
                RegWriteStr(L"FontSize", std::to_wstring(inst->logFont.lfHeight));
                RegWriteStr(L"ToolbarDock", std::to_wstring((int)inst->tbDock));
                RegWriteStr(L"ToolbarSize", std::to_wstring((int)inst->tbSize));
            }
            for (Document *d : inst->docs)
            {
                if (d->hEdit)
                    DestroyWindow(d->hEdit);
                delete d;
            }
            inst->docs.clear();
            if (inst->font)
                DeleteObject(inst->font);
            if (inst->fontBold)
                DeleteObject(inst->fontBold);
            if (inst->fontSmall)
                DeleteObject(inst->fontSmall);
            if (inst->brSearchBg)
                DeleteObject(inst->brSearchBg);
            if (inst->brAppBg)
                DeleteObject(inst->brAppBg);
            if (inst->iconFont)
                DeleteObject(inst->iconFont);
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
            delete inst;
        }
        if (!GetInstance(hWnd) && !FindWindowW(PANEL_CLASS, nullptr))
            PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ========================================================================
//  DLL initialization + class registration
// ========================================================================

static void RegisterClasses()
{
    if (g_classesRegistered)
        return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = PanelWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = PANEL_CLASS;
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.style = CS_DBLCLKS;
    RegisterClassW(&wc);
    WNDCLASSW tbc{};
    tbc.lpfnWndProc = ToolbarHostProc;
    tbc.hInstance = g_hInst;
    tbc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    tbc.hbrBackground = nullptr;
    tbc.lpszClassName = TOOLBAR_CLASS;
    RegisterClassW(&tbc);
    EnsureMenuClass();
    g_classesRegistered = true;
}

KP_API BOOL InitializeKOPACpadPanel(HINSTANCE hInstance)
{
    if (!g_hInst)
        g_hInst = hInstance ? hInstance : GetModuleHandleW(nullptr);
    if (!g_hInst)
        return FALSE;

    if (!g_msftedit)
        g_msftedit = LoadLibraryW(L"msftedit.dll");
    if (!g_msftedit)
        return FALSE;

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    RegisterClasses();
    return g_classesRegistered ? TRUE : FALSE;
}

static void CreateInstanceFonts(KOPACpadInstance *inst)
{
    auto mk = [&](int pt, int weight, const wchar_t *face) -> HFONT
    {
        return CreateFontW(-MulDiv(pt, inst->dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, face);
    };
    inst->font = mk(10, FW_NORMAL, L"Segoe UI");
    inst->fontBold = mk(10, FW_SEMIBOLD, L"Segoe UI");
    inst->fontSmall = mk(9, FW_NORMAL, L"Segoe UI");
}

static void LoadAppSettings(KOPACpadInstance *inst)
{
    inst->showStatus = RegReadStr(L"ShowStatus", L"1") == L"1";
    inst->zoom = RegReadInt(L"Zoom", 100);
    if (inst->zoom < 30)
        inst->zoom = 30;
    if (inst->zoom > 500)
        inst->zoom = 500;
    inst->wordWrap = RegReadStr(L"WordWrap", L"1") == L"1";
    int d = RegReadInt(L"ToolbarDock", (int)TBDOCK_TOP);
    if (d < TBDOCK_TOP || d > TBDOCK_FLOAT)
        d = TBDOCK_TOP;
    inst->tbDock = (ToolbarDock)d;
    int s = RegReadInt(L"ToolbarSize", (int)TBSIZE_MEDIUM);
    if (s < TBSIZE_SMALL || s > TBSIZE_LARGE)
        s = TBSIZE_MEDIUM;
    inst->tbSize = (ToolbarSize)s;
    ZeroMemory(&inst->logFont, sizeof(inst->logFont));
    std::wstring face = RegReadStr(L"FontFace", L"Segoe UI");
    int size = RegReadInt(L"FontSize", -MulDiv(11, inst->dpi, 72));
    wcscpy_s(inst->logFont.lfFaceName, face.c_str());
    inst->logFont.lfHeight = size;
    inst->logFont.lfWeight = FW_NORMAL;
    inst->logFont.lfCharSet = DEFAULT_CHARSET;
    inst->logFont.lfQuality = CLEARTYPE_QUALITY;

    const int mode = RegReadInt(L"ThemeMode", KP_THEME_SYSTEM);
    inst->themeMode = (mode >= KP_THEME_SYSTEM && mode <= KP_THEME_DARK)
                          ? static_cast<ThemeMode>(mode)
                          : ThemeMode::System;
    const int accent = RegReadInt(L"Accent", kDefaultAccent);
    inst->accent = (accent >= 0 && accent < kAccentCount) ? accent : kDefaultAccent;
    inst->spellCheck = RegReadStr(L"SpellCheck", L"1") == L"1";
    inst->autoCorrect = RegReadStr(L"AutoCorrect", L"1") == L"1";
    inst->openInNewWindow = RegReadStr(L"OpenFilesIn", L"tab") == L"window";
    TextEncoding encoding;
    if (EncodingFromKey(RegReadStr(L"EncodingNew", L""), encoding))
        inst->newEncoding = encoding;
    const std::wstring open = RegReadStr(L"EncodingOpen", L"auto");
    inst->openAutoDetect = !EncodingFromKey(open, encoding);
    if (!inst->openAutoDetect)
        inst->openEncoding = encoding;
}

static void InitInstance(KOPACpadInstance *inst, HWND hWnd, HWND hParent, HINSTANCE hInst,
                         KPNOTIFYPROC notifyProc, void *userData, DWORD flags)
{
    inst->hSelf = hWnd;
    inst->hParent = hParent;
    inst->hInst = hInst;
    inst->instanceId = KOPACpadInstance::s_nextId++;
    inst->themeMode = ThemeMode::Dark;
    inst->darkMode = ResolveDarkMode(inst->themeMode);
    inst->theme = GetPalette(inst->darkMode);
    inst->notifyProc = notifyProc;
    inst->notifyUserData = userData;
    inst->isChild = (GetWindowLongPtrW(hWnd, GWL_STYLE) & WS_CHILD) != 0;
    inst->hostManaged = (flags & KP_PANEL_PERSIST_SETTINGS) == 0 &&
                        ((notifyProc != nullptr) || inst->isChild);
    inst->dpi = GetDeviceCaps(GetDC(hWnd), LOGPIXELSY);

    CreateInstanceFonts(inst);
    inst->iconFont = CreateFontW(-Dpi(inst, 18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
    HDC iconDc = GetDC(hWnd);
    WORD menuGlyphIndex = 0;
    HGDIOBJ previousIconFont =
        iconDc && inst->iconFont ? SelectObject(iconDc, inst->iconFont) : nullptr;
    DWORD glyphLookup =
        iconDc && inst->iconFont
            ? GetGlyphIndicesW(iconDc, L"\uE700", 1, &menuGlyphIndex, GGI_MARK_NONEXISTING_GLYPHS)
            : GDI_ERROR;
    if (iconDc && previousIconFont)
        SelectObject(iconDc, previousIconFont);
    if (iconDc)
        ReleaseDC(hWnd, iconDc);
    if (glyphLookup == GDI_ERROR || menuGlyphIndex == 0xFFFF)
    {
        if (inst->iconFont)
            DeleteObject(inst->iconFont);
        inst->iconFont = CreateFontW(-Dpi(inst, 18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe MDL2 Assets");
    }
    if (!inst->hostManaged)
    {
        LoadAppSettings(inst);
        inst->darkMode = ResolveDarkMode(inst->themeMode);
        inst->theme = GetPalette(inst->darkMode, inst->accent);
    }
    else
    {
        ZeroMemory(&inst->logFont, sizeof(inst->logFont));
        wcscpy_s(inst->logFont.lfFaceName, L"Segoe UI");
        inst->logFont.lfHeight = -MulDiv(11, inst->dpi, 72);
        inst->logFont.lfWeight = FW_NORMAL;
        inst->logFont.lfCharSet = DEFAULT_CHARSET;
        inst->logFont.lfQuality = CLEARTYPE_QUALITY;
    }

    SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)inst);
    DragAcceptFiles(hWnd, TRUE);

    CreateDoc(inst, L"", L"");
    SetActiveDoc(inst, 0);

    inst->hToolbarHost = CreateWindowW(TOOLBAR_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                       0, 0, 100, Dpi(inst, 46), hWnd, nullptr, hInst, nullptr);
    static const int tbIds[10] = {IDC_TB_MENU,    IDC_TB_NEW,  IDC_TB_OPEN, IDC_TB_SAVE,
                                  IDC_TB_UNDO,    IDC_TB_REDO, IDC_TB_FIND, IDC_TB_ZOOM_OUT,
                                  IDC_TB_ZOOM_IN, IDC_TB_WRAP};
    for (int i = 0; i < 10; ++i)
    {
        inst->hTbBtns[i] = MakeButton(inst, inst->hToolbarHost, tbIds[i]);
    }

    inst->hSearchFind = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 100, 28,
                                        hWnd, (HMENU)(INT_PTR)IDC_SEARCH_FIND, hInst, nullptr);
    inst->hSearchRepl = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 100, 28,
                                        hWnd, (HMENU)(INT_PTR)IDC_SEARCH_REPL, hInst, nullptr);
    SendMessageW(inst->hSearchFind, WM_SETFONT, (WPARAM)inst->font, TRUE);
    SendMessageW(inst->hSearchRepl, WM_SETFONT, (WPARAM)inst->font, TRUE);
    ApplyControlTheme(inst->hSearchFind, inst->darkMode);
    ApplyControlTheme(inst->hSearchRepl, inst->darkMode);
    inst->hSearchNext = MakeButton(inst, hWnd, IDC_SEARCH_NEXT);
    inst->hSearchPrev = MakeButton(inst, hWnd, IDC_SEARCH_PREV);
    inst->hSearchClose = MakeButton(inst, hWnd, IDC_SEARCH_CLOSE);
    inst->hSearchCase = MakeButton(inst, hWnd, IDC_SEARCH_CASE);
    inst->hSearchReplOne = MakeButton(inst, hWnd, IDC_SEARCH_REPL_ONE);
    inst->hSearchReplAll = MakeButton(inst, hWnd, IDC_SEARCH_REPL_ALL);
    HWND searchCtrls[8] = {inst->hSearchFind,    inst->hSearchRepl,   inst->hSearchNext,
                           inst->hSearchPrev,    inst->hSearchClose,  inst->hSearchCase,
                           inst->hSearchReplOne, inst->hSearchReplAll};
    for (HWND h : searchCtrls)
        if (h)
            ShowWindow(h, SW_HIDE);

    if (inst->tbDock != TBDOCK_TOP)
    {
        ToolbarDock want = inst->tbDock;
        inst->tbDock = TBDOCK_TOP;
        SetToolbarDock(inst, want);
    }

    UpdateLayout(inst, hWnd);
}

// ========================================================================
//  DLL entry point
// ========================================================================

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        InitializeKOPACpadPanel((HINSTANCE)hModule);
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        if (g_msftedit)
        {
            FreeLibrary(g_msftedit);
            g_msftedit = nullptr;
        }
    }
    return TRUE;
}

// ========================================================================
//  Exported API: Creation / destruction
// ========================================================================

KP_API HWND CreateKOPACpadPanel(HWND hParent, const RECT *rc, int id, KPNOTIFYPROC notifyProc,
                                void *userData)
{
    return CreateKOPACpadPanelEx(hParent, rc, id, notifyProc, userData, 0);
}

KP_API HWND CreateKOPACpadPanelEx(HWND hParent, const RECT *rc, int id, KPNOTIFYPROC notifyProc,
                                  void *userData, DWORD flags)
{
    if (!hParent)
        return nullptr;
    RECT actualRc;
    if (!rc || (rc->right == 0 && rc->bottom == 0))
    {
        GetClientRect(hParent, &actualRc);
    }
    else
    {
        actualRc = *rc;
    }
    DWORD style = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_TABSTOP;
    HWND hWnd = CreateWindowExW(0, PANEL_CLASS, L"", style, actualRc.left, actualRc.top,
                                actualRc.right - actualRc.left, actualRc.bottom - actualRc.top,
                                hParent, (HMENU)(INT_PTR)id, g_hInst, nullptr);
    if (!hWnd)
        return nullptr;

    KOPACpadInstance *inst = new KOPACpadInstance();
    InitInstance(inst, hWnd, hParent, g_hInst, notifyProc, userData, flags);
    return hWnd;
}

KP_API int GetTabCreatorW(HWND hPanel, int index, wchar_t *buf, int bufLen)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || index < 0 || index >= (int)inst->docs.size())
        return 0;
    const std::wstring &creator = inst->docs[index]->createdBy;
    if (!buf || bufLen <= 0)
        return (int)creator.size();
    wcsncpy_s(buf, bufLen, creator.c_str(), _TRUNCATE);
    return (int)wcslen(buf);
}

KP_API BOOL QueryCloseKOPACpadPanel(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return TRUE;
    if (inst->hRenameEdit)
        CommitRename(inst, true);
    SyncToActive(inst);
    for (int i = 0; i < (int)inst->docs.size(); ++i)
    {
        if (!inst->docs[i]->modified)
            continue;
        SetActiveDoc(inst, i);
        if (!ConfirmSaveDoc(inst, inst->docs[i]))
            return FALSE;
        SyncToActive(inst);
    }
    // Every tab is saved or deliberately discarded; nothing may prompt again.
    for (Document *d : inst->docs)
        d->modified = false;
    inst->modified = false;
    return TRUE;
}

KP_API BOOL DestroyKOPACpadPanel(HWND hPanel)
{
    if (!hPanel || !IsWindow(hPanel))
        return FALSE;
    if (!GetInstance(hPanel))
        return FALSE;
    DestroyWindow(hPanel);
    return TRUE;
}

KP_API BOOL ResizeKOPACpadPanel(HWND hPanel, const RECT *rc)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    RECT actualRc;
    if (!rc || (rc->right == 0 && rc->bottom == 0))
    {
        GetClientRect(inst->hParent, &actualRc);
    }
    else
    {
        actualRc = *rc;
    }
    MoveWindow(hPanel, actualRc.left, actualRc.top, actualRc.right - actualRc.left,
               actualRc.bottom - actualRc.top, TRUE);
    return TRUE;
}

// ========================================================================
//  Exported API: Content I/O
// ========================================================================

KP_API int GetTextW(HWND hPanel, wchar_t *buf, int bufLen)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hEdit)
        return 0;
    std::wstring text = GetEditorText(inst);
    if (!buf)
        return (int)text.size();
    int copy = (int)text.size();
    if (copy >= bufLen)
        copy = bufLen - 1;
    wcsncpy_s(buf, bufLen, text.c_str(), copy);
    buf[copy] = 0;
    return copy;
}

KP_API BOOL SetTextW(HWND hPanel, const wchar_t *text)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hEdit)
        return FALSE;
    std::wstring normalized;
    if (text)
    {
        normalized.reserve(std::wcslen(text) + 16);
        for (const wchar_t *p = text; *p; ++p)
        {
            if (*p == L'\r')
                continue;
            if (*p == L'\n')
                normalized += L"\r\n";
            else
                normalized += *p;
        }
    }
    SETTEXTEX st{};
    st.flags = ST_DEFAULT;
    st.codepage = 1200;
    SendMessageW(inst->hEdit, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)normalized.c_str());
    SendMessageW(inst->hEdit, EM_SETMODIFY, FALSE, 0);
    SetModified(inst, false);
    return TRUE;
}

KP_API int GetTextLengthW(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hEdit)
        return 0;
    return GetCharCount(inst);
}

KP_API int GetSelectedTextW(HWND hPanel, wchar_t *buf, int bufLen)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hEdit)
        return 0;
    DWORD sel = (DWORD)SendMessageW(inst->hEdit, EM_GETSEL, 0, 0);
    int s = LOWORD(sel), e = HIWORD(sel);
    int len = e - s;
    if (len <= 0)
    {
        if (buf && bufLen > 0)
            buf[0] = 0;
        return 0;
    }
    if (!buf)
        return len;
    int copy = (len < bufLen - 1) ? len : bufLen - 1;
    std::wstring cur(copy, 0);
    TEXTRANGEW tr{};
    tr.chrg.cpMin = s;
    tr.chrg.cpMax = s + copy;
    tr.lpstrText = cur.data();
    SendMessageW(inst->hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    wcsncpy_s(buf, bufLen, cur.c_str(), copy);
    buf[copy] = 0;
    return copy;
}

KP_API BOOL SetSelectedTextW(HWND hPanel, const wchar_t *text)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hEdit || inst->readOnly)
        return FALSE;
    if (!text)
        return FALSE;
    SendMessageW(inst->hEdit, EM_REPLACESEL, TRUE, (LPARAM)text);
    return TRUE;
}

// ========================================================================
//  Exported API: Tab management
// ========================================================================

KP_API int GetTabCount(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? (int)inst->docs.size() : 0;
}

KP_API int GetActiveTab(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? inst->activeDoc : -1;
}

KP_API BOOL SetActiveTab(HWND hPanel, int index)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    if (index < 0 || index >= (int)inst->docs.size())
        return FALSE;
    SetActiveDoc(inst, index);
    return TRUE;
}

KP_API int OpenDocument(HWND hPanel, const wchar_t *path)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return -1;
    if (!path)
    {
        DoNewTab(inst);
        return (int)inst->docs.size() - 1;
    }
    std::wstring text;
    TextEncoding encoding;
    LineEnding eol = LineEnding::Crlf;
    if (!ReadDocumentFile(inst, path, text, encoding, eol))
        return -1;
    Document *doc = CreateDoc(inst, text, path);
    doc->encoding = encoding;
    doc->eol = eol;
    SetActiveDoc(inst, (int)inst->docs.size() - 1);
    UpdateLayout(inst, hPanel);
    InvalidateRect(hPanel, nullptr, TRUE);
    FireNotify(inst, KP_NOTIFY_TAB_OPENED, (int)inst->docs.size() - 1);
    return (int)inst->docs.size() - 1;
}

KP_API BOOL CloseTab(HWND hPanel, int index, BOOL promptSave)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    if (index < 0 || index >= (int)inst->docs.size())
        return FALSE;
    if (promptSave && inst->docs[index]->modified)
    {
        if (!ConfirmSaveDoc(inst, inst->docs[index]))
            return FALSE;
    }
    return CloseDoc(inst, index);
}

KP_API int GetTabFilePathW(HWND hPanel, int index, wchar_t *buf, int bufLen)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || index < 0 || index >= (int)inst->docs.size())
        return 0;
    std::wstring path = inst->docs[index]->filePath;
    if (!buf)
        return (int)path.size();
    int copy = (int)path.size();
    if (copy >= bufLen)
        copy = bufLen - 1;
    wcsncpy_s(buf, bufLen, path.c_str(), copy);
    buf[copy] = 0;
    return copy;
}

KP_API int GetTabTitleW(HWND hPanel, int index, wchar_t *buf, int bufLen)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || index < 0 || index >= (int)inst->docs.size())
        return 0;
    std::wstring title = inst->docs[index]->Title();
    if (!buf)
        return (int)title.size();
    int copy = (int)title.size();
    if (copy >= bufLen)
        copy = bufLen - 1;
    wcsncpy_s(buf, bufLen, title.c_str(), copy);
    buf[copy] = 0;
    return copy;
}

KP_API BOOL IsTabModified(HWND hPanel, int index)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || index < 0 || index >= (int)inst->docs.size())
        return FALSE;
    return inst->docs[index]->modified ? TRUE : FALSE;
}

KP_API BOOL SaveTab(HWND hPanel, int index, BOOL saveAs)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || index < 0 || index >= (int)inst->docs.size())
        return FALSE;
    SetActiveDoc(inst, index);
    DoSave(inst, saveAs != FALSE);
    return !inst->modified;
}

// ========================================================================
//  Theme application
// ========================================================================

static bool IsDarkPalette(const ThemePalette &palette)
{
    const int red = GetRValue(palette.BgApp);
    const int green = GetGValue(palette.BgApp);
    const int blue = GetBValue(palette.BgApp);
    const int luminance = (red * 299 + green * 587 + blue * 114) / 1000;
    return luminance < 128;
}

static void ApplyThemeToDocuments(KOPACpadInstance *inst)
{
    for (Document *doc : inst->docs)
    {
        if (!doc->hEdit)
            continue;
        SendMessageW(doc->hEdit, EM_SETBKGNDCOLOR, 0, inst->theme.BgApp);
        ApplyControlTheme(doc->hEdit, inst->darkMode);
        CHARFORMAT2W format = {};
        format.cbSize = sizeof(format);
        format.dwMask = CFM_COLOR;
        format.crTextColor = inst->theme.TextHi;
        SendMessageW(doc->hEdit, EM_SETCHARFORMAT, SCF_DEFAULT | SCF_ALL, (LPARAM)&format);
    }
    ApplyControlTheme(inst->hRenameEdit, inst->darkMode);
    ApplyControlTheme(inst->hSearchFind, inst->darkMode);
    ApplyControlTheme(inst->hSearchRepl, inst->darkMode);
}

static void RefreshTheme(KOPACpadInstance *inst)
{
    // Every editor and input repaints as its colours and visual style change.
    // Suspend drawing on the panel so the switch lands as one frame instead of a
    // ripple of half-themed controls; RedrawWindow below paints the result.
    const bool freeze = inst->hSelf && IsWindowVisible(inst->hSelf);
    if (freeze)
        SendMessageW(inst->hSelf, WM_SETREDRAW, FALSE, 0);
    ApplyThemeToDocuments(inst);
    if (freeze)
        SendMessageW(inst->hSelf, WM_SETREDRAW, TRUE, 0);
    if (inst->brSearchBg)
    {
        DeleteObject(inst->brSearchBg);
        inst->brSearchBg = nullptr;
    }
    if (inst->brAppBg)
    {
        DeleteObject(inst->brAppBg);
        inst->brAppBg = nullptr;
    }
    // RDW_FRAME repaints the editors' scroll bars, which carry the visual style.
    const UINT flags = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW;
    if (inst->hSelf)
        RedrawWindow(inst->hSelf, nullptr, nullptr, flags);
    if (inst->hToolbarHost)
        RedrawWindow(inst->hToolbarHost, nullptr, nullptr, flags);
    for (MenuLevel *level : inst->menuLevels)
        InvalidateRect(level->wnd, nullptr, TRUE);
    FireNotify(inst, KP_NOTIFY_THEME_CHANGED, -1);
}

static void ApplyThemeMode(KOPACpadInstance *inst, ThemeMode mode)
{
    inst->themeMode = mode;
    inst->customTheme = false;
    inst->darkMode = ResolveDarkMode(mode);
    inst->theme = GetPalette(inst->darkMode, inst->accent);
}

// ========================================================================
//  Exported API: Theme
// ========================================================================

KP_API BOOL SetTheme(HWND hPanel, const KPTheme *theme)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    if (!theme)
    {
        ApplyThemeMode(inst, inst->themeMode);
    }
    else
    {
        inst->customTheme = true;
        inst->theme.BgApp = theme->bgApp;
        inst->theme.BgPanel = theme->bgPanel;
        inst->theme.BgCard = theme->bgCard;
        inst->theme.BgBtn = theme->bgBtn;
        inst->theme.BgBtnHi = theme->bgBtnHi;
        inst->theme.BgRailHi = theme->bgBtnHi;
        inst->theme.Border = theme->border;
        inst->theme.BorderSoft = theme->borderSoft;
        inst->theme.TextHi = theme->textHi;
        inst->theme.TextMid = theme->textMid;
        inst->theme.TextLow = theme->textLow;
        inst->theme.Accent = theme->accent;
        inst->theme.SelBg = theme->selBg;
        inst->theme.IconIdle = theme->iconIdle;
        inst->theme.IconActive = theme->iconActive;
        inst->darkMode = IsDarkPalette(inst->theme);
    }
    RefreshTheme(inst);
    return TRUE;
}

KP_API BOOL SetThemeMode(HWND hPanel, int mode)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || mode < KP_THEME_SYSTEM || mode > KP_THEME_DARK)
        return FALSE;
    ApplyThemeMode(inst, static_cast<ThemeMode>(mode));
    RefreshTheme(inst);
    if (!inst->hostManaged)
        RegWriteStr(L"ThemeMode", std::to_wstring(mode));
    return TRUE;
}

KP_API BOOL SetAccentColor(HWND hPanel, int accent)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || accent < 0 || accent >= KP_ACCENT_COUNT)
        return FALSE;
    inst->accent = accent;
    ApplyThemeMode(inst, inst->themeMode);
    RefreshTheme(inst);
    if (!inst->hostManaged)
        RegWriteStr(L"Accent", std::to_wstring(accent));
    return TRUE;
}

KP_API int GetAccentColor(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? inst->accent : KP_ACCENT_SKY;
}

static void ApplyProofingToAll(KOPACpadInstance *inst)
{
    for (Document *d : inst->docs)
        ApplyProofing(inst, d->hEdit);
}

KP_API BOOL SetSpellCheck(HWND hPanel, BOOL enabled)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->spellCheck = enabled != FALSE;
    ApplyProofingToAll(inst);
    if (!inst->hostManaged)
        RegWriteStr(L"SpellCheck", inst->spellCheck ? L"1" : L"0");
    return TRUE;
}

KP_API BOOL GetSpellCheck(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return (inst && inst->spellCheck) ? TRUE : FALSE;
}

KP_API BOOL SetAutoCorrect(HWND hPanel, BOOL enabled)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->autoCorrect = enabled != FALSE;
    ApplyProofingToAll(inst);
    if (!inst->hostManaged)
        RegWriteStr(L"AutoCorrect", inst->autoCorrect ? L"1" : L"0");
    return TRUE;
}

KP_API BOOL GetAutoCorrect(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return (inst && inst->autoCorrect) ? TRUE : FALSE;
}

KP_API int GetThemeMode(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return KP_THEME_DARK;
    return static_cast<int>(inst->themeMode);
}

KP_API BOOL GetTheme(HWND hPanel, KPTheme *outTheme)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !outTheme)
        return FALSE;
    outTheme->bgApp = inst->theme.BgApp;
    outTheme->bgPanel = inst->theme.BgPanel;
    outTheme->bgCard = inst->theme.BgCard;
    outTheme->bgBtn = inst->theme.BgBtn;
    outTheme->bgBtnHi = inst->theme.BgBtnHi;
    outTheme->border = inst->theme.Border;
    outTheme->borderSoft = inst->theme.BorderSoft;
    outTheme->textHi = inst->theme.TextHi;
    outTheme->textMid = inst->theme.TextMid;
    outTheme->textLow = inst->theme.TextLow;
    outTheme->accent = inst->theme.Accent;
    outTheme->selBg = inst->theme.SelBg;
    outTheme->iconIdle = inst->theme.IconIdle;
    outTheme->iconActive = inst->theme.IconActive;
    return TRUE;
}

// ========================================================================
//  Exported API: Font
// ========================================================================

KP_API BOOL SetFontW(HWND hPanel, const LOGFONTW *logFont)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    if (!logFont)
    {
        ZeroMemory(&inst->logFont, sizeof(inst->logFont));
        wcscpy_s(inst->logFont.lfFaceName, L"Segoe UI");
        inst->logFont.lfHeight = -MulDiv(11, inst->dpi, 72);
        inst->logFont.lfWeight = FW_NORMAL;
        inst->logFont.lfCharSet = DEFAULT_CHARSET;
        inst->logFont.lfQuality = CLEARTYPE_QUALITY;
    }
    else
    {
        inst->logFont = *logFont;
    }
    ApplyEditorFont(inst);
    return TRUE;
}

KP_API BOOL GetFontW(HWND hPanel, LOGFONTW *outLogFont)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !outLogFont)
        return FALSE;
    *outLogFont = inst->logFont;
    return TRUE;
}

// ========================================================================
//  Exported API: View settings
// ========================================================================

KP_API BOOL SetWordWrap(HWND hPanel, BOOL wrap)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->wordWrap = wrap != FALSE;
    SyncToActive(inst);
    ApplyWordWrap(inst);
    return TRUE;
}
KP_API BOOL GetWordWrap(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? (inst->wordWrap ? TRUE : FALSE) : FALSE;
}
KP_API BOOL SetZoom(HWND hPanel, int percent)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    if (percent < 30)
        percent = 30;
    if (percent > 500)
        percent = 500;
    inst->zoom = percent;
    SyncToActive(inst);
    ApplyZoom(inst);
    FireNotify(inst, KP_NOTIFY_ZOOM_CHANGED, inst->activeDoc);
    return TRUE;
}
KP_API int GetZoom(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? inst->zoom : 0;
}
KP_API BOOL SetStatusBarVisible(HWND hPanel, BOOL visible)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->showStatus = visible != FALSE;
    UpdateLayout(inst, hPanel);
    InvalidateRect(hPanel, nullptr, TRUE);
    return TRUE;
}
KP_API BOOL GetStatusBarVisible(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? (inst->showStatus ? TRUE : FALSE) : FALSE;
}
KP_API BOOL SetToolbarVisible(HWND hPanel, BOOL visible)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst || !inst->hToolbarHost)
        return FALSE;
    inst->tbVisible = visible != FALSE;
    ShowWindow(inst->hToolbarHost, inst->tbVisible ? SW_SHOW : SW_HIDE);
    UpdateLayout(inst, hPanel);
    InvalidateRect(hPanel, nullptr, TRUE);
    return TRUE;
}
KP_API BOOL GetToolbarVisible(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return (inst && inst->hToolbarHost && inst->tbVisible) ? TRUE : FALSE;
}

// ========================================================================
//  Exported API: Read-only
// ========================================================================

KP_API BOOL SetReadOnly(HWND hPanel, BOOL readOnly)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->readOnly = readOnly != FALSE;
    for (Document *d : inst->docs)
        if (d->hEdit)
            SendMessageW(d->hEdit, EM_SETREADONLY, inst->readOnly ? TRUE : FALSE, 0);
    if (inst->hSelf)
        InvalidateRect(inst->hSelf, nullptr, TRUE);
    return TRUE;
}
KP_API BOOL GetReadOnly(HWND hPanel)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    return inst ? (inst->readOnly ? TRUE : FALSE) : FALSE;
}

// ========================================================================
//  Exported API: Notifications
// ========================================================================

KP_API BOOL SetNotifyProc(HWND hPanel, KPNOTIFYPROC proc, void *userData)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return FALSE;
    inst->notifyProc = proc;
    inst->notifyUserData = userData;
    return TRUE;
}

// ========================================================================
//  Exported API: Keyboard accelerators
// ========================================================================

static const KPAccel s_accelerators[] = {
    {IDM_NEW_WINDOW, FVIRTKEY | FCONTROL, 'N'},
    {IDM_NEW, FVIRTKEY | FCONTROL, 'T'},
    {IDM_OPEN, FVIRTKEY | FCONTROL, 'O'},
    {IDM_SAVE, FVIRTKEY | FCONTROL, 'S'},
    {IDM_SAVEAS, FVIRTKEY | FCONTROL | FSHIFT, 'S'},
    {IDM_SAVE_ALL, FVIRTKEY | FCONTROL | FALT, 'S'},
    {IDM_CLOSE_TAB, FVIRTKEY | FCONTROL, 'W'},
    {IDM_CLOSE_WINDOW, FVIRTKEY | FCONTROL | FSHIFT, 'W'},
    {IDM_UNDO, FVIRTKEY | FCONTROL, 'Z'},
    {IDM_REDO, FVIRTKEY | FCONTROL, 'Y'},
    {IDM_CUT, FVIRTKEY | FCONTROL, 'X'},
    {IDM_COPY, FVIRTKEY | FCONTROL, 'C'},
    {IDM_PASTE, FVIRTKEY | FCONTROL, 'V'},
    {IDM_SELECTALL, FVIRTKEY | FCONTROL, 'A'},
    {IDM_FIND, FVIRTKEY | FCONTROL, 'F'},
    {IDM_REPLACE, FVIRTKEY | FCONTROL, 'H'},
    {IDM_FINDNEXT, FVIRTKEY, VK_F3},
    {IDM_FIND_PREV, FVIRTKEY | FSHIFT, VK_F3},
    {IDM_GOTO, FVIRTKEY | FCONTROL, 'G'},
    {IDM_PRINT, FVIRTKEY | FCONTROL, 'P'},
    {IDM_HELP, FVIRTKEY, VK_F1},
    {IDM_DATETIME, FVIRTKEY, VK_F5},
    {IDM_ZOOM_IN, FVIRTKEY | FCONTROL, VK_OEM_PLUS},
    {IDM_ZOOM_OUT, FVIRTKEY | FCONTROL, VK_OEM_MINUS},
    {IDM_ZOOM_RESET, FVIRTKEY | FCONTROL, '0'},
    {IDM_WRAP, 0, 0},
    {IDM_FONT, 0, 0},
    {IDM_STATUS, 0, 0},
    {IDM_TOOLBAR, 0, 0},
    {IDM_SPELLCHECK, 0, 0},
    {IDM_AUTOCORRECT, 0, 0},
};
static const int s_accelCount = sizeof(s_accelerators) / sizeof(s_accelerators[0]);

KP_API int GetAccelerators(KPAccel *outAccels, int maxCount)
{
    if (!outAccels)
        return s_accelCount;
    int copy = (maxCount < s_accelCount) ? maxCount : s_accelCount;
    for (int i = 0; i < copy; ++i)
        outAccels[i] = s_accelerators[i];
    return copy;
}

KP_API void SetSuppressedShortcuts(HWND hPanel, const int *cmdIds, int count)
{
    KOPACpadInstance *inst = GetInstance(hPanel);
    if (!inst)
        return;
    inst->suppressedCmds.clear();
    if (cmdIds && count > 0)
        for (int i = 0; i < count; ++i)
            inst->suppressedCmds.insert(cmdIds[i]);
}

// ========================================================================
//  Sign-in dialogs
// ========================================================================
//
// Every start of the standalone application passes through LoginDialogProc.
// It offers a local account (user name and password on this PC) or a provider
// sign-in page in the system browser, Google or Microsoft — the same personal
// Microsoft account Notepad asks for. The dialogs only collect input and show
// results; accounts and hashing belong to Auth/, the OAuth exchange to OAuth/.

static HINSTANCE DialogModule()
{
    return g_hInst ? g_hInst : GetModuleHandleW(nullptr);
}

static std::wstring DialogText(HWND hDlg, int id)
{
    HWND control = GetDlgItem(hDlg, id);
    const int length = control ? GetWindowTextLengthW(control) : 0;
    std::wstring text(length > 0 ? length + 1 : 1, L'\0');
    if (control)
        GetWindowTextW(control, text.data(), (int)text.size());
    text.resize(wcslen(text.c_str()));
    return text;
}

/// Overwrites a password box so the secret does not linger in the control.
static void ClearSecret(HWND hDlg, int id)
{
    SetDlgItemTextW(hDlg, id, L"");
}

static void SetStatus(HWND hDlg, int id, const std::wstring &text)
{
    SetDlgItemTextW(hDlg, id, text.c_str());
}

/// Sign-in setup: the client each provider wants, and a Save button per
/// provider so one can be set up without the other.
static INT_PTR CALLBACK SetupDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
        BeginDialogTheme(hDlg);
        SetDlgItemTextW(hDlg, IDC_SETUP_GID, GoogleClientId().c_str());
        SetDlgItemTextW(hDlg, IDC_SETUP_MID, MicrosoftClientId().c_str());
        // Grey hints in the empty boxes; Common Controls v6 is in the manifest.
        SendDlgItemMessageW(hDlg, IDC_SETUP_GID, EM_SETCUEBANNER, TRUE,
                            (LPARAM)kGoogleClientIdPlaceholder);
        SendDlgItemMessageW(hDlg, IDC_SETUP_GSECRET, EM_SETCUEBANNER, TRUE,
                            (LPARAM)L"GOCSPX-... (from the same client)");
        SendDlgItemMessageW(hDlg, IDC_SETUP_MID, EM_SETCUEBANNER, TRUE,
                            (LPARAM)kMicrosoftClientIdPlaceholder);
        SetFocus(GetDlgItem(hDlg, IDC_SETUP_GID));
        return FALSE;
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_SETUP_GSAVE)
        {
            std::wstring secret = DialogText(hDlg, IDC_SETUP_GSECRET);
            const bool saved = GoogleSaveClient(DialogText(hDlg, IDC_SETUP_GID), secret);
            SecureZeroMemory(secret.data(), secret.size() * sizeof(wchar_t));
            ClearSecret(hDlg, IDC_SETUP_GSECRET);
            SetStatus(hDlg, IDC_SETUP_STATUS,
                      saved ? std::wstring(L"Google sign-in is set up. The secret is not shown again.")
                            : std::wstring(L"Paste both the Client ID ending in "
                                           L".apps.googleusercontent.com and its Client secret; "
                                           L"Google refuses sign-in without the secret."));
            return TRUE;
        }
        if (LOWORD(wParam) == IDC_SETUP_MSAVE)
        {
            const bool saved = MicrosoftSaveClient(DialogText(hDlg, IDC_SETUP_MID));
            SetStatus(hDlg, IDC_SETUP_STATUS,
                      saved ? std::wstring(L"Microsoft sign-in is set up.")
                            : std::wstring(L"Paste the Application (client) ID from the Azure app "
                                           L"registration; it is a GUID, e.g. "
                                           L"00000000-0000-0000-0000-000000000000."));
            if (saved)
                SetDlgItemTextW(hDlg, IDC_SETUP_MID, MicrosoftClientId().c_str());
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            ClearSecret(hDlg, IDC_SETUP_GSECRET);
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/// What the create-account dialog fills in: the Account to name once it exists,
/// and whether the new account joins the remembered list.
struct SignUpRequest
{
    Account *account = nullptr;
    bool remember = false;
};

static INT_PTR CALLBACK SignUpDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        // lParam is the SignUpRequest from the sign-in dialog.
        const SignUpRequest *request = reinterpret_cast<const SignUpRequest *>(lParam);
        SetWindowLongPtrW(hDlg, DWLP_USER, lParam);
        BeginDialogTheme(hDlg);
        CheckDlgButton(hDlg, IDC_SIGNUP_REMEMBER,
                       request && request->remember ? BST_CHECKED : BST_UNCHECKED);
        SetFocus(GetDlgItem(hDlg, IDC_SIGNUP_USER));
        return FALSE;
    }
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            const std::wstring name = DialogText(hDlg, IDC_SIGNUP_USER);
            std::wstring password = DialogText(hDlg, IDC_SIGNUP_PASS);
            std::wstring confirm = DialogText(hDlg, IDC_SIGNUP_CONFIRM);
            AuthStatus status = AuthStatus::Ok;
            if (password != confirm)
                SetStatus(hDlg, IDC_SIGNUP_STATUS, L"The two passwords do not match.");
            else if ((status = AuthCreateLocalAccount(name, password)) != AuthStatus::Ok)
                SetStatus(hDlg, IDC_SIGNUP_STATUS, AuthStatusMessage(status));
            else
            {
                SignUpRequest *request =
                    reinterpret_cast<SignUpRequest *>(GetWindowLongPtrW(hDlg, DWLP_USER));
                Account *account = request ? request->account : nullptr;
                if (account)
                    AuthSignInLocal(name, password, *account);
                if (IsDlgButtonChecked(hDlg, IDC_SIGNUP_REMEMBER) == BST_CHECKED)
                    AuthRememberLocalAccount(account && !account->name.empty() ? account->name
                                                                               : name,
                                             password);
                SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
                SecureZeroMemory(confirm.data(), confirm.size() * sizeof(wchar_t));
                EndDialog(hDlg, IDOK);
                return TRUE;
            }
            SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
            SecureZeroMemory(confirm.data(), confirm.size() * sizeof(wchar_t));
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

// Posted by a provider sign-in thread; lParam is a heap SignInResult.
#define WM_APP_SIGNIN_DONE (WM_APP + 42)

/// What the sign-in dialog hands a worker thread: the dialog to post back to
/// (borrowed) and which provider to run.
struct SignInRequest
{
    HWND dialog = nullptr;
    bool microsoft = false;
};

/// What the thread hands back: the confirmed address on success, a sentence on
/// failure.
struct SignInResult
{
    bool microsoft = false;
    bool ok = false;
    std::wstring email;
    std::wstring name;
    std::wstring error;
};

// Set when the sign-in dialog closes, so a waiting browser sign-in gives up.
static volatile LONG s_signInCancel = 0;
static bool s_signInBusy = false;

static DWORD WINAPI ProviderSignInThread(LPVOID parameter)
{
    SignInRequest *request = static_cast<SignInRequest *>(parameter);
    SignInResult *result = new SignInResult();
    result->microsoft = request->microsoft;
    if (result->microsoft)
    {
        MicrosoftIdentity identity;
        result->ok = MicrosoftSignIn(identity, result->error, &s_signInCancel);
        result->email = identity.email;
        result->name = identity.name;
    }
    else
    {
        GoogleIdentity identity;
        result->ok = GoogleSignIn(identity, result->error, &s_signInCancel);
        result->email = identity.email;
        result->name = identity.name;
    }
    const HWND dialog = request->dialog;
    delete request;
    // If the dialog is gone the post fails and the result is ours to free.
    if (!PostMessageW(dialog, WM_APP_SIGNIN_DONE, 0, reinterpret_cast<LPARAM>(result)))
        delete result;
    return 0;
}

static void SetLoginBusy(HWND hDlg, bool busy)
{
    s_signInBusy = busy;
    for (int id : {IDC_LOGIN_OK, IDC_LOGIN_CREATE, IDC_LOGIN_GOOGLE, IDC_LOGIN_MICROSOFT,
                   IDC_LOGIN_SETUP, IDC_LOGIN_USER, IDC_LOGIN_PASS, IDC_LOGIN_REMEMBER})
        EnableWindow(GetDlgItem(hDlg, id), !busy);
}

/// True when `name` is one of the remembered accounts, compared without regard
/// to case as the account store does.
static bool IsRememberedName(const std::vector<RememberedAccount> &saved,
                             const std::wstring &name)
{
    if (name.empty())
        return false;
    for (const RememberedAccount &account : saved)
        if (CompareStringOrdinal(account.name.c_str(), -1, name.c_str(), -1, TRUE) == CSTR_EQUAL)
            return true;
    return false;
}

/// Puts a remembered account's saved password into the password box. Returns
/// false when nothing is stored, so the person types it as usual.
static bool FillSavedPassword(HWND hDlg, const std::wstring &name)
{
    std::wstring password;
    if (!AuthSavedPassword(name, password))
        return false;
    SetDlgItemTextW(hDlg, IDC_LOGIN_PASS, password.c_str());
    SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
    return true;
}

/// Opens the provider's page in the browser and waits for the answer off the
/// dialog thread. An unregistered client is set up first.
static void StartProviderSignIn(HWND hDlg, bool microsoft)
{
    if (microsoft ? !MicrosoftClientConfigured() : !GoogleClientConfigured())
    {
        DialogBoxParamW(DialogModule(), MAKEINTRESOURCEW(IDD_SIGNINSETUP), hDlg,
                        SetupDialogProc, 0);
        if (microsoft ? !MicrosoftClientConfigured() : !GoogleClientConfigured())
        {
            SetStatus(hDlg, IDC_LOGIN_STATUS,
                      microsoft ? L"Microsoft sign-in needs an application (client) ID first. "
                                  L"Choose Sign-in setup."
                                : L"Google sign-in needs a client ID first. Choose Sign-in setup.");
            return;
        }
    }
    InterlockedExchange(&s_signInCancel, 0);
    SignInRequest *request = new SignInRequest();
    request->dialog = hDlg;
    request->microsoft = microsoft;
    HANDLE thread = CreateThread(nullptr, 0, ProviderSignInThread, request, 0, nullptr);
    if (!thread)
    {
        delete request;
        SetStatus(hDlg, IDC_LOGIN_STATUS, L"Sign-in could not start.");
        return;
    }
    CloseHandle(thread);
    SetLoginBusy(hDlg, true);
    SetStatus(hDlg, IDC_LOGIN_STATUS,
              microsoft ? L"Finish signing in with Microsoft in your browser. Exit cancels."
                        : L"Finish signing in with Google in your browser. Exit cancels.");
}

static void CompleteSignIn(HWND hDlg, const Account &account)
{
    g_currentUser = account.name;
    g_authenticated = true;
    EndDialog(hDlg, IDOK);
}

INT_PTR CALLBACK LoginDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    INT_PTR colorResult = 0;
    if (PaintDialogControl(msg, wParam, lParam, colorResult))
        return colorResult;
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        BeginDialogTheme(hDlg);
        SendDlgItemMessageW(hDlg, IDC_LOGIN_LOGO, STM_SETIMAGE, IMAGE_BITMAP,
                            (LPARAM)BadgeBitmap());
        // Remembered accounts fill the user name list, most recently used first.
        // The latest one is offered straight away with its saved password, so a
        // return visit is one Enter press; the list still offers the others.
        const std::vector<RememberedAccount> saved = AuthRememberedAccounts();
        HWND userField = GetDlgItem(hDlg, IDC_LOGIN_USER);
        for (const RememberedAccount &account : saved)
            SendMessageW(userField, CB_ADDSTRING, 0, (LPARAM)account.name.c_str());
        const bool hostFixed = g_loginUser[0] != L'\0';
        if (hostFixed)
            SetWindowTextW(userField, g_loginUser);
        else if (!saved.empty())
            SetWindowTextW(userField, saved.front().name.c_str());
        const std::wstring offered = DialogText(hDlg, IDC_LOGIN_USER);
        if (IsRememberedName(saved, offered))
        {
            CheckDlgButton(hDlg, IDC_LOGIN_REMEMBER, BST_CHECKED);
            // A host-fixed pair belongs to the host, not to the remembered list.
            if (!hostFixed && !FillSavedPassword(hDlg, offered))
                CheckDlgButton(hDlg, IDC_LOGIN_REMEMBER, BST_UNCHECKED);
        }
        SendMessageW(hDlg, DM_SETDEFID, IDC_LOGIN_OK, 0);
        if (!DialogText(hDlg, IDC_LOGIN_PASS).empty())
            SetFocus(GetDlgItem(hDlg, IDC_LOGIN_OK));
        else if (!offered.empty())
            SetFocus(GetDlgItem(hDlg, IDC_LOGIN_PASS));
        else
            SetFocus(GetDlgItem(hDlg, IDC_LOGIN_USER));
        return FALSE;
    }
    case WM_DRAWITEM:
        PaintDialogButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_CLOSE:
        InterlockedExchange(&s_signInCancel, 1);
        EndDialog(hDlg, IDCANCEL);
        return TRUE;
    case WM_DESTROY:
        EndDialogTheme();
        return TRUE;
    case WM_APP_SIGNIN_DONE:
    {
        SignInResult *result = reinterpret_cast<SignInResult *>(lParam);
        SetLoginBusy(hDlg, false);
        SetForegroundWindow(hDlg);
        if (result->ok)
        {
            Account account;
            if (result->microsoft)
                AuthRecordMicrosoftAccount(result->email, account);
            else
                AuthRecordGoogleAccount(result->email, account);
            g_currentDisplayName = result->name;
            delete result;
            CompleteSignIn(hDlg, account);
            return TRUE;
        }
        SetStatus(hDlg, IDC_LOGIN_STATUS, result->error);
        delete result;
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_LOGIN_USER:
            if (HIWORD(wParam) == CBN_SELCHANGE)
            {
                wchar_t chosen[320] = L"";
                const int index =
                    (int)SendDlgItemMessageW(hDlg, IDC_LOGIN_USER, CB_GETCURSEL, 0, 0);
                if (index >= 0)
                    SendDlgItemMessageW(hDlg, IDC_LOGIN_USER, CB_GETLBTEXT, index,
                                        (LPARAM)chosen);
                if (chosen[0] != L'\0')
                {
                    CheckDlgButton(hDlg, IDC_LOGIN_REMEMBER, BST_CHECKED);
                    if (FillSavedPassword(hDlg, chosen))
                    {
                        SetStatus(hDlg, IDC_LOGIN_STATUS, L"Saved account. Choose Continue.");
                        SetFocus(GetDlgItem(hDlg, IDC_LOGIN_OK));
                    }
                    else
                    {
                        ClearSecret(hDlg, IDC_LOGIN_PASS);
                        SetStatus(hDlg, IDC_LOGIN_STATUS,
                                  L"The saved password is gone. Type it to sign in again.");
                        SetFocus(GetDlgItem(hDlg, IDC_LOGIN_PASS));
                    }
                }
                return TRUE;
            }
            break;
        case IDC_LOGIN_OK:
        case IDOK:
        {
            g_currentDisplayName.clear();
            const std::wstring user = DialogText(hDlg, IDC_LOGIN_USER);
            std::wstring pass = DialogText(hDlg, IDC_LOGIN_PASS);
            const bool remember = IsDlgButtonChecked(hDlg, IDC_LOGIN_REMEMBER) == BST_CHECKED;
            const bool hostPair = g_loginUser[0] != L'\0' && user == g_loginUser &&
                                  pass == g_loginPass;
            Account account;
            AuthStatus status = AuthStatus::Ok;
            if (hostPair)
                account.name = user; // the pair a host fixed with KPSetCredentials
            else
                status = AuthSignInLocal(user, pass, account);
            if (status == AuthStatus::Ok)
            {
                // A checked box keeps the account for the next start; an
                // unchecked one forgets an account saved earlier.
                if (!hostPair)
                {
                    if (remember)
                        AuthRememberLocalAccount(account.name, pass);
                    else
                        AuthForgetAccount(account.name);
                }
                SecureZeroMemory(pass.data(), pass.size() * sizeof(wchar_t));
                ClearSecret(hDlg, IDC_LOGIN_PASS);
                CompleteSignIn(hDlg, account);
                return TRUE;
            }
            SecureZeroMemory(pass.data(), pass.size() * sizeof(wchar_t));
            if (status == AuthStatus::UnknownAccount)
                AuthForgetAccount(user); // remembered, but the account is gone
            SetStatus(hDlg, IDC_LOGIN_STATUS, AuthStatusMessage(status));
            SetFocus(GetDlgItem(hDlg, status == AuthStatus::WrongPassword ? IDC_LOGIN_PASS
                                                                           : IDC_LOGIN_USER));
            SendMessageW(GetDlgItem(hDlg, IDC_LOGIN_PASS), EM_SETSEL, 0, -1);
            return TRUE;
        }
        case IDC_LOGIN_CREATE:
        {
            SignUpRequest request;
            Account account;
            request.account = &account;
            request.remember = IsDlgButtonChecked(hDlg, IDC_LOGIN_REMEMBER) == BST_CHECKED;
            if (DialogBoxParamW(DialogModule(), MAKEINTRESOURCEW(IDD_SIGNUP), hDlg,
                                SignUpDialogProc, reinterpret_cast<LPARAM>(&request)) == IDOK &&
                !account.name.empty())
                CompleteSignIn(hDlg, account);
            return TRUE;
        }
        case IDC_LOGIN_GOOGLE:
            if (!s_signInBusy)
                StartProviderSignIn(hDlg, false);
            return TRUE;
        case IDC_LOGIN_MICROSOFT:
            if (!s_signInBusy)
                StartProviderSignIn(hDlg, true);
            return TRUE;
        case IDC_LOGIN_SETUP:
        {
            DialogBoxParamW(DialogModule(), MAKEINTRESOURCEW(IDD_SIGNINSETUP), hDlg,
                            SetupDialogProc, 0);
            const bool google = GoogleClientConfigured();
            const bool microsoft = MicrosoftClientConfigured();
            if (google && microsoft)
                SetStatus(hDlg, IDC_LOGIN_STATUS, L"Google and Microsoft sign-in are set up.");
            else if (google)
                SetStatus(hDlg, IDC_LOGIN_STATUS, L"Google sign-in is set up.");
            else if (microsoft)
                SetStatus(hDlg, IDC_LOGIN_STATUS, L"Microsoft sign-in is set up.");
            return TRUE;
        }
        case IDC_LOGIN_CANCEL:
        case IDCANCEL:
            InterlockedExchange(&s_signInCancel, 1);
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

KP_API BOOL KPSetCurrentUser(const wchar_t *user)
{
    g_currentUser = user ? user : L"";
    return TRUE;
}

KP_API int KPGetCurrentUserW(wchar_t *buf, int bufLen)
{
    const int length = (int)g_currentUser.size();
    if (!buf || bufLen <= 0)
        return length;
    wcsncpy_s(buf, bufLen, g_currentUser.c_str(), _TRUNCATE);
    return (int)wcslen(buf);
}
