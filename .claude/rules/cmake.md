---
paths:
  - "CMakeLists.txt"
  - "cmake/**"
  - "flake.nix"
  - "vcpkg.json"
  - "vcpkg-configuration.json"
---

# CMake and dependencies

- Don't add a dependency (FetchContent, Qt module, system library, Python package) without
  agreeing it first. Prefer what is already in the tree.
- A new FetchContent dependency also needs an entry in `flake.nix`, or `nix build` breaks, and
  must be declared through `drift_pinned_fetch_args` with a line in `third_party/sources.lock`.
  Any other download (CI, `third_party/*.sh`) goes through `third_party/fetch-pinned.sh`.
- `vcpkg.json` is only one way to get a library: Flatpak, Arch, Nix and Docker never use vcpkg.
  A package added there still needs its `find_package` or pkg-config path and distro packages.
- Qt floor is 6.11 (`find_package(Qt6 6.11 ...)`). QML must not use types newer than the CI Qt pin.
- Changes to `CMakeLists.txt`, `AppController.h` or other widely included headers recompile most of
  the tree. Skip a full build for trivial changes.
