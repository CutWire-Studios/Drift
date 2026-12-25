---
name: build
description: Build drift with the dev preset, using a -j chosen from free memory
argument-hint: [target, default drift]
---
Build target: $ARGUMENTS (if empty, `drift`). Stop once it builds.

1. Configure if `build-dev/` does not exist yet: `cmake --preset dev` (clang, Ninja, Debug,
   QML cachegen off; Linux only). Use `--preset dev-gcc` without clang. On other platforms, or if
   you already have a `build/`, use `cmake -B build -DCMAKE_BUILD_TYPE=Debug` and `build/` below.
   Check the configure output for `Drift linker: mold` (or `lld`) and a `Drift ccache:` line. If
   either is missing, ask the user to install them (`sudo apt install mold ccache`, or the distro's
   packages), then clear the cached result with
   `cmake -U 'DRIFT_LINKER_HAS_*' -U DRIFT_CCACHE_PROGRAM <build-dir>`.
2. Build with a memory-safe job count (`scripts/dev/jobs.py` prints about 2 GB of free memory per
   job, capped at the CPU count; an unbounded `-j` runs out of memory and looks like a compiler error):
   - the app only: `cmake --build --preset dev -j "$(python3 scripts/dev/jobs.py)"`
   - another target or everything, tests included:
     `cmake --build build-dev -j "$(python3 scripts/dev/jobs.py)" [--target <name>]`
   A full build takes a while, so run it in the background.
3. On failure, show the first real error (`error:` / `undefined reference`), not the tail of the
   log. Fix it, then rebuild.
4. If the build rewrote `i18n/*.ts` and you did not change any strings, run `git checkout -- i18n`.
5. Report that it built. Don't launch the app or take screenshots unless asked; use
   `/qml-preview` or `/smoke-load` for QML changes.

See AGENTS.md, [Build and test](../../../AGENTS.md#build-and-test).
