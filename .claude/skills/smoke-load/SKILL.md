---
name: smoke-load
description: Load the full editor offscreen with a throwaway profile and catch QML errors
argument-hint: [project file to open]
---
Smoke-load the whole editor to catch QML errors that a green build and ctest miss.

1. Build first if the binary is older than your QML changes (`/build`).
2. Run `python3 scripts/dev/smoke_load.py $ARGUMENTS`. It uses `--build-dir`, or else `build-dev/`
   and then `build/`. It starts drift offscreen with a throwaway profile (Quick Setup marked
   done), lets it run for 30 s (`--timeout`), stops it and greps the log. `--copy-config`
   starts from your own settings instead, and `--keep` keeps the log. Add `--json` for
   machine-readable output.
3. Read the status (exit 0 for `ok` and `known-segv`, 1 otherwise):
   - `ok`: the editor loaded (offscreen it logs `PreviewItem`) with no QML errors.
   - `qml-errors`: every listed `.qml:` line is a bug, including undefined properties and
     binding loops. "X is not a type" for a C++ type means a missing `qmlRegisterType` call in
     `src/app/main.cpp`.
   - `known-segv`: SIGSEGV under offscreen, the known crash in `TimelineTrackItem::updatePaintNode`.
     It is not your bug unless a rerun with `--keep` shows a new stack.
   - `not-loaded`: the editor never came up (an early error, or the crash window). Rerun with
     `--keep` and read the log.
   - `crash-<SIGNAL>`: a real crash. Investigate.
4. Fix the errors in the files you touched, rebuild and rerun. List pre-existing errors you
   didn't cause separately; don't fix them silently.

For single components, use `/qml-preview` instead.
