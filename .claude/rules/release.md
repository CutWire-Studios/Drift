---
paths:
  - "CMakeLists.txt"
  - "packaging/arch/PKGBUILD"
  - "flake.nix"
  - "flatpak/org.cutwire.Drift.metainfo.xml"
  - "CHANGELOG.md"
  - ".github/workflows/release.yml"
  - "scripts/extract_release_notes.py"
---

# Releasing (maintainers)

The version is in several places, and `release.yml` ("Verify release readiness") fails if they
disagree. Bump all of them together, then grep the repo for the old version:
`CMakeLists.txt` `project(Drift VERSION x.y.z)`, `packaging/arch/PKGBUILD` `pkgver`,
`flake.nix` `version`, a new `<release>` with notes in `flatpak/org.cutwire.Drift.metainfo.xml`
(`scripts/extract_release_notes.py` reads it), and "Last released version" in `CHANGELOG.md`.
The Android `versionCode` comes from the CMake version (major*10000 + minor*100 + patch).

Outside a release, don't edit `CHANGELOG.md`. It is written at release time.

## Release branches

Every `vX.Y.Z` tag is cut from `release/X.Y`, never from `main`. `release.yml` fails when the
tagged commit is not on that branch. `main` stays the development trunk and feeds the nightlies.

- A minor release starts by creating `release/X.Y` from `main`. A ruleset on `release/*`
  requires a PR with a green `CTest` and blocks force-pushes and deletion.
- Patch releases on `release/X.Y` take only fixes. A fix merges into `main` first; a reviewer adds
  the `backport/X.Y` label, and the fix reaches the branch as a cherry-pick PR
  (`git cherry-pick -x`, title ending in `(backport #N)`). Only a fix for code that no longer
  exists on `main` goes straight to the release branch.
- Bump the version files and write the release notes on the release branch, then cherry-pick
  the notes commit to `main`.
- A release candidate is tagged `vX.Y.Z-rc.N` on the same branch, with the version files already
  at X.Y.Z and its `<release>` notes in the metainfo. `release.yml` publishes it as a GitHub
  pre-release (the in-app updater skips those) and skips the store builds, the Homebrew tap and
  the `latest` Docker tag. Its packages carry X.Y.Z, so an RC build reports the final version.
