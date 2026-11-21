# KOPAC Win32 C++ conventions

KOPACpad follows the KOPAC GALLERY Win32 reference: one native Win32 API per
concern, no UI framework, no wrapper library, no hidden runtime. Every control is
a real window class (`EDIT`, `BUTTON`, `MSFTEDIT_CLASS`, `RICHEDIT50W`), and every
custom surface is painted with GDI through `WM_PAINT`.

The gallery is a catalogue of focused API patterns. A pattern from the reference
is a starting point, never a finished control: it still needs its headers, SDK
version, manifest entry, initialization, lifetime management, and error checking
before it belongs in this project.

## Source layout

- One public header plus one implementation file per module.
- `#pragma once` at the top; `"pch.h"` first in every `.cpp`; then the module
  header; then standard-library headers.
- A module that owns more than one file gets its own directory: `Theme/Theme.h`,
  `Theme/Theme.cpp`.
- The panel lives at the repository root because `KOPACpadPanel.h` is the
  published embedding contract.
- Register every new file in `KOPACpad.vcxproj` **and**
  `KOPACpad.vcxproj.filters`.

## Naming

| Kind | Rule | Example |
| --- | --- | --- |
| Types | `PascalCase` | `KOPACpadInstance` |
| Public functions | `PascalCase` | `CreateKOPACpadPanel` |
| Parameters, locals | `camelCase` | `hParent`, `tabIndex` |
| Members | `m_` prefix | `m_hEdit` |
| Process globals | `g_` prefix | `g_hInst` |
| File statics | `s_` prefix | `s_accelerators` |
| Named constants | `k` prefix | `kDefaultWidth` |
| Public C boundary | `KP_` prefix | `KP_CMD_SAVE` |
| Internal commands | `IDM_` prefix | `IDM_FIND_PREV` |

## Win32 rules

1. **Unicode only.** Use `W`-suffixed APIs and UTF-16 strings. No `A` variants,
   no `TCHAR`.
2. **DPI.** Express layout in 96-DPI units and convert with `ScaleMetric(value,
   dpi)`. Font sizes are points and use `MulDiv(size, dpi, 72)`. Never hard-code a
   pixel size that will not scale.
3. **Ownership.** Every handle is owned or borrowed, and the comment or the type
   says which. An owning wrapper is non-copyable, movable, and `Reset()` destroys
   what it owns. A borrowed handle is never destroyed.
4. **GDI discipline.** Create brushes and fonts per theme change, select them with
   `SelectObject`, restore the previous object, then `DeleteObject`. Double-buffer
   with `CreateCompatibleDC` + `CreateCompatibleBitmap` and always delete both.
5. **Theming.** All colours come from `Theme/Theme.h`. No `RGB()` literal belongs
   in a paint function. Read the palette at paint time; never cache a brush across
   a theme change.
6. **Messages.** Handle the message you own and return 0; fall through with
   `DefWindowProcW` otherwise. Do not swallow messages the default procedure
   needs.
7. **Dialogs.** Parent every `MessageBoxW`, `OPENFILENAMEW`, `CHOOSEFONTW`,
   `PrintDlgW`, and `PageSetupDlgW` to the correct owner: the panel itself in
   standalone mode, the host window when embedded.
8. **Errors.** Validate at the public boundary. Return `bool` for success,
   `-1`/`0`/`NULL` where the API convention requires it, and check every `HRESULT`
   and every GDI handle.
9. **Accessibility.** Keep the tab order meaningful, send `NotifyWinEvent` for
   focus changes on custom-drawn surfaces, and never rely on colour alone to carry
   meaning.
10. **Localization.** Load user-visible strings from resources when a translation
    is expected; do not concatenate sentences at runtime.

## Comments

Write comments for public contracts, ownership and lifetime, required parent
message handling, units, and non-obvious Win32 behaviour. Do not narrate each
statement.

```cpp
// EM_SETBKGNDCOLOR takes the colour in lParam; wParam must be zero.
SendMessageW(inst->hEdit, EM_SETBKGNDCOLOR, 0, inst->theme.BgApp);
```

Never write:

```cpp
} // Close the current block.
return TRUE; // Report success.
```

Use `///` above public types and APIs. Use `// ---- Section ----` headings for
substantial implementation sections. Do not use `// =====` banners.

## Adding a module

1. `Module/Module.h` — public contract only: enums, structs, `///`-documented
   declarations. No implementation details.
2. `Module/Module.cpp` — `"pch.h"`, then `"Module/Module.h"`, then
   `// ---- Name ----` sections.
3. Keep the module free of dependencies on `KOPACpadPanel.h`; convert types at the
   boundary.
4. Register both files in the project and its filters.
5. Build `Debug|x64` and `Release|x64` with no warnings.
6. Document the module in `docs/ARCHITECTURE.md`.

## Build integration

- Link system libraries through the project settings (`comctl32.lib`,
  `comdlg32.lib`, `shell32.lib`, `dwmapi.lib`, `uxtheme.lib`, `ws2_32.lib`,
  `winhttp.lib`, `bcrypt.lib`). Never use
  `#pragma comment(lib, ...)`.
- Declare Common Controls v6 in the project manifest, not with a pragma.
- Request the `ICC_*` flags before creating a common control.
- Set `LanguageStandard` to `stdcpp20` and keep `ConformanceMode` on.

## Review checklist

- [ ] Builds in `Debug|x64` and `Release|x64` with no warnings.
- [ ] No new `RGB()` outside `Theme/`.
- [ ] Every owned handle destroyed on every exit path.
- [ ] Layout correct at 100 %, 150 %, and 200 % scaling.
- [ ] Light and dark palettes both readable.
- [ ] New command added to the menu, the accelerator table, and
      `docs/NOTEPAD_PARITY.md`.
- [ ] No build output or editor state committed.
