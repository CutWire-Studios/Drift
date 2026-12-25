# earcut.hpp

Header-only polygon triangulator used by Drift's extruded 3D text (`src/engine/render3d/text/TextMesh.cpp`).

- Upstream: https://github.com/mapbox/earcut.hpp
- Tag: `v2.2.4`
- License: ISC (see `LICENSE`)

Vendored in-tree like cgltf, so Flatpak, Nix and offline builds need nothing at configure time. To
update: replace `mapbox/earcut.hpp` and `LICENSE` from the tagged release and bump the tag above.
