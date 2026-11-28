# KOPACpad

A native Win32 editor for Windows 10 and 11: every element of Microsoft Notepad,
plus tabs, a themed menu, a dockable toolbar and an embeddable editor panel.
C++20 on the Windows SDK — no UI framework, no runtime to install.

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078d4)
![Language](https://img.shields.io/badge/C%2B%2B-20-00599c)
![License](https://img.shields.io/badge/license-MIT-green)

![KOPACpad: two tabs open, the toolbar above them and the status bar below](docs/images/editor.png)

## Highlights

- **Notepad, element by element.** Every command and every visible element is
  there; [docs/NOTEPAD_PARITY.md](docs/NOTEPAD_PARITY.md) tracks them one by one.
- **Tabs and windows.** `Ctrl+T` opens a tab, `Ctrl+N` a window. Tabs carry a dirty
  dot, a close button and a context menu; unfinished work is never lost silently.
- **Three ways in.** *Sign in with Google*, *Sign in with Microsoft* (a personal
  Microsoft account, the kind Notepad asks for) or a local account whose password
  is kept only as a salted PBKDF2 hash. The two web sign-ins never see a password
  and leave no token behind.
- **Authorship.** Every saved file records who created and last edited it, in an
  NTFS alternate data stream — the text itself is untouched and still opens
  anywhere.
- **One design.** Ten accents, light and dark themes, per-monitor DPI, and a brand
  mark recoloured along with the chrome.
- **Embeddable.** The whole editor is a panel with a C API
  ([KOPACpadPanel.h](KOPACpadPanel.h)) for hosting it in another window.
- **Self-contained.** `msftedit.dll` ships with Windows; there is nothing else to
  download and no third-party code to audit.

## Screenshots

<p align="center">
  <img src="docs/images/sign-in.png" width="330" alt="The KOPACpad sign-in dialog">
</p>

The sign-in dialog draws its own chrome — brand mark, both web sign-ins, the
local-account path — and offers remembered accounts in the user-name field.

## Notepad parity

Every command and every visible element of Windows Notepad is present. See
[docs/NOTEPAD_PARITY.md](docs/NOTEPAD_PARITY.md) for the element-by-element table.

| Notepad element | KOPACpad |
| --- | --- |
| File: New tab, New window, Open, Save, Save as, Page setup, Print, Exit | yes |
| Edit: Undo, Redo, Cut, Copy, Paste, Delete, Select all, Time/Date | yes |
| Edit: Find, Find next, Find previous, Replace, Go to | yes |
| Format: Word wrap, Font | yes |
| View: Zoom in / out / restore, Status bar | yes |
| Help: Help, About | yes |
| Tab strip with close buttons, dirty dot, `+` button, tab context menu | yes |
| Status bar: `Ln, Col`, zoom, line ending, encoding | yes |
| Drag and drop files, unsaved-changes prompt, per-monitor DPI, dark mode | yes |

## Build

Requirements: Visual Studio 2022 or newer with **Desktop development with C++**,
Windows 10 SDK 10.0.19041 or later.

Open `KOPACpad.slnx`, choose `x64` / `Release`, press **F5**.

Command line:

```bat
msbuild KOPACpad.vcxproj -p:Configuration=Release -p:Platform=x64
```

The output is `x64\Release\KOPACpad.exe` (static panel build). To build the panel
as a DLL for embedding, define `KOPAC_PAD_PANEL_EXPORTS` and link the import
library — see [KOPACpadPanel.h](KOPACpadPanel.h).

## Keyboard shortcuts

| Shortcut | Command | Shortcut | Command |
| --- | --- | --- | --- |
| `Ctrl+N` | New window | `Ctrl+T` | New tab |
| `Ctrl+O` | Open | `Ctrl+S` | Save |
| `Ctrl+Shift+S` | Save as | `Ctrl+P` | Print |
| `Ctrl+Z` | Undo | `Ctrl+Y` | Redo |
| `Ctrl+X/C/V` | Cut / Copy / Paste | `Ctrl+A` | Select all |
| `Ctrl+F` | Find | `Ctrl+H` | Replace |
| `F3` / `Shift+F3` | Find next / previous | `Ctrl+G` | Go to line |
| `Ctrl+W` | Close tab | `Ctrl+Tab` | Next tab |
| `Ctrl+Shift+W` | Close window | `Ctrl+Alt+S` | Save all |
| `Ctrl+Plus` / `Ctrl+Minus` | Zoom in / out | `Ctrl+0` | Restore zoom |
| `F5` | Time / date | `F2` | Rename tab |
| `F1` | Help | | |

## Brand

The identity is a bold faceted, bevelled sky-blue K on black with the `копач`
wordmark (`res/kopac-logo.png`). It drives the whole interface, not just the icon:

| Surface | Branding |
| --- | --- |
| Icon (window, taskbar, Explorer) | seven sizes, cropped to the mark |
| Dark palette | near-black surface, sky accent `#38BDF8` |
| Light palette | cool paper surface, deep sky accent `#0284C7` |
| Sign-in, Go To, About, Help | painted from the palette, owner-drawn buttons |
| About and sign-in | badge artwork, version from `kAppVersion` |

### Colours

Settings › Colour offers ten accents. Each has a dark and a light tuning, so every
accent works with the Light, Dark and system themes; the chrome takes a faint tint
of the chosen accent. The KOPAC logo in the sign-in and About dialogs and the
title-bar and taskbar icon are recoloured to the chosen accent as soon as it is
picked.

| Accent | Dark theme | Light theme |
| --- | --- | --- |
| Sky (default) | `#38BDF8` | `#0284C7` |
| Red | `#E5484D` | `#B91C26` |
| Blue | `#608CFF` | `#2563EB` |
| Teal | `#2DD4BF` | `#0D8076` |
| Green | `#4ADE80` | `#15803D` |
| Amber | `#FBBF24` | `#A16207` |
| Orange | `#FB923C` | `#C2410C` |
| Pink | `#F472B6` | `#BE185D` |
| Violet | `#A78BFA` | `#6D28D9` |
| Graphite | `#B0B8C4` | `#475569` |

Assets are generated, not hand-edited:

```bat
powershell -ExecutionPolicy Bypass -File tools\make-logo.ps1
powershell -ExecutionPolicy Bypass -File tools\make-brand-assets.ps1 -Source KOPACpad\Development\res\kopac-logo.png
```

The first draws `res/kopac-logo.png` from geometry; the second writes
`res/kopacpad.ico` (16–256 px) and `res/kopac-badge.bmp` (the badge on the dialog
surface).

## Files

```
KOPACpad.slnx              solution
KOPACpad.vcxproj           project, Win32 links and manifest
KOPACpadMain.cpp           standalone frame and message loop
KOPACpadPanel.h            public C API for embedding the editor
KOPACpadPanel.cpp          panel: tabs, toolbar, menus, search, printing
Theme/Theme.h/.cpp         palette, DPI scaling, DWM and visual-style calls
Theme/Brand.h/.cpp         logo, badge and icon recoloured to the accent
Auth/Auth.h/.cpp           local accounts (PBKDF2), Google and Microsoft accounts
OAuth/OAuth.h/.cpp         Sign in with Google or Microsoft: browser, loopback, PKCE
Encoding/Encoding.h/.cpp   text encodings: detection, conversion, the menu catalogue
app.rc, resource.h         icon, sign-in dialog, Go To dialog
res/kopacpad.ico           application icon, seven sizes
res/kopac-badge.bmp        badge artwork for the About and sign-in dialogs
res/kopac-logo.png         full-resolution brand image (K mark and wordmark)
pch.h / pch.cpp            precompiled header
docs/                      conventions, architecture, parity checklist
```

## Settings

The standalone application remembers its settings between runs under
`HKCU\Software\KOPACpad`, as Notepad does: app theme, colour, font, word wrap,
zoom, spell check, autocorrect, opening files in a new tab or window, status bar,
and the toolbar's position and size. Files passed on the command line
(`KOPACpad.exe notes.txt`) open in tabs.

## Sign-in

Every start of `KOPACpad.exe` opens the sign-in dialog. There are three ways
in:

- **Sign in with Google.** Your web browser opens Google's account chooser,
  the same page desktop apps such as Claude use. Pick an account; the browser
  tab says you can return, and KOPACpad is signed in as that Gmail address.
  KOPACpad never sees the Google password.
- **Sign in with Microsoft.** The same round trip against Microsoft's sign-in
  page, and the same kind of account Notepad asks for when it opens its AI
  features: a personal Microsoft account. KOPACpad never sees that password
  either, and keeps no token afterwards.
- **Local account.** Choose *Create a local account*, pick a user name or your
  email address and a password of at least 8 characters, and you are signed in. Next time, sign in
  with the same pair and *Continue*. Accounts are kept in
  `%APPDATA%\KOPACpad\accounts.txt`; passwords are stored only as salted
  PBKDF2-SHA256 hashes.

### Setting up Sign in with Google (once)

Google only answers apps that are registered, so the first time someone needs a
client ID from the Google Cloud console:

1. Open <https://console.cloud.google.com/>, sign in, and create a project
   named `KOPACpad`.
2. Go to **APIs & Services › OAuth consent screen** (shown as *Google Auth
   Platform* in newer consoles). Choose **External**, app name `KOPACpad`, your
   email as the support and developer contact, and save. Under **Audience**, add
   the Gmail addresses that may sign in as **test users** (or publish the app).
3. Go to **Clients** (or **Credentials › Create credentials › OAuth client
   ID**), choose application type **Desktop app**, name it `KOPACpad`, and
   create it.
4. Copy the **Client ID** (ends in `.apps.googleusercontent.com`) and the
   **Client secret**.
5. In KOPACpad's sign-in window choose **Sign-in setup...**, paste both into
   the Google section and press **Save Google**. They are stored in Windows
   Credential Manager under `KOPACpad/GoogleOAuth`, never in a file or in the
   repository.

Only the `openid email profile` scopes are requested, so Google needs no app
review. The redirect goes to `http://127.0.0.1:<free port>`, which Desktop app
clients allow without configuration.

### Setting up Sign in with Microsoft (once)

Microsoft answers only registered apps too. Like Notepad's own sign-in, the
`consumers` endpoint is used, so the account has to be a personal Microsoft
account:

1. Open <https://portal.azure.com/> and go to **Microsoft Entra ID › App
   registrations › New registration**.
2. Name it `KOPACpad`, choose **Personal Microsoft accounts only** under
   supported account types, and register.
3. Under **Authentication › Add a platform**, choose **Mobile and desktop
   applications** and add `http://localhost` and `http://127.0.0.1`. Both are
   loopback; Microsoft ignores the port for them, so the free port KOPACpad
   picks is accepted, and the app binds `127.0.0.1` like it does for Google.
4. Copy the **Application (client) ID** from the app's overview page. A desktop
   app is a public client: there is no secret, and none is stored or sent.
5. In KOPACpad's sign-in window choose **Sign-in setup...**, paste the ID into
   the Microsoft section and press **Save Microsoft**. It is stored in Windows
   Credential Manager under `KOPACpad/MicrosoftOAuth`.

Only the `openid profile email` scopes are requested, and no token is kept, so
there is nothing to refresh or revoke on this PC.

The title bar shows who is signed in, and *Sign out* in the menu returns to the
sign-in dialog.

## Document authorship

Every document records who created it. A new tab is created by the signed-in
user; when it is saved, KOPACpad writes an NTFS alternate data stream
`<file>:KOPACpad.Author` next to the text with `Created-By`, `Created-At`,
`Modified-By` and `Modified-At`. The text itself is not changed, so the file still
opens anywhere. The status bar shows *Created by ...*, and *File › Document
info...* lists the full record. To read it outside KOPACpad:

```powershell
Get-Content notes.txt -Stream KOPACpad.Author
```

Files made elsewhere show *Creator unknown* until they are saved as a new file.
The stream lives on NTFS only: copying a file to a FAT drive, a zip or an email
attachment drops it.

## License

MIT — see [LICENSE](LICENSE). Third-party components: none, see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
