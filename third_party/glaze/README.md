# Glaze

Header-only JSON library with compile-time reflection. Drift's typed JSON (`src/core/base/Json.h`,
MCP args, stores, the project format) is built on it.

- Upstream: https://github.com/stephenberry/glaze
- Tag: `v9.1.0`
- Commit: `43b175e7446862b84ed07b2e5f5138433777680e`
- License: MIT (see `LICENSE`)

Only `include/` is vendored. It is in-tree rather than fetched so Flatpak, Nix and other offline
builds need no network at configure time. To update: replace `include/` and `LICENSE` from the
tagged release, then bump the tag and commit recorded above.

Glaze needs C++23 and, on MSVC, `/Zc:preprocessor` (set on `driftcore` in `CMakeLists.txt`).
Upstream only tests MSVC from Visual Studio 2026 (14.50), so the Windows CI jobs run on the
`windows-2025-vs2026` and `windows-11-vs2026-arm` images.
