// KOPACpadMain.cpp -- Standalone frame that hosts a KOPACpad panel with login
//
// The executable owns the top-level window and the message loop; the panel owns
// everything inside it. Closing the frame destroys the panel, which releases its
// child windows, fonts, and document records.
//
// KOPACpad — modern Notepad clone with login authentication.
// Branding: KOPAC name and logo from the KOPAC GALLERY Win32 reference.
//
// Build: configure as an Application (.exe) that compiles KOPACpadPanel.cpp with
//        KOPAC_PAD_PANEL_STATIC. msftedit.dll is loaded on demand.

#include "pch.h"

#include "KOPACpadPanel.h"
#include "Theme/Theme.h"
#include "Theme/Brand.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

// ---- Constants ----
static const wchar_t FRAME_CLASS[] = L"KOPACpadFrame";
static const wchar_t WINDOW_TITLE[] = L"KOPACpad";
static const int kDefaultWidth = 980;
static const int kDefaultHeight = 680;
static const int kMinWidth = 560;
static const int kMinHeight = 360;

// ---- Global state ----
static HINSTANCE g_hInst = nullptr;
static HWND g_hFrame = nullptr;
static HWND g_hPanel = nullptr;
static HBRUSH g_frameBrush = nullptr; // owned; class background in the panel's colour
static HICON g_baseIconLarge = nullptr;  // owned; brand icon as shipped (Sky), class icon
static HICON g_baseIconSmall = nullptr;  // owned
static HICON g_tintIconLarge = nullptr;  // owned; brand icon in the current accent
static HICON g_tintIconSmall = nullptr;  // owned
static COLORREF g_iconTint = CLR_INVALID;

// The standalone app remembers its settings (theme, accent, font, wrap, zoom,
// spelling, toolbar, status bar) between runs, like Notepad.
static const DWORD kPanelFlags = KP_PANEL_PERSIST_SETTINGS;

// Login result
static bool g_loginSucceeded = false;

// ---- Dpi awareness ----

static void EnableDpiAwareness()
{
#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT) - 4)
#endif
    using SetContextFn = BOOL(WINAPI *)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32)
    {
        SetContextFn setContext =
            reinterpret_cast<SetContextFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (setContext && setContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        {
            return;
        }
    }
    SetProcessDPIAware();
}

/// Loads the brand icon at an explicit size so the taskbar and the title bar each
/// get a crisp frame from the multi-size .ico instead of a stretched bitmap.
static HICON LoadBrandIcon(HINSTANCE instance, int cx, int cy)
{
    return reinterpret_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                              cx, cy, LR_DEFAULTCOLOR));
}

static int GetSystemDpi()
{
    HDC screen = GetDC(nullptr);
    if (!screen)
    {
        return 96;
    }
    const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    return dpi > 0 ? dpi : 96;
}

// ---- Theme ----

/// Recolours the title-bar and taskbar icon to the panel's accent, so the logo
/// changes the moment a new colour is picked. The logo sits on black, so the
/// accent takes its dark tuning in both app themes, as in the branded dialogs.
static void ApplyBrandIcon()
{
    if (!g_hFrame || !g_hPanel || !g_baseIconLarge || !g_baseIconSmall)
        return;
    const COLORREF accent = AccentSwatch(GetAccentColor(g_hPanel), true);
    if (accent == g_iconTint)
        return;
    HICON tintedLarge = CreateTintedIcon(g_baseIconLarge, accent);
    HICON tintedSmall = CreateTintedIcon(g_baseIconSmall, accent);
    if (!tintedLarge || !tintedSmall)
    {
        if (tintedLarge)
            DestroyIcon(tintedLarge);
        if (tintedSmall)
            DestroyIcon(tintedSmall);
        return;
    }
    SendMessageW(g_hFrame, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(tintedLarge));
    SendMessageW(g_hFrame, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(tintedSmall));
    // The window no longer refers to the previous pair once WM_SETICON returns.
    if (g_tintIconLarge)
        DestroyIcon(g_tintIconLarge);
    if (g_tintIconSmall)
        DestroyIcon(g_tintIconSmall);
    g_tintIconLarge = tintedLarge;
    g_tintIconSmall = tintedSmall;
    g_iconTint = accent;
}

