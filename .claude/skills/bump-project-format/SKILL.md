---
name: bump-project-format
description: Change the saved project format, with a part version bump, a migration and tests
argument-hint: <what changes in the saved data>
---
Change the project format for: $ARGUMENTS

A project is saved as parts, each type with its own version (`docs/save-format.md`,
`src/core/project/parts/`). Bump the type of the part that changes. Never bump
`Project::kCurrentVersion`: it is frozen, for old files only.

Any change to what is written needs a bump, a new optional key too: a reader of the same version is
strict, so without one an older Drift would call the part damaged.

1. Find the part type: the feature of a clip key is in `clipFeatures()` in
   `src/core/project/parts/PartTypes.cpp`; track, asset, project and the others have their own type.
   For a new clip key, add the member to `Clip`, to its Glaze meta in
   `src/core/project/ProjectJson.h`, and to one feature (or a new feature, whose version is 1).
   Say which type and version you take. Only one branch at a time may bump a type: check `main` and
   open PR branches that touch `PartTypes.cpp`.
2. In `buildTable()` set the type's `version` to N, and append the step from N-1 to `migrations`, as a
   named function on that part's JSON. It gets the whole part, for a feature
   `{"clips": {"<id>": {...}}}`. A new key that defaults correctly needs an empty step.
3. Decide `minReader`: leave it when an older Drift that skips what is new still shows something
   sensible; then the older Drift opens the part. Otherwise set it to N; then it skips a feature, and
   refuses the project for `project`, `track` and `sequence`.
4. Never change an existing migration step, the frozen fixtures, or the importer for formats up to 57.
5. Folders use the same code. Describe a new key in `src/core/project/folder/ProjectSchema.cpp`.
6. Tests in `tests/tst_saveparts.cpp`:
   - add the part as version N-1 wrote it to `tests/data/save-format/`, taken from a file saved
     before your change, and test that it loads with the migrated values
   - round-trip the new data
   Run `/build`, then `/test` with filter `SaveParts|Core|ProjectFolder|EditorState`.
7. If MCP ops expose the data, keep their schemas stable (see `/add-mcp-tool`). Say in the PR
   (or commit subject) which part type and version the change takes.
