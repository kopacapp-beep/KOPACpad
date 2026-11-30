# Changelog

All notable changes are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.8.3] - 2026-11-30

### Documentation

- The README hero screenshot is cropped to the parts of the window that carry
  information, so the repository page no longer opens with a half-empty editor.
- The brand section no longer prints commands for the asset generators. Those
  scripts live with the build tooling outside this repository, so the paths in
  the README pointed at files a reader could not find.

## [1.8.2] - 2026-11-28

### Documentation

- The README opens with real screenshots of the editor and of the sign-in
  dialog, kept in `docs/images/`, followed by a short summary of what the app is
  and a quick start, so the repository page shows the product before it lists
  the details.

## [1.8.1] - 2026-11-28

### Fixed

- The submenu arrow in the File, Edit, View and Settings menus, and beside
  *Encoding* and *Reopen with encoding*, showed as two stray symbols. The glyph
  was written into the source as a raw character, and the project did not tell
  the compiler which encoding the sources use, so it was read as ANSI bytes and
  drawn as mojibake. It is now written as the `\u203A` escape it was meant to be.
- Sources are compiled with `/utf-8`, so any future non-ASCII text in a source
  file reaches the UI as the character that was typed, whatever the Windows
  code page of the machine that builds it. Menu and dialog text stays correct
  for every language.

## [1.8.0] - 2026-11-28

### Added

- *Sign in with Microsoft*, beside Google. It follows Notepad's own sign-in:
  Microsoft's v2.0 `consumers` endpoint in the system browser, so the account
  is a personal Microsoft account, and the address becomes the document author.
  The desktop client is public, so no secret is compiled in, stored or sent,
  and no token is kept after the sign-in.
- *Sign-in setup...* replaces *Google setup...* and holds both clients: Google's
  Desktop app ID and secret, and the Microsoft Application (client) ID from an
  Azure app registration with the *Mobile and desktop applications* platform.
  Each is saved on its own, in Windows Credential Manager.
- Microsoft accounts are recorded in `accounts.txt` as their own kind
  (`microsoft|<address>|<first sign-in>|<last sign-in>`), so Google and
  Microsoft addresses never overwrite each other.

## [1.7.0] - 2026-11-28

### Added

- *Remember me on this PC* on the sign-in and create-account dialogs. A
  remembered account's name is kept in `%APPDATA%\KOPACpad\remembered.txt` and
  its password in Windows Credential Manager, encrypted for the Windows account;
  the account file still holds only PBKDF2 hashes.
- The sign-in dialog offers remembered accounts in the user name field, fills
  the saved password for the most recent one, and signs it in with one Enter
  press. Choosing another entry fills its password too.
- Clearing *Remember me* and signing in forgets the account, and a remembered
  account that no longer exists is dropped from the list.

## [1.6.0] - 2026-11-21

### Added

- Every common text encoding, for opening and saving: UTF-8 with or without
  BOM, UTF-16 LE/BE with or without BOM, UTF-32 LE/BE, and the Windows, ISO-8859,
  DOS, Mac, KOI8 and East Asian code pages Windows can convert (Windows-1250 to
  1258, ISO-8859-1 to 15, KOI8-R/U, Shift-JIS, GBK, GB18030, Big5, EUC-KR and
  more), grouped by script in cascading menus.
- Settings > Encoding: *Open files as* (Auto-detect or a fixed encoding) and
  *Save new files as* (UTF-8 by default). Both are remembered.
- File > Encoding changes how the current tab is saved; File > Reopen with
  encoding reloads the file decoded another way, for a file that opened garbled.
- Auto-detect now recognises UTF-32 and BOM-less UTF-16, then strict UTF-8,
  then falls back to the system ANSI code page.
- Saving in a code page that cannot hold every character warns first and
  offers UTF-8 instead. Document info shows the encoding and line endings.

## [1.5.0] - 2026-11-21

### Changed

- The KOPAC logo follows the selected colour: the badge in the sign-in and About
  dialogs and the title-bar and taskbar icon are recoloured from the accent at
  run time, and the icon changes the moment a new colour is picked.
