---
name: i18n
description: Refresh the translation catalogues after string changes and commit them separately
argument-hint: [language file to translate, e.g. drift_de.ts]
---
Update translations. Optional language: $ARGUMENTS

1. Make sure every new user-visible string is translatable: `qsTr()` in QML, `tr()` or
   `QCoreApplication::translate()` in C++. Use literals, because lupdate misses non-literal `tr()`
   arguments.
2. Regenerate the catalogues: `cmake --build build --target update_translations`. This needs an
   lupdate with QML support; CMake warns when it has none, and a run without it strips the QML strings.
3. Review it: `python3 scripts/dev/i18n_diff.py` (vs HEAD, or `--ref`) prints the strings added
   and removed per catalogue, and how many translated strings were lost.
   - Removed strings whose context moved (for example code moved to a new controller) lose their
     translations. Carry them over to the new context.
   - Exit 1 with `QML STRINGS STRIPPED` means lupdate had no QML parser. Run `git checkout -- i18n`
     and use a Qt build that has it.
4. Translating a language (only if asked): `python3 scripts/i18n_helper.py rank` shows coverage.
   `prepare <file>` writes JSON chunks of untranslated strings to `/tmp`. Fill in a
   `"translation"` per item and run `apply -t <chunk.json> <file>`, then `finish <file>` to
   validate it and copy it back into `i18n/`.
5. Commit the catalogues separately from the code, after it: `chore(i18n): <what>`
   (see [Commits](../../../AGENTS.md#commits)). Never commit `.qm` files.
6. `/test` with filter `Translations` checks that the committed catalogues are current.
