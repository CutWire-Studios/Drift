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