- The sign-in dialog opens in the colour saved last time instead of always Sky.
- Menu pages (File, Edit, View, Settings, Colour) open as cascades to the right
  of the row that opens them, or to the left near the right edge of the screen,
  instead of replacing the menu. The open row stays highlighted with an accent
  mark. Cascades open after the system menu delay, on click, or with Right.
- Menus can be driven from the keyboard: Up and Down move, Right or Enter opens
  a cascade, Left or Escape closes it, Enter runs a command.
- Menus stay inside the work area of the monitor they open on.
- The Google button reads *Sign in with Google*, as Google's branding asks.
  Google setup shows a placeholder client ID, and refuses it if saved. The menu
  shows the Google display name next to the address.
- Google setup requires the client secret as well as the client ID, because
  Google's token endpoint rejects Desktop app exchanges without it. A client
  saved earlier without a secret is reported before the browser opens.

### Fixed

- Two compiler warnings (an unused variable and an unhandled toolbar dock value).

## [1.4.1] - 2026-11-21

### Changed

- Local accounts accept an email address as the user name, as well as a plain
  name of 3 to 32 letters, digits, dots, dashes or underscores. Names are still
  matched without regard to case.

## [1.4.0] - 2026-11-21

### Changed

- Sign-in looks and works like other desktop apps: *Continue with Google* opens
  Google's account chooser in the web browser and returns to KOPACpad (OAuth
  installed-app flow with PKCE and a loopback redirect). KOPACpad never sees the
  Google password. Local accounts stay, below an "OR".
- *Google setup...* stores the Google Cloud "Desktop app" client ID and secret in
  Windows Credential Manager.

### Removed

- The emailed 6-digit code, the Email setup dialog, the Gmail app password and
  the SMTP module.

## [1.3.0] - 2026-11-21

### Added

- Sign-in at every start, with a local account (create one in the dialog; the
  password is kept only as a salted PBKDF2-SHA256 hash) or Gmail with a 6-digit
  code sent by email and confirmed in the app.
- Email setup for the sender Gmail account and its app password, stored in
  Windows Credential Manager. Codes are sent over TLS to `smtp.gmail.com:465`.
- Every document records its creator and last editor in an NTFS stream
  `<file>:KOPACpad.Author`, without changing the text. The status bar shows the
  creator; File › Document info lists the full record.
- The title bar names the signed-in user; Sign out returns to the sign-in dialog.
- Public API: `KPSetCurrentUser`, `KPGetCurrentUserW`, `GetTabCreatorW`,
  `KP_CMD_DOC_INFO`, `KP_CMD_SIGN_OUT`.

### Removed

- The `KOPAC_USER` / `KOPAC_PASS` environment switch: sign-in is no longer
  optional in the standalone application.

## [1.2.0] - 2026-11-21

### Added

- Sky-blue brand: a bold faceted, bevelled K with the `копач` wordmark, drawn
  from geometry by `tools/make-logo.ps1` and saved as `res/kopac-logo.png`; the
  icon and the dialog badge are regenerated from it.
- Ten accent colours (Sky, Red, Blue, Teal, Green, Amber, Orange, Pink, Violet,
  Graphite), each tuned for the dark and the light theme. Public API:
  `SetAccentColor`, `GetAccentColor`, `KP_ACCENT_*`, `KP_CMD_ACCENT_FIRST`.
- Notepad's Settings page: app theme, colour, font, word wrap, spell check,
  autocorrect, and opening files in a new tab or a new window.
- Settings are remembered between runs (`KP_PANEL_PERSIST_SETTINGS`,
  `CreateKOPACpadPanelEx`).
- Save all (`Ctrl+Alt+S`), Close tab (`Ctrl+W`), Close window
  (`Ctrl+Shift+W`), and `Ctrl+Shift+Tab` for the previous tab.
- Files named on the command line open in tabs.
- `QueryCloseKOPACpadPanel` and `KP_NOTIFY_CLOSE_REQUESTED` for hosts.

### Changed

- The main menu is split into File, Edit, View and Settings pages so it always
  fits on screen; the Colour page shows a swatch for every accent.
