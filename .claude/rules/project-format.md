---
paths:
  - "src/core/project/**"
  - "src/engine/project/**"
---

# Project format

A project is saved as many small JSON parts, each with a `$type` and that type's own `$version`.
The design is in [docs/save-format.md](../../docs/save-format.md); the code is `src/core/project/parts/`,
shared by `.drift` files (`SaveParts.h`) and project folders (`folder/ProjectFolder.h`).

- **To change saved data, bump the version of the part type it is in** (`PartTypes.cpp`), with a
  migration step from the version before and a fixture in `tests/data/save-format/`. Use the
  `bump-project-format` skill.
- `Project::kCurrentVersion` is frozen at 57. It is the version of the old single JSON document;
  never bump it, and never extend the importer for it (`migrateToV49`, the version branches of
  `Project::fromDoc`, `OldFolderLayout.cpp`).
- Every clip key is either a core key or in exactly one feature (`clipCoreKeys()`, `clipFeatures()`).
  A new `Clip` member goes into the Glaze meta and into one of them; the `SaveParts` test fails otherwise.
- Any change to what is written is a version bump, a new key too: a reader of the same version is
  strict and drops a part with a key it does not know. Keep `$minReader` only when an older Drift that
  skips the new keys still shows something sensible.
- Never drop what a load could not read. Pass `LoadedParts::preserved` (or `JoinResult::preserved`) on
  to the next save.
- Don't add other backward-compatibility layers. Parallel branches must agree on who bumps a part type.
