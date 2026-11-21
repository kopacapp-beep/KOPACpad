# Third-party notices

KOPACpad is an original work. A license audit of the repository found **no
bundled third-party source code, binaries, fonts, or assets**.

## Build and runtime dependencies

| Component | Role | License | Distributed? |
| --- | --- | --- | --- |
| Windows SDK headers and import libraries | Compile and link | Microsoft SDK license | No — installed with Visual Studio |
| `comctl32`, `comdlg32`, `shell32`, `dwmapi`, `uxtheme` | Windows system DLLs | Windows license | No — part of Windows |
| `msftedit.dll` (Rich Edit 4.1) | Editor control | Windows license | No — part of Windows |
| `res/kopacpad.ico` | Application icon | MIT, same as this project | Yes |

## Reference material not distributed

The KOPAC GALLERY Win32 offline HTML reference used while writing this project is
documentation only. It is not compiled, bundled, or redistributed, and none of its
code is copied into this repository. Its bundled Tailwind CSS build (MIT) never
enters the project tree.

## Code provenance

Every `.cpp` and `.h` file in this repository was written for KOPACpad. No file
carries a foreign copyright header, and no snippet was imported from another
project. Files that originated in the earlier Neage Notepad prototype belong to
the same author and were relicensed here under MIT.

## Fonts

The interface uses fonts installed with Windows (`Segoe UI`, `Segoe UI Variable`,
`Segoe Fluent Icons`, `Segoe MDL2 Assets`, `Consolas`). No font file is bundled.

## Verification

Run the audit at any time:

```powershell
.\tools\kopacpad.ps1 verify
```

It checks that `LICENSE` exists and has no placeholder text, that no build output
or editor state is tracked, and that the repository has no binary files outside
`res/`.
