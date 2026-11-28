// KOPACpadPanel.h -- Public C API for embedding the KOPACpad editor as a child window
//
// This header is the sole public interface for host applications that want to
// embed one or more editor panels.  Link against KOPACpadPanel.lib (import
// library) or load KOPACpadPanel.dll dynamically with LoadLibrary.
//
// All string parameters are wide-character (UTF-16).  All functions must be
// called from the thread that owns the panel window (UI thread / STA).
//
// KOPACpad — modern Notepad clone with login authentication.
// KOPAC branding from the KOPAC GALLERY Win32 reference.

#ifndef KOPAC_PAD_PANEL_H
#define KOPAC_PAD_PANEL_H

#include <windows.h>

#ifdef KOPAC_PAD_PANEL_STATIC
#define KP_API
#elif defined(KOPAC_PAD_PANEL_EXPORTS)
#define KP_API __declspec(dllexport)
#else
#define KP_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C"
{
#endif

// ---- Forward declarations ----

struct KPTheme;
struct KPNotify;
typedef void(CALLBACK *KPNOTIFYPROC)(const KPNotify *notify);

// ---- Authentication ----

/// Sets the expected username/password pair for login. Call before showing the
/// login dialog. Pass NULL/empty for either to disable login (allow all).
KP_API BOOL KPSetCredentials(const wchar_t *user, const wchar_t *pass);

/// Returns TRUE if a user has been authenticated in this process.
KP_API BOOL KPAuthenticated(void);

/// The signed-in identity: a local user name, or an email address for Gmail
/// sign-in. Every document the process creates is stamped with it as author.
/// LoginDialogProc sets it; a host that signs users in itself calls
/// KPSetCurrentUser before creating panels.
KP_API BOOL KPSetCurrentUser(const wchar_t *user);

/// Copies the signed-in identity. If buf is NULL, returns the required length.
KP_API int KPGetCurrentUserW(wchar_t *buf, int bufLen);

// ---- Creation / destruction ----

/// Loads msftedit.dll and registers the panel window classes. Call it once per
/// process before CreateKOPACpadPanel; repeated calls are cheap and safe.
/// Panels created through the static library initialize themselves on first use.
KP_API BOOL InitializeKOPACpadPanel(HINSTANCE hInstance);

/// Returns the panel HWND, or NULL on failure.
///
///   hParent    -- host window that will contain the panel
///   rc         -- initial position/size in parent client coords
///                 (pass NULL or {0,0,0,0} to fill parent's client area)
///   id         -- child window ID (for WM_COMMAND routing)
///   notifyProc -- optional callback for editor events (may be NULL)
///   userData   -- opaque pointer passed back to notifyProc
KP_API HWND CreateKOPACpadPanel(HWND hParent, const RECT *rc, int id, KPNOTIFYPROC notifyProc,
                                void *userData);

/// Creation flags for CreateKOPACpadPanelEx.
///   KP_PANEL_PERSIST_SETTINGS -- load the user's settings (theme, accent, font,
///   wrap, zoom, spelling, toolbar, status bar, opening files) from
///   HKCU\Software\KOPACpad at creation and save every change back, the way
///   Notepad remembers its settings. Only the standalone application sets it;
///   embedded panels leave settings to their host.
#define KP_PANEL_PERSIST_SETTINGS 0x0001

/// CreateKOPACpadPanel with creation flags. CreateKOPACpadPanel is this call
/// with flags == 0.
KP_API HWND CreateKOPACpadPanelEx(HWND hParent, const RECT *rc, int id, KPNOTIFYPROC notifyProc,
                                  void *userData, DWORD flags);

/// Asks the user about every tab with unsaved changes (Save / Don't save /
/// Cancel), exactly as closing Notepad does. Returns TRUE when the host may
/// destroy the panel, FALSE when the user cancelled. Call it from the host's
/// WM_CLOSE before DestroyKOPACpadPanel.
KP_API BOOL QueryCloseKOPACpadPanel(HWND hPanel);

/// Destroy a panel and free all its resources.
/// Safe to call on an already-destroyed HWND (returns FALSE).
KP_API BOOL DestroyKOPACpadPanel(HWND hPanel);

/// Resize / reposition a panel within its parent. Child controls are laid out
/// again; rc is in parent client coordinates.
KP_API BOOL ResizeKOPACpadPanel(HWND hPanel, const RECT *rc);

// ---- Content I/O ----

/// Get the full text of the active tab.
/// If buf is NULL, returns the required length (excluding null terminator).
/// Otherwise copies up to bufLen-1 characters and returns the actual length.
KP_API int GetTextW(HWND hPanel, wchar_t *buf, int bufLen);

/// Replace the entire content of the active tab.
KP_API BOOL SetTextW(HWND hPanel, const wchar_t *text);

/// Get the text length (character count) of the active tab.
KP_API int GetTextLengthW(HWND hPanel);

/// Get the selected text of the active tab.
/// If buf is NULL, returns the required length.
KP_API int GetSelectedTextW(HWND hPanel, wchar_t *buf, int bufLen);

/// Replace the current selection (or insert at cursor if none).
KP_API BOOL SetSelectedTextW(HWND hPanel, const wchar_t *text);

// ---- Tab management ----

/// Number of open tabs.
KP_API int GetTabCount(HWND hPanel);

/// Index of the active tab (0-based), or -1 if none.
KP_API int GetActiveTab(HWND hPanel);

/// Switch to tab at index. Returns TRUE on success.
KP_API BOOL SetActiveTab(HWND hPanel, int index);

/// Open a file into a new tab. If path is NULL, creates an empty tab.
/// Returns the new tab index, or -1 on failure.
KP_API int OpenDocument(HWND hPanel, const wchar_t *path);

/// Close a tab. If promptSave is TRUE and the tab has unsaved changes,
/// shows a confirmation dialog parented to the host.
/// Returns TRUE if the tab was closed.
KP_API BOOL CloseTab(HWND hPanel, int index, BOOL promptSave);

/// Get the file path of the tab at index.
/// Returns the string length (excluding null), or 0 if no path / invalid index.
/// If buf is NULL, returns the required length.
KP_API int GetTabFilePathW(HWND hPanel, int index, wchar_t *buf, int bufLen);

/// Get the display title of the tab at index.
/// If buf is NULL, returns the required length.
KP_API int GetTabTitleW(HWND hPanel, int index, wchar_t *buf, int bufLen);

/// Check whether the tab at index has unsaved modifications.
KP_API BOOL IsTabModified(HWND hPanel, int index);

/// Save the tab at index. If saveAs is TRUE, shows a Save dialog.
KP_API BOOL SaveTab(HWND hPanel, int index, BOOL saveAs);

/// Who created the document in the tab at index, from its authorship stamp
/// (an NTFS stream "<file>:KOPACpad.Author" written on every save). Returns 0
/// when the creator is unknown. If buf is NULL, returns the required length.
KP_API int GetTabCreatorW(HWND hPanel, int index, wchar_t *buf, int bufLen);

// ---- Theme ----

/// Built-in palette selectors. KP_THEME_SYSTEM resolves against the Windows app
/// theme each time the palette is applied; a host that wants live updates should
/// forward WM_SETTINGCHANGE (lParam == L"ImmersiveColorSet") to the panel.
#define KP_THEME_SYSTEM 0
#define KP_THEME_LIGHT 1
#define KP_THEME_DARK 2

/// Colour set used by the panel chrome and the Rich Edit surface.
/// All values are COLORREF (0x00BBGGRR).
typedef struct KPTheme
{
    COLORREF bgApp;      // editor surface and window background
    COLORREF bgPanel;    // tab strip, toolbar host, status bar
    COLORREF bgCard;     // active tab and inline input background
    COLORREF bgBtn;      // chip button face
    COLORREF bgBtnHi;    // pressed chip and hovered tab
    COLORREF border;     // strong border and focused outline
    COLORREF borderSoft; // separators inside the chrome
    COLORREF textHi;     // primary text and active icons
    COLORREF textMid;    // tab labels and idle icons
    COLORREF textLow;    // disabled text and placeholders
    COLORREF accent;     // active tab underline and menu checks
    COLORREF selBg;      // editor selection
    COLORREF iconIdle;   // toolbar icon at rest
    COLORREF iconActive; // toolbar icon under the pointer
} KPTheme;

/// Apply a custom palette. Pass NULL to restore the palette of the current theme
/// mode. The struct is copied, so the pointer may be released on return.
KP_API BOOL SetTheme(HWND hPanel, const KPTheme *theme);

/// Copy the panel's current palette into outTheme.
KP_API BOOL GetTheme(HWND hPanel, KPTheme *outTheme);

/// Select a built-in palette. Returns FALSE for an unknown mode.
/// Panels start in KP_THEME_DARK so hosts that never call this keep the original
/// appearance; the standalone application selects KP_THEME_SYSTEM.
KP_API BOOL SetThemeMode(HWND hPanel, int mode);

/// Returns KP_THEME_SYSTEM, KP_THEME_LIGHT, or KP_THEME_DARK.
KP_API int GetThemeMode(HWND hPanel);

/// Accent colours. Each has a dark and a light tuning, so every accent works
/// with every theme mode. Sky is the KOPAC brand colour and the default.
#define KP_ACCENT_SKY 0
#define KP_ACCENT_RED 1
#define KP_ACCENT_BLUE 2
#define KP_ACCENT_TEAL 3
#define KP_ACCENT_GREEN 4
#define KP_ACCENT_AMBER 5
#define KP_ACCENT_ORANGE 6
#define KP_ACCENT_PINK 7
#define KP_ACCENT_VIOLET 8
#define KP_ACCENT_GRAPHITE 9
#define KP_ACCENT_COUNT 10

/// Select the accent used by the built-in palettes. Returns FALSE for an index
/// outside 0..KP_ACCENT_COUNT-1. A custom palette from SetTheme is replaced by
/// the built-in palette of the current mode in the new accent.
KP_API BOOL SetAccentColor(HWND hPanel, int accent);
KP_API int GetAccentColor(HWND hPanel);

// ---- Font ----

/// Replace the editor font. Pass NULL to restore the default Segoe UI 11pt.
/// The LOGFONTW is copied; lfHeight is interpreted in device units.
KP_API BOOL SetFontW(HWND hPanel, const LOGFONTW *logFont);

/// Copy the current editor font into outLogFont.
KP_API BOOL GetFontW(HWND hPanel, LOGFONTW *outLogFont);

// ---- View settings ----

/// Word wrap applies to the active tab and to tabs opened afterwards.
KP_API BOOL SetWordWrap(HWND hPanel, BOOL wrap);
KP_API BOOL GetWordWrap(HWND hPanel);

/// Zoom is clamped to 30..500 percent and applies to the active tab.
KP_API BOOL SetZoom(HWND hPanel, int percent);
KP_API int GetZoom(HWND hPanel);

KP_API BOOL SetStatusBarVisible(HWND hPanel, BOOL visible);
KP_API BOOL GetStatusBarVisible(HWND hPanel);

/// The toolbar lives in a child host window owned by the panel, so hiding it
/// also reclaims its layout space.
KP_API BOOL SetToolbarVisible(HWND hPanel, BOOL visible);
KP_API BOOL GetToolbarVisible(HWND hPanel);

// ---- Spelling ----

/// Spell check underlines misspelled words; autocorrect fixes common typing
/// mistakes as you type. Both use the Windows spelling service through Rich
/// Edit and apply to every tab. Both are on by default, as in Notepad.
KP_API BOOL SetSpellCheck(HWND hPanel, BOOL enabled);
KP_API BOOL GetSpellCheck(HWND hPanel);
KP_API BOOL SetAutoCorrect(HWND hPanel, BOOL enabled);
KP_API BOOL GetAutoCorrect(HWND hPanel);

// ---- Read-only / lock mode ----

/// Read-only applies to every open tab and to tabs opened afterwards. Editing
/// commands and toolbar buttons are disabled while it is set.
KP_API BOOL SetReadOnly(HWND hPanel, BOOL readOnly);
KP_API BOOL GetReadOnly(HWND hPanel);

// ---- Notifications ----

#define KP_NOTIFY_CONTENT_CHANGED 1
#define KP_NOTIFY_TAB_CHANGED 2
#define KP_NOTIFY_TAB_OPENED 3
#define KP_NOTIFY_TAB_CLOSED 4
#define KP_NOTIFY_FILE_SAVED 5
#define KP_NOTIFY_MODIFIED_CHANGED 6
#define KP_NOTIFY_ZOOM_CHANGED 7
#define KP_NOTIFY_FOCUS_CHANGED 8
#define KP_NOTIFY_THEME_CHANGED 9
/// The user chose Exit or Close window (Ctrl+Shift+W). A host that owns the
/// top-level window closes it; the panel does not destroy itself.
#define KP_NOTIFY_CLOSE_REQUESTED 10

typedef struct KPNotify
{
    HWND hPanel;
    int instanceId;
    UINT code;
    int tabIndex;
    void *userData;
} KPNotify;

/// Change the notification callback at runtime.
KP_API BOOL SetNotifyProc(HWND hPanel, KPNOTIFYPROC proc, void *userData);

// ---- Keyboard accelerator coordination ----

typedef struct KPAccel
{
    int cmd;
    WORD virtKey;
    WORD key;
} KPAccel;

/// Get the panel's accelerator list. The host merges these into its own table.
/// If outAccels is NULL, returns the total count.
KP_API int GetAccelerators(KPAccel *outAccels, int maxCount);

/// Tell the panel to stop handling the listed command IDs.
/// The host should call this for shortcuts it wants to own (e.g. IDM_SAVE).
KP_API void SetSuppressedShortcuts(HWND hPanel, const int *cmdIds, int count);

// ---- Login dialog ----

/// Dialog procedure for the KOPACpad sign-in dialog (IDD_LOGIN): a local
/// account on this PC, a new local account, or Sign in with Google or Microsoft.
/// Local accounts checked with "Remember me on this PC" are offered again the
/// next time the dialog opens. Returns IDOK once someone is signed in;
/// KPGetCurrentUserW then names them.
KP_API INT_PTR CALLBACK LoginDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam);

