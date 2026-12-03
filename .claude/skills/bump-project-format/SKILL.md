---
name: bump-project-format
description: Change the saved project format, with a version bump, a load-time migration and tests
argument-hint: <what changes in the saved data>
---
Change the project format for: $ARGUMENTS

Bump the format only when old files would load wrong without a migration. A new optional key
that defaults correctly when it's missing needs no bump. Say which case this is before you start.

1. Coordinate: only one branch at a time may take a format number. Check `kCurrentVersion` on
   `main` and on any open PR branches that touch `src/core/project/Project.h`, and take the next
   free number.
2. Bump `Project::kCurrentVersion` in `src/core/project/Project.h`. `Project::toJson` writes it,
   and `Project::fromJson` refuses files with a higher number.
3. Write the data in `toJson` and read it in `fromJson` (`src/core/project/Project.cpp`, or the
   clip/track serializers under `src/core/project/`). Keep the reader tolerant of a missing key.
4. Add the migration in `fromJson`, next to the existing `if (version < N) { ... }` blocks, as a
   named function (for example `migrateClipLayoutTo31`). It converts old data in memory. The file
   on disk is only rewritten when the user saves. Don't add compatibility shims elsewhere.
5. Project folders (`src/core/project/folder/`): if the new data is a clip key, check whether
   `ProjectFormat.h` `sidecarGroups()` and `ProjectSchema.cpp` need it, so folder projects round-trip.
6. Tests in `tests/tst_core.cpp`:
   - update the pinned `QCOMPARE(drift::Project::kCurrentVersion, <N>)`
   - add a test that loads a version-(N-1) JSON and checks the migrated values (see
     `model3dPoseMigratesToTransform`)
   - add a save/load round-trip test for the new data
   Run `/build`, then `/test` with filter `Core|ProjectFolder|EditorState`.
7. If MCP ops expose the data, keep their schemas stable (see `/add-mcp-tool`). Say in the PR
   (or commit subject) which format number the change takes.
