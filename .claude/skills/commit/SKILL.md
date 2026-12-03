---
name: commit
description: Commit the current change in the exact AGENTS.md commit style (never pushes)
argument-hint: [issue number this closes, or a hint for the subject]
---
Commit the current change. Context: $ARGUMENTS

Only run this when the user asked for a commit. The style is in AGENTS.md
[Commits](../../../AGENTS.md#commits) and [For coding agents](../../../AGENTS.md#for-coding-agents);
follow it exactly.

1. Inspect the change with `git status --short`, `git diff --stat` and `git diff --cached --stat`.
   If something is already staged, commit only that. Otherwise commit the working-tree change.
2. Split it up:
   - `i18n/*.ts` changes go in their own commit, `chore(i18n): <what>`, after the code commit. If
     the change adds no strings but the build rewrote `i18n/`, run `git checkout -- i18n` instead.
   - Unrelated changes (formatting, a second fix) go in separate commits. Ask if you're unsure
     which files belong together.
   - Never stage `CHANGELOG.md`, `.qm` files, build output or personal files under `.claude/`
     (except `.claude/skills/`).
3. Write the subject: `<type>(<optional scope>): <summary>`, with type one of `feat fix perf refactor
   docs test chore ci`. At most 10 words after the prefix, imperative, lowercase, no trailing
   period. Add ` closes #N` for an issue fix, or `(#N)` to only reference it.
4. Commit with a single `-m` and no body and no trailers: no `Co-Authored-By`, no "Generated with".
   Stage files by name (`git add <paths>`), not `git add -A`.
5. Show `git log --oneline -n <commits made>`. Never push, tag or amend unless asked.