// ---- Command IDs (for accelerator coordination) ---

#define KP_CMD_NEW 2001
#define KP_CMD_OPEN 2002
#define KP_CMD_SAVE 2003
#define KP_CMD_SAVEAS 2004
#define KP_CMD_EXIT 2005
#define KP_CMD_NEW_WINDOW 2006
#define KP_CMD_PAGE_SETUP 2007
#define KP_CMD_PRINT 2008
#define KP_CMD_SAVE_ALL 2009
#define KP_CMD_UNDO 2010
#define KP_CMD_REDO 2011
#define KP_CMD_CUT 2012
#define KP_CMD_COPY 2013
#define KP_CMD_PASTE 2014
#define KP_CMD_DELETE 2015
#define KP_CMD_SELECTALL 2016
#define KP_CMD_DATETIME 2017
#define KP_CMD_FIND 2020
#define KP_CMD_REPLACE 2021
#define KP_CMD_FINDNEXT 2022
#define KP_CMD_FIND_PREV 2023
#define KP_CMD_GOTO 2024
#define KP_CMD_WRAP 2030
#define KP_CMD_FONT 2031
#define KP_CMD_ZOOM_IN 2032
#define KP_CMD_ZOOM_OUT 2033
#define KP_CMD_ZOOM_RESET 2034
#define KP_CMD_STATUS 2040
#define KP_CMD_TOOLBAR 2041
#define KP_CMD_SPELLCHECK 2042
#define KP_CMD_AUTOCORRECT 2043
#define KP_CMD_OPEN_IN_TAB 2044
#define KP_CMD_OPEN_IN_WINDOW 2045
#define KP_CMD_THEME_SYSTEM 2060
#define KP_CMD_THEME_LIGHT 2061
#define KP_CMD_THEME_DARK 2062
#define KP_CMD_HELP 2070
#define KP_CMD_CLOSE_TAB 2080
#define KP_CMD_CLOSE_WINDOW 2081
#define KP_CMD_DOC_INFO 2082
#define KP_CMD_SIGN_OUT 2083
/// KP_CMD_ACCENT_FIRST + KP_ACCENT_* selects that accent.
#define KP_CMD_ACCENT_FIRST 2090

#ifdef __cplusplus
}
#endif

#endif