static void ApplyChromeTheme()
{
    // The panel owns the mode and accent (Settings can change both), so ask the
    // panel instead of assuming the startup value.
    KPTheme theme = {};
    if (!g_hFrame || !g_hPanel || !GetTheme(g_hPanel, &theme))
        return;
    ThemePalette caption = {};
    caption.BgApp = theme.bgApp;
    caption.TextHi = theme.textHi;
    caption.Border = theme.border;
    const bool dark = ResolveDarkMode(static_cast<ThemeMode>(GetThemeMode(g_hPanel)));
    ApplyTitleBarTheme(g_hFrame, dark, caption);
    ApplyBrandIcon();

    // While the window is resized, DWM fills newly exposed client area with the
    // class brush before the panel repaints. Without one that strip flashes
    // white in the dark theme, so keep the brush in step with the panel surface.
    HBRUSH brush = CreateSolidBrush(theme.bgApp);
    if (!brush)
        return;
    SetClassLongPtrW(g_hFrame, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(brush));
    if (g_frameBrush)
        DeleteObject(g_frameBrush);
    g_frameBrush = brush;
}

// ---- Frame procedure ----

static LRESULT CALLBACK FrameProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_SIZE:
        if (g_hPanel)
        {
            RECT client = {};
            GetClientRect(hWnd, &client);
            ResizeKOPACpadPanel(g_hPanel, &client);
        }
        return 0;

    case WM_SETTINGCHANGE:
        // ImmersiveColorSet is posted when the user flips the Windows app theme.
        // The panel is a child window, so the frame forwards the change to it.
        // The panel ignores it unless it follows the system theme.
        if (lParam && wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0)
        {
            if (g_hPanel)
            {
                SendMessageW(g_hPanel, WM_SETTINGCHANGE, wParam, lParam);
            }
            ApplyChromeTheme();
        }
        return 0;

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO *info = reinterpret_cast<MINMAXINFO *>(lParam);
        const int dpi = GetSystemDpi();
        info->ptMinTrackSize.x = ScaleMetric(kMinWidth, dpi);
        info->ptMinTrackSize.y = ScaleMetric(kMinHeight, dpi);
        return 0;
    }

    case WM_NOTIFY:
    {
        const NMHDR *header = reinterpret_cast<const NMHDR *>(lParam);
        if (header && header->code == KP_NOTIFY_THEME_CHANGED)
        {
            ApplyChromeTheme();
        }
        else if (header && header->code == KP_NOTIFY_CLOSE_REQUESTED)
        {
            // File > Exit and Ctrl+Shift+W: close through WM_CLOSE so the
            // unsaved-changes prompt runs exactly as for the caption button.
            PostMessageW(hWnd, WM_CLOSE, 0, 0);
        }
        return 0;
    }

    case WM_CLOSE:
        if (g_hPanel && !QueryCloseKOPACpadPanel(g_hPanel))
        {
            return 0;
        }
        if (g_hPanel)
        {
            DestroyKOPACpadPanel(g_hPanel);
            g_hPanel = nullptr;
        }
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        SetClassLongPtrW(hWnd, GCLP_HBRBACKGROUND, 0);
        if (g_frameBrush)
        {
            DeleteObject(g_frameBrush);
            g_frameBrush = nullptr;
        }
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---- Login dialog ----

/// Shows the sign-in dialog before the main window exists. Every start of the
/// application signs someone in: a local account on this PC, or a Gmail address
/// confirmed with an emailed code. Returns false when the user chose Exit.
static bool ShowLoginDialog()
{
    INT_PTR result = DialogBoxW(g_hInst, MAKEINTRESOURCEW(IDD_LOGIN), nullptr, LoginDialogProc);
    g_loginSucceeded = (result == IDOK);
    return g_loginSucceeded;
}

/// "KOPACpad - vane" so the signed-in user is always visible.
static std::wstring FrameTitle()
{
    std::wstring title = WINDOW_TITLE;
    const int length = KPGetCurrentUserW(nullptr, 0);
    if (length > 0)
    {
        std::wstring user(length + 1, L'\0');
        KPGetCurrentUserW(user.data(), length + 1);
        user.resize(wcslen(user.c_str()));
        title += L" \u2014 " + user;
    }
    return title;
}

