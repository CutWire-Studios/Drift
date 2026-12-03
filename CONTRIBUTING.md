# Contributing to Drift

Thanks for taking the time to help. This is a short guide to the process. The engineering rules,
design decisions and gotchas live in **[AGENTS.md](AGENTS.md)**. Read it before writing code,
whether you are a person or a coding agent.

## Before you start

- For anything larger than a bug fix, open an issue first so the approach can be agreed on before
  you write the code. A rejected PR is a waste of your evening, not just ours.
- Blank issues are disabled. Use one of the [issue templates](.github/ISSUE_TEMPLATE); for bugs,
  include the output of the in-app debug info popup.
- One logical change per pull request. Unrelated fixes belong in their own PR.

## Building and testing

Setup, dependencies and platform notes are in [docs/BUILDING.md](docs/BUILDING.md). Presets, test
commands (including headless runs) and QML smoke loads are in [AGENTS.md](AGENTS.md#build-and-test).

## Pull requests

- Read [AGENTS.md](AGENTS.md) first. Its rules, code style and [commit style](AGENTS.md#commits)
  apply to every PR.
- The full test suite must pass. If a test is already broken on `main`, say so in the PR rather
  than working around it.
- **Effect or transition PRs must say whether the effect needs an engine change**, and if so, which
  change. Effects that don't need one belong in
  [Drift-Addons](https://github.com/CutWire-Studios/Drift-Addons)
  ([details](AGENTS.md#rules-you-must-follow)).
- New UI components come with a QML preview fixture
  ([details](AGENTS.md#qml-previews-and-smoke-tests)). If one is not possible, say why.
- Don't update `CHANGELOG.md`. Maintainers write it at release time.

## Use of AI

AI-assisted work is welcome, within limits. The point of these rules is that a human is
accountable for everything that lands in the repository.

**Allowed:**

- Submitting AI-generated or AI-assisted code.

**Prohibited:**

- Automating commits or pull requests with AI. A human must drive the submission.
- Writing commit messages with AI.
- Using AI to open issues, discussions, or comments.

**Required:** any AI-generated code must be reviewed by you *before* it is committed. You are
submitting it as your own work, and you are expected to be able to explain and defend every line of
it in review.

Note that AI-generated commit messages are typically accompanied by a `Co-Authored-By` trailer for
the AI tool — that trailer is a sign the rules above were not followed, so remove such trailers and
write the message yourself.

## Licence

Drift is GPL-3.0. By contributing, you agree that your contributions are licensed under the same
terms. Do not submit code you do not have the right to relicense — including code copied from
projects under an incompatible licence.
