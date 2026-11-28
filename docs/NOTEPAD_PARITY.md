# Microsoft Notepad parity

Element-by-element comparison against Windows 11 Notepad. "Where" names the
implementation in this repository.

## File

| Element | Shortcut | Where | State |
| --- | --- | --- | --- |
| New tab | `Ctrl+T` | `DoNewTab` | done |
| New window | `Ctrl+N` | `DoNewWindow` | done |
| Open… | `Ctrl+O` | `DoOpen` (multi-select) | done |
| Save | `Ctrl+S` | `DoSave(false)` | done |
| Save as… | `Ctrl+Shift+S` | `DoSave(true)` | done |
| Save all | `Ctrl+Alt+S` | `DoSaveAll` | done |
| Page setup… | — | `DoPageSetup` (`PageSetupDlgW`) | done |
| Print… | `Ctrl+P` | `DoPrint` (`PrintDlgW` + `EM_FORMATRANGE`) | done |
| Close tab | `Ctrl+W` | `IDM_CLOSE_TAB` → `CloseDoc` | done |
| Close window | `Ctrl+Shift+W` | `IDM_CLOSE_WINDOW` → `KP_NOTIFY_CLOSE_REQUESTED` | done |
| Exit | `Alt+F4` | `IDM_EXIT` → `KP_NOTIFY_CLOSE_REQUESTED` → frame `WM_CLOSE` | done |
| Unsaved-changes prompt (tab, window, exit) | — | `ConfirmSaveDoc`, `QueryCloseKOPACpadPanel` | done |
| Open files from the command line | — | `OpenCommandLineFiles` | done |

## Edit

| Element | Shortcut | Where | State |
| --- | --- | --- | --- |
| Undo | `Ctrl+Z` | `EM_UNDO` | done |
| Redo | `Ctrl+Y` | `EM_REDO` | done |
| Cut | `Ctrl+X` | `WM_CUT` | done |
| Copy | `Ctrl+C` | `WM_COPY` | done |
| Paste | `Ctrl+V` | `WM_PASTE` | done |
| Delete | `Del` | `EM_REPLACESEL` | done |
| Find… | `Ctrl+F` | `ShowSearch(open, false)` | done |
| Find next | `F3` | `FindNext(forward)` | done |
| Find previous | `Shift+F3` | `FindNext(backward)` | done |
| Replace… | `Ctrl+H` | `ShowSearch(open, true)` | done |
| Go to… | `Ctrl+G` | `DoGoTo` (`IDD_GOTO`) | done |
| Select all | `Ctrl+A` | `EM_SETSEL 0,-1` | done |
| Time/Date | `F5` | `IDM_DATETIME` | done |

## Format

| Element | Where | State |
| --- | --- | --- |
| Word wrap (toggle) | `ApplyWordWrap` | done |
| Font… (`ChooseFontW`) | `IDM_FONT` → `ApplyEditorFont` | done |

## View

| Element | Shortcut | Where | State |
| --- | --- | --- | --- |
| Zoom in | `Ctrl+Plus` | `ApplyZoom` (+10 %) | done |
| Zoom out | `Ctrl+Minus` | `ApplyZoom` (−10 %) | done |
| Restore default zoom | `Ctrl+0` | `ApplyZoom` (100 %) | done |
| Status bar (toggle) | — | `IDM_STATUS` | done |
| Toolbar (toggle, dock, size) | — | `IDM_TOOLBAR`, tab-free dock menu | extra |

## Settings

Notepad's Settings page, reached from the menu's Settings cascade.

| Element | Where | State |
| --- | --- | --- |
| App theme: Light / Dark / Use system setting | `IDM_THEME_*`, `SetThemeMode` | done |
| Colour (10 accents, each tuned for dark and light) | `IDM_ACCENT_FIRST`, `SetAccentColor`, `Theme::GetPalette(dark, accent)` | extra |
| Font family, style and size | `IDM_FONT` (`ChooseFontW`) | done |
| Word wrap | `IDM_WRAP` | done |
| Spell check | `IDM_SPELLCHECK`, `ApplyProofing` (`IMF_SPELLCHECKING`) | done |
| Autocorrect | `IDM_AUTOCORRECT`, `ApplyProofing` (`IMF_TKBAUTOCORRECTION`) | done |
| Opening files: new tab / new window | `IDM_OPEN_IN_TAB`, `IDM_OPEN_IN_WINDOW`, `LaunchWindow` | done |
| Settings remembered between runs | `KP_PANEL_PERSIST_SETTINGS`, `LoadAppSettings` | done |

