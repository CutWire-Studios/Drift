---
paths:
  - "CMakeLists.txt"
  - "cmake/**"
  - "flake.nix"
---

# CMake and dependencies

- Don't add a dependency (FetchContent, Qt module, system library, Python package) without
  agreeing it first. Prefer what is already in the tree.
- A new FetchContent dependency also needs an entry in `flake.nix`, or `nix build` breaks.
- Qt floor is 6.11 (`find_package(Qt6 6.11 ...)`). QML must not use types newer than the CI Qt pin.
- Changes to `CMakeLists.txt`, `AppController.h` or other widely included headers recompile most of
  the tree. Skip a full build for trivial changes.
