# Contributing

## Ground rules

1. Read [docs/CONVENTIONS.md](docs/CONVENTIONS.md) before touching a source file.
2. Keep the Notepad parity list in [docs/NOTEPAD_PARITY.md](docs/NOTEPAD_PARITY.md)
   accurate when you add or change a command.
3. Build `Debug|x64` and `Release|x64` with no warnings before opening a pull
   request.
4. One logical change per commit. Describe why, not only what.

## Layout rules

- One public header plus one implementation file per module.
- A module that owns more than one file gets its own directory.
- `#pragma once`, then `"pch.h"`, then the module header, then standard headers.
- Register new `.cpp` and `.h` files in `KOPACpad.vcxproj` **and**
  `KOPACpad.vcxproj.filters`.
- Link system libraries through the project settings, never with
  `#pragma comment(lib, ...)`.

## Versioning

- `VERSION` holds the released version.
- `CHANGELOG.md` gets a section per release.
- Update both in the same commit that changes behaviour.

## Commit messages

```
area: short imperative summary

Why the change was needed, and what it affects.
```
