---
name: pre-pr
description: Check a branch against the repo rules before opening a PR and draft its description
argument-hint: [base ref, default origin/main]
---
Check the current branch before a PR. Base: $ARGUMENTS (if empty, `origin/main`, else `main`). Report a checklist;
fix nothing without asking.

1. Scope: run `git log --oneline <base>..HEAD` and `git diff --stat <base>...HEAD`. There must be
   one logical change with no unrelated edits.
2. Mechanical checks: `python3 scripts/dev/pre_pr.py --base <base>`. It prints a PASS/WARN/FAIL
   checklist and exits 1 on FAIL. It covers:
   - commit subjects ([Commits](../../../AGENTS.md#commits)) and i18n in its own commit
   - a stale search index or `docs/theming-tokens.md`
   - `CHANGELOG.md` or `.qm` files touched
   - new components without a `_Preview.qml`
   - colour literals added in QML
   - arrays or objects held in QML `property var`
   - added effect files
   It doesn't fix anything. Review each WARN by hand: the `property var` check is a heuristic
   (see [Rules](../../../AGENTS.md#rules-you-must-follow)), and a colour literal can be legitimate
   data (an effect parameter default).
3. Tests: run `/test`.
4. UI: run `python3 scripts/dev/previews.py --changed <base> --theme both`, then `/smoke-load`.
5. Effects: if `pre_pr.py` lists effect files, or the diff touches `src/engine/packages/`, the PR
   must say whether it is an engine change or belongs in Drift-Addons, and why.
6. Output the checklist (pass, fail or n/a, with evidence), then a draft PR description: what
   changed, why, how it was tested, the effect case if relevant, and `Closes #N`. Don't open the PR.
