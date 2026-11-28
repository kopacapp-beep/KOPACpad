# Architecture

## Layers

```
KOPACpadMain.cpp          standalone frame, logo, message loop, login gate
        |
KOPACpadPanel.h           public C API (embedding contract)
        |
KOPACpadPanel.cpp         panel window: tabs, toolbar, menu, search, printing
        |
Theme/Theme.cpp           palettes, DPI metrics, DWM and uxtheme calls
        |
Win32 / Rich Edit 4.1     EDIT, BUTTON, MSFTEDIT_CLASS, GDI, commdlg
```

The panel never depends on the frame. The frame creates one panel and forwards
`WM_SIZE`, `WM_SETTINGCHANGE`, and `WM_NOTIFY`.

## Panel instance

All per-editor state lives in `KOPACpadInstance`, stored in `GWLP_USERDATA` of the
panel window, so several panels can coexist in one process. Only three things stay
process-global: the instance handle, the registered window classes, and the
`msftedit.dll` module handle.

Each open tab is a `Document` that owns its own Rich Edit child window plus its
own zoom, word-wrap, read-only, encoding, and line-ending state. The instance
keeps an alias set (`hEdit`, `currentFile`, `zoom`, ...) pointing at the active
document, refreshed by `SyncFromActive` / `SyncToActive`.

## Children owned by the panel

| Child | Class | Purpose |
| --- | --- | --- |
| `hEdit` (per document) | `RICHEDIT50W` | text surface, undo stack, find/replace |
| `hToolbarHost` | `KOPACpadToolbar` | dock host for the icon buttons |
| `hTbBtns[10]` | `BUTTON` (owner-draw) | menu, new, open, save, undo, redo, find, zoom, wrap |
| `hSearchFind`, `hSearchRepl` | `EDIT` | find / replace fields |
| `hSearchNext`, `hSearchPrev`, `hSearchClose`, `hSearchCase`, `hSearchReplOne`, `hSearchReplAll` | `BUTTON` (owner-draw) | search bar actions |
| `hRenameEdit` | `EDIT` | inline tab rename |
| menu popup | `KOPACpadMenu` | themed menu window |

Everything above is created in `InitInstance` or `CreateDoc`, destroyed in
`WM_DESTROY`, and repainted from the instance's current `ThemePalette`.

## Layout

`UpdateLayout` computes four rects from the client area and the DPI:
`tabBarRect`, `searchRect`, `statusRect`, and `editRect`. The toolbar sits outside
that set because it lives in its own child window and can dock top, bottom, left,
right, or float. `MoveWindow` positions the children; `InvalidateRect` repaints the
custom chrome.

## Themes and accents

`Theme::GetPalette(dark, accent)` builds every palette from two neutral bases
(near-black and paper) and one of ten accents. Each accent carries a dark and a
light tuning; the surfaces take a faint tint of it and the selection colour is
mixed from it. The panel stores the mode and the accent index, so switching
either rebuilds the palette and repaints once (`RefreshTheme`).

## Brand artwork

`Theme/Brand.cpp` recolours the KOPAC artwork, which is drawn in Sky, to any
accent: hue and saturation move to the accent, mid-tones take its lightness,
black and the highlights stay put. The panel tints the badge bitmap for each
branded dialog; the standalone frame tints its title-bar and taskbar icon on
every `KP_NOTIFY_THEME_CHANGED`. The logo sits on black, so both use the
accent's dark tuning.

## Menus

`RunThemedMenu` keeps a stack of `MenuLevel`s, one popup window each. A row
marked `submenu` opens the page its builder returns as the next level, beside
the row: to the right, or flipped left when the monitor's work area ends.
Cascades are `WS_EX_NOACTIVATE` and answer `WM_MOUSEACTIVATE` with
`MA_NOACTIVATE`, so the root level keeps focus and its `WM_KILLFOCUS` still
closes the whole menu on an outside click. Keys go to the root and act on the
deepest level.

## Settings

The standalone frame creates its panel with `KP_PANEL_PERSIST_SETTINGS`.
`LoadAppSettings` reads `HKCU\Software\KOPACpad` before the first document is
created, and each setting is written back when it changes. Embedded panels
created without the flag never touch the registry.

## Painting

Every custom surface (panel chrome, toolbar host, themed menu, owner-drawn
buttons) is composed in a `MemoryCanvas` and copied to the screen in one
`BitBlt`. Custom windows return 1 from `WM_ERASEBKGND`, and owner-drawn buttons
are subclassed to do the same. `UpdateLayout` moves all panel children in one
`DeferWindowPos` batch, and `RefreshTheme` suspends drawing with `WM_SETREDRAW`
while it restyles the editors.

## Command flow