## Help

| Element | Shortcut | Where | State |
| --- | --- | --- | --- |
| Help / keyboard reference | `F1` | `DoHelp` | done |
| About | — | `IDM_ABOUT` | done |

## Window and editor chrome

| Element | Where | State |
| --- | --- | --- |
| Tab strip with one tab per document | `PaintTabs`, `LayoutTabs` | done |
| Tab close button | `HitTestTab` + `CloseDoc` | done |
| New-tab `+` button in the strip | `tabNewBtnRect` | done |
| Dirty indicator (filled dot) | `Document::Title` | done |
| Inline tab rename (`F2`) | `BeginRenameTab`, `RenameEditProc` | done |
| Tab context menu | `ShowTabMenu` | done |
| Status bar `Ln, Col` | `PaintStatusBar` | done |
| Status bar zoom percentage | `PaintStatusBar` | done |
| Status bar line-ending label | `PaintStatusBar` (`Windows (CRLF)` / `Unix (LF)` / `Macintosh (CR)`) | done |
| Status bar encoding label | `PaintStatusBar` (`EncodingShortName`: UTF-8, UTF-16 LE, Windows-1251, ...) | done |
| Find bar with match-case toggle | `PaintSearchBar`, `IDC_SEARCH_CASE` | done |
| Replace row with Replace / Replace all | `ReplaceOne`, `ReplaceAll` | done |
| Drag and drop to open files | `DragAcceptFiles`, `WM_DROPFILES` | done |
| Per-monitor DPI, font and layout scaling | `EnableDpiAwareness`, `ScaleMetric` | done |
| System / Light / Dark theme | `Theme/Theme.cpp`, `SetThemeMode` | done |
| Encoding-preserving save | `ReadFileText` / `WriteFileText` | done |
| Choose encoding (save, reopen, defaults) | File > Encoding, File > Reopen with encoding, Settings > Encoding (`BuildEncodingPage`) | done |
| Warn before a lossy save | `DoSave` with `EncodesLosslessly` | done |

## Deliberate differences

| Notepad behaviour | KOPACpad | Reason |
| --- | --- | --- |
| Session restore of unsaved tabs after restart ("Opening Notepad" setting) | Not implemented | Requires a background autosave store; KOPACpad keeps classic explicit-save semantics so no buffer is written without the user asking. |
| Recent files list | Not implemented | Notepad keeps a recent-files history; KOPACpad writes no file history to the registry. |
| Markdown formatting toggle | Not implemented | KOPACpad is a plain-text editor; formatting would change the file format it writes. |
| Spell check suggestions on right-click | Underline only | Misspellings are underlined; the editor does not yet offer a replacement list on right-click. |
| Copilot / Rewrite / Summarize | Not implemented | Cloud AI features; this project ships no network code and no service dependency. |
| "Send feedback" link | Replaced by local Help | There is no feedback endpoint for this project. |
| Tabs reordered by dragging | Not implemented | Not a Notepad feature; tab order stays creation order. |
| Single-instance tab sharing | Each process has its own window | `Ctrl+N` opens a new process window, matching Notepad. |

## Extras beyond Notepad

- Dockable toolbar (top, bottom, left, right, floating) with three sizes.
- Themed popup menu with cascading pages that open to the right and keyboard
  navigation, themed search bar, themed status bar.
- Logo and app icon recoloured live to the selected accent.
- Embeddable C API with notifications and accelerator coordination.
- Sign-in at every start: Sign in with Google or Microsoft (browser, the same
  personal Microsoft account Notepad asks for), or a local account, with
  remembered accounts offered as a quick choice.
- Document authorship stamp (creator and last editor) and File › Document info.
- Tab reveal-in-Explorer and copy-full-path actions.