// ---- Command line ----

/// `KOPACpad file1.txt file2.txt` opens each file in its own tab, as Notepad
/// does. The empty Untitled tab the panel starts with is dropped once a file
/// has opened in its place.
static void OpenCommandLineFiles()
{
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
    {
        return;
    }
    bool opened = false;
    for (int i = 1; i < argc; ++i)
    {
        if (argv[i][0] == L'\0')
        {
            continue;
        }
        if (OpenDocument(g_hPanel, argv[i]) >= 0)
        {
            opened = true;
        }
        else
        {
            const std::wstring message = std::wstring(L"Could not open:\r\n") + argv[i];
            MessageBoxW(g_hFrame, message.c_str(), WINDOW_TITLE, MB_OK | MB_ICONWARNING);
        }
    }
    LocalFree(argv);
    if (opened && GetTabCount(g_hPanel) > 1 && !IsTabModified(g_hPanel, 0) &&
        GetTabFilePathW(g_hPanel, 0, nullptr, 0) == 0)
    {
        CloseTab(g_hPanel, 0, FALSE);
    }
}

// ---- Entry point ----

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int)
{
    g_hInst = hInstance;
    EnableDpiAwareness();

    // ---- Login gate ----
    if (!ShowLoginDialog())
    {
        // User cancelled login; exit the application.
        return 0;
    }

    if (!InitializeKOPACpadPanel(hInstance))
    {
        MessageBoxW(nullptr,
                    L"The KOPACpad editor component could not initialize. Check that msftedit.dll "
                    L"is available.",
                    WINDOW_TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }

    const HICON largeIcon = LoadBrandIcon(hInstance, GetSystemMetrics(SM_CXICON),
                                          GetSystemMetrics(SM_CYICON));
    const HICON smallIcon = LoadBrandIcon(hInstance, GetSystemMetrics(SM_CXSMICON),
                                          GetSystemMetrics(SM_CYSMICON));
    g_baseIconLarge = largeIcon;
    g_baseIconSmall = smallIcon;

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = FrameProc;
    windowClass.hInstance = hInstance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = FRAME_CLASS;
    windowClass.hIcon = largeIcon;
    windowClass.hIconSm = smallIcon;
    windowClass.style = CS_DBLCLKS;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        MessageBoxW(nullptr, L"The KOPACpad window class could not be registered.", WINDOW_TITLE,
                    MB_OK | MB_ICONERROR);
        return 1;
    }

    const int dpi = GetSystemDpi();
    RECT frame = {0, 0, ScaleMetric(kDefaultWidth, dpi), ScaleMetric(kDefaultHeight, dpi)};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE);

    g_hFrame = CreateWindowExW(0, FRAME_CLASS, FrameTitle().c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT, frame.right - frame.left,
                               frame.bottom - frame.top, nullptr, nullptr, hInstance, nullptr);
    if (!g_hFrame)
    {
        MessageBoxW(nullptr, L"The KOPACpad window could not be created.", WINDOW_TITLE,
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    SendMessageW(g_hFrame, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(largeIcon));
    SendMessageW(g_hFrame, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));

    RECT client = {};
    GetClientRect(g_hFrame, &client);
    g_hPanel = CreateKOPACpadPanelEx(g_hFrame, &client, 0, nullptr, nullptr, kPanelFlags);
    if (!g_hPanel)
    {
        MessageBoxW(g_hFrame, L"The editor panel could not be created.", WINDOW_TITLE,
                    MB_OK | MB_ICONERROR);
        DestroyWindow(g_hFrame);
        return 1;
    }

    ApplyChromeTheme();
    OpenCommandLineFiles();

    ShowWindow(g_hFrame, SW_SHOW);
    UpdateWindow(g_hFrame);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // The frame is gone, so nothing refers to the icons any more.
    for (HICON icon : {g_tintIconLarge, g_tintIconSmall})
    {
        if (icon)
            DestroyIcon(icon);
    }
    g_tintIconLarge = g_tintIconSmall = nullptr;
    return static_cast<int>(msg.wParam);
}