- Dialog buttons follow the chosen accent and pick dark text on light accents.

### Fixed

- Closing the window with unsaved changes now asks to save each changed tab;
  before, the window closed and the changes were lost.
- Typing now marks the tab as changed: Rich Edit change notifications were never
  enabled, so the dirty dot and the save prompt missed typed edits.
- File > Exit closes the standalone window; it previously did nothing.
- Shortcuts (Ctrl+O, Ctrl+S, Ctrl+F, Ctrl+H, F3, F5, ...) now work while typing in
  the editor, not only when the panel itself has focus. AltGr characters still
  type normally.
- Settings were never saved in the standalone application.

## [1.1.2] - 2026-11-21

### Fixed

- Toolbar and search buttons no longer flash on hover or click:
  owner-drawn faces are composed off-screen and the button background erase is
  suppressed.
- The themed menu, the toolbar host and the panel chrome paint through one
  off-screen buffer; the panel rebuilds only the invalid region, so the status
  bar no longer redraws the whole window on every keystroke.
- Window resizing moves the editor, toolbar and search bar in one batched
  update instead of child by child.
- Switching or closing a tab shows the next editor before the old one goes
  away, so the empty panel no longer blinks through.
- Theme changes apply with drawing suspended and land as one repaint.
- The frame background follows the panel colour, removing the white strip that
  flashed at the window edge while resizing in the dark theme.
- Toolbar buttons regain hover highlighting and their right-click menu, and fast
  repeated clicks (zoom, undo) are no longer swallowed as double-clicks.
- Search field brushes are created once per palette instead of on every repaint.

## [1.1.1] - 2026-11-21

### Changed

- Toolbar, tab and search icons are drawn as hairline strokes on a 16x16 grid
  (page, folder, disk, return arrows, magnifier) instead of Segoe Fluent font
  glyphs, so the chrome reads as a plain text editor. Every shape is generated
  in source; no third-party icon artwork is bundled.

## [1.1.0] - 2026-11-21

### Added

- KOPAC brand identity: the faceted red K as a seven-size icon, the badge with the
  `kopaу` wordmark, and a branded About dialog.
- Help dialog replacing the plain message box, with the full shortcut table.

### Changed

- Both palettes are brand palettes: near-black surface with a red accent in dark
  mode, warm paper with a deep red accent in light mode.
- Sign-in, Go To, About and Help dialogs are painted from the panel palette, with
  owner-drawn buttons, dark captions, and centred placement.
- The window and taskbar icons load their exact size from the multi-size `.ico`
  instead of scaling a single bitmap.

## [1.0.0] - 2026-11-21

First clean release.

### Added

- Full Microsoft Notepad command set: New tab, New window, Open, Save, Save as,
  Page setup, Print, Exit, Undo, Redo, Cut, Copy, Paste, Delete, Select all,
  Time/Date, Find, Find next, Find previous, Replace, Go to, Word wrap, Font,
  Zoom in/out/restore, Status bar, Help, About.
- Printing through `PrintDlgW` and `EM_FORMATRANGE`, with a file-name header and
  page-number footer; margins come from `PageSetupDlgW`.
- Go To Line dialog (`Ctrl+G`) and Find Previous (`Shift+F3`).
- Status bar fields matching Notepad: `Ln, Col`, zoom, line ending, encoding.
- Encoding and line-ending detection on load (UTF-8, UTF-8 with BOM, UTF-16 LE,
  UTF-16 BE, ANSI; CRLF, LF, CR) and lossless save in the same encoding.
- Drag and drop file opening, per-tab dirty indicator, tab context menu.
- Theme module with System/Light/Dark palettes and live `WM_SETTINGCHANGE`
  follow-up.
- Embeddable C API: creation, content I/O, tabs, theme, font, view settings,
  notifications, accelerator coordination.

### Changed

- The sign-in gate is now opt-in through `KOPAC_USER` / `KOPAC_PASS` instead of
  an always-on dialog.
- Fixed a resource-compiler failure caused by a missing SDK include in `app.rc`.

## [0.9.0] - 2026-10-19

- Initial panel extraction from the legacy Neage Notepad prototype.