```
keyboard / toolbar / menu
        |
DispatchCommand(inst, hWnd, cmd)
        |
  file ops, edit ops, find, view, theme, print, go to, help
        |
FireNotify(inst, KP_NOTIFY_*, tabIndex)   -> host callback or WM_NOTIFY
```

`IDM_*` values are aliases of the public `KP_CMD_*` values, so a host can suppress
a shortcut with `SetSuppressedShortcuts` using the same numbers it reads from
`GetAccelerators`.

## Text encoding

`Encoding/` owns conversion. A `TextEncoding` is a Windows code page plus a BOM
flag; UTF-16 and UTF-32 are converted by hand, every other code page through
`MultiByteToWideChar` / `WideCharToMultiByte`. `DetectEncoding` checks, in
order, byte order marks, BOM-less UTF-16, strict UTF-8, then the system ANSI
code page. The defaults live in `HKCU\Software\KOPACpad` as `EncodingOpen`
(`auto` or a key such as `1251`) and `EncodingNew` (such as `65001+bom`).

`ReadFileText` stores the result on the `Document` as `TextEncoding` and also
classifies the dominant line ending as CRLF, LF, or CR. Rich Edit always holds CRLF internally; `WriteFileText`
converts back to the recorded ending and encoding, so a round trip through the
editor does not rewrite the file.

## Printing

`DoPageSetup` collects margins in thousandths of an inch with `PageSetupDlgW`.
`DoPrint` obtains a printer DC with `PrintDlgW`, then loops measure (`fRender =
FALSE`) and render (`fRender = TRUE`) passes through `EM_FORMATRANGE`, drawing a
file-name header and a page-number footer on each page.

## Sign-in

`KOPACpadMain.cpp` shows `IDD_LOGIN` before any window exists. The dialogs live
in the panel (they share its painted dialog style); the logic lives in two
modules that do not depend on the panel:

| Module | Owns |
| --- | --- |
| `Auth/` | the account list in `%APPDATA%\KOPACpad\accounts.txt` (local accounts as PBKDF2-HMAC-SHA256 hashes through CNG, Google and Microsoft accounts as first and last sign-in) |
| `OAuth/` | the installed-app flow shared by both providers: system browser on the account page, one-shot listener on `127.0.0.1:<free port>`, PKCE S256 and `state`, code redeemed over WinHTTP at `oauth2.googleapis.com/token` or `login.microsoftonline.com/consumers/oauth2/v2.0/token`; Google's client ID and secret come from Credential Manager (`KOPACpad/GoogleOAuth`), Microsoft's public client ID from `KOPACpad/MicrosoftOAuth` |

Remembered accounts keep their name in `%APPDATA%\KOPACpad\remembered.txt`
(most recently used first, at most eight) and their password in Windows
Credential Manager under `KOPACpad/Account/<name>`, encrypted for the Windows
account that saved it; neither file holds a readable password. The sign-in
dialog lists the names in its user name field, fills the saved password of the
most recent one so a return visit is one Enter press, and writes or removes the
entry when *Remember me on this PC* is checked or cleared on a successful
sign-in.

Microsoft sign-in mirrors Notepad's own gate: the `consumers` tenant of the
v2.0 endpoint, so only personal Microsoft accounts are accepted, a public
client with no secret, and the address taken from `email` or
`preferred_username`. Nothing is stored on the device but the account record,
because no token is kept (`openid profile email`, never `offline_access`).

The ID token comes straight from the provider's token endpoint over verified
TLS, so its claims are read without a signature check (OpenID Connect Core
3.1.3.7); issuer, audience and the address are still checked (`email_verified`
for Google, the MSA tenant for Microsoft). The browser round trip blocks, so
the sign-in dialog runs it on a worker thread that posts `WM_APP_SIGNIN_DONE`
back; closing the dialog sets a cancel flag the listener polls. The signed-in
name is process-global (`KPGetCurrentUserW`) and becomes the author of every
document.

## Authorship

`Document` carries `createdBy/At` and `modifiedBy/At`. New documents take the
signed-in user; opened files read the stream `<file>:KOPACpad.Author`. `DoSave`
writes the text, then rewrites the stream. A file the save creates gets the
current user as creator; an existing file keeps the creator its stamp names.

## Threading

Single-threaded apartment. Every API call must come from the thread that owns the
panel window. A host that needs to push text from a worker posts a `WM_USER`
message and touches the panel only from its `WndProc`.

## Invariants

- The panel owns its children; the host owns the panel window and must call
  `DestroyKOPACpadPanel` before destroying its own window.
- A callback must not destroy the panel from inside the notification; post a
  message instead.
- `inst->hEdit` always points at the active document or is `nullptr`.
- At least one document exists whenever a panel exists.
- Brushes are recreated on every theme change and never cached across one.
