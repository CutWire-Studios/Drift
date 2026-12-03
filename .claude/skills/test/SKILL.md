---
name: test
description: Run the ctest suite the way CI does (Xvfb, never offscreen)
argument-hint: [ctest -R regex, e.g. EditorState]
---
Run the tests. Filter: $ARGUMENTS (if empty, run all of them). Below, `<filter>` is that regex.

1. Build every target first, tests included (`DRIFT_BUILD_TESTS` is on by default):
   `cmake --build build -j "$(python3 scripts/dev/jobs.py)"`. The dev preset's build step only
   builds `drift`, so run `cmake --build build-dev ...` for that tree.
2. Run them serially (the suites share test-mode app-data state, so not `ctest -j`):
   - with a display: `ctest --test-dir build --output-on-failure [-R "<filter>"]`
   - headless, as CI does:
     `QT_QPA_PLATFORM=xcb xvfb-run -a -s "-screen 0 1280x1024x24" ctest --test-dir build --output-on-failure [-R "<filter>"]`
   Never use `QT_QPA_PLATFORM=offscreen`: it has no OpenGL context, so the compositor tests compare
   against a null frame. If `xvfb-run` is missing, ask the user to install it.
3. The `Translations` test regenerates the catalogues. Afterwards, run `python3 scripts/dev/i18n_diff.py`
   and, unless you meant to change strings, `git checkout -- i18n`.
4. For each failure, quote the `FAIL!` / `QFATAL` lines with the test function name. Check whether
   it also fails on `main` before blaming your change (`git stash`, rebuild, rerun that test only).
   If it is already broken on main, say so rather than working around it.
5. Report: passed or failed per suite, and any SKIP lines that matter (GL or ONNX tests skip
   without a display or a runtime).
