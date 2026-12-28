# Save format

How a Drift project is stored, in a `.drift` file and in a `.driftproj` folder. Both hold the same
JSON files ("parts"), produced and read by the same code. A `.drift` is a ZIP of the parts plus media.

Goals, in order: never lose the user's work; damage to one part costs only that part; each feature
migrates alone; an older Drift opens newer projects where it can and never deletes what it skipped.

## Parts

```
manifest.json                      .drift only: the list of entries
project.json                       canvas, fps, sample rate, background, work area, project info
bin.json                           bin folders, asset order
markers.json  guides.json  rhythm.json
session.json                       .drift only: playhead, snapping and other editor state
recovery.json                      autosaves only: where the project belongs
assets/<id>-<slug>.json            one per asset
transcripts/<assetId>.json
timeline/tracks/NN-<type>-<name>/        main timeline; NN is the stacking order
sequences/<slug>/sequence.json           nested timelines
sequences/<slug>/tracks/NN-<type>-<name>/
    track.json                     track settings, transitions, and each clip's core keys
    <feature>.json                 {"clips": {"<clipId>": {feature keys}}}
history/steps.json                 .drift only: undo steps; a state maps part path -> object hash
history/objects/<sha256>.json      .drift only: parts of undo states, stored once each
media/  fonts/  procedurals/       .drift only: embedded files
mirror/<path>                      .drift only: second copy of every part except history
```

Every part is a JSON object with two reserved keys: `"$type"` (the part type, such as `track` or
`text`) and `"$version"` (that type's version, an integer from 1). `"$minReader"` is written only when
it is lower than `$version`: the oldest reader version that may still read this part. `$schema` stays
in folders. A hand-written part without `$type` gets it from its path, and without `$version` counts
as current.

### Features

A clip in `track.json` keeps its core keys: identity, type, name, label, enabled, timing, source
range, asset and sequence references, links, `generatedBy`. Every other key belongs to exactly one
feature, listed in one table (`src/core/project/parts/PartTypes.cpp`): `transform`, `speed`, `audio`,
`fades`, `text`, `subtitles`, `shape`, `effects`, `masks`, `media3d`, `scene3d`, `sources` (vector,
pdf, procedural), `tracking`, `stabilize`, `cache`.

- A feature is **absent** for a clip when all its keys equal those of a default clip of that type.
  When present, the writer writes **all** of its keys. There are no individually optional keys, except
  those only some clip types have (`light`, `lens`, `model3d`, `vector`, `pdf`, `procedural`): the
  other types leave them out.
- A feature file finds a clip by its id. A clip without an id, or the second one with the same id on a
  track, keeps its feature keys inline.
- A clip key that no feature lists fails a test, so a new key cannot be forgotten.
- A folder's reader also accepts feature keys inline in the clip in `track.json`, so a clip can be
  written by hand in one place. The same key in both places is an error.

## Versions

| Read | Result |
| :- | :- |
| `$version` older | The type's migrations `1->2->3...` run on that part's JSON, then it is read |
| Same | Read strictly: an unknown key or wrong type damages this part only |
| Newer, `$minReader` <= ours | Read tolerantly, unknown keys skipped; the original bytes are preserved |
| Newer, `$minReader` > ours, a feature or other optional part | Skipped and preserved |
| Same, but `project`, `track` or `sequence` | The project is refused: "saved by a newer version of Drift" |
| Unknown `$type`, unknown path | Skipped and preserved |
| A clip whose core has an unknown `type` or `adjustmentKind` | A locked, disabled placeholder clip that keeps its JSON, features included |

**Preserved** means the bytes are written back on the next save. For a skipped part, always, minus
clips that no longer exist. For a tolerantly read part, only while what we would write is still what
we would have written at load; once edited, ours replaces it, after the previous save was backed up.
Keys the app changes by itself do not count as an edit (`modifiedAt`, media paths, cache paths): they
are updated in the preserved bytes. A part in a track folder moves with its track, its entries with
their clips.

A skipped part keeps its path. When we have content of the same type to save too, ours goes beside it
as `<name>.v<version>.json`, for example `markers.v1.json`. Of several parts for one place a reader
takes the highest version it can read.

A placeholder is `Clip::unsupported` in memory. It can be moved, trimmed, renamed and deleted; that is
written into the JSON it keeps.

Rules for changing a type: any change to what is written bumps that type's version, with a migration
step and a frozen fixture in `tests/data/save-format/`. Keep `$minReader` unchanged only when an older
reader that ignores the new keys still shows something sensible.

Formats up to 57 (the single JSON document, in a `DRIFTPRJ` container or an old project folder) are
read by the frozen importer (`migrateToV49`, `Project::fromDoc`'s version branches). It is never
extended: new changes are part migrations.

## The ZIP

- Order: `manifest.json`, parts, history, media, `mirror/`, central directory. The mirror sits at the
  far end so damage at one place rarely hits both copies.
- JSON is deflated, media is stored. ZIP64 when an entry, an offset or the count needs it.
- `manifest.json`: `format` (container version, now 1; larger is refused), `app`, `appVersion`,
  `project` {id, title, author, description, createdAt, modifiedAt}, `addons`, `parts`
  [{path, size, sha256}], `media` (as the old manifest had it, with `path` and `size` per embedded
  file). Media is read once, while it is copied, and the manifest comes first, so a media file from disk
  has no `sha256` there and is checked by the CRC of its entry. Fonts and procedural packages have one.
- The parts of a project together are at most 1 GiB, history included; a save over that is made without
  the history.

Reading, with the first that works for each part: the entry, its mirror, nothing. If the central
directory is unreadable the local headers are scanned. If both manifests are lost, the parts found are
used, since each names its own type. A file with no readable track part fails to open, unless it is sound
and never had one: that is an empty timeline. A sequence whose `sequence.json` is lost takes its folder's
name as its id. Undo history is all or nothing: damage drops it, and nothing else, without a report.
Embedded media
that fails its hash is offline media, not a failed open.

Every load returns a `LoadReport`: `repaired` (from the mirror), `lost`, `newer` (skipped, preserved).
A damaged central directory or manifest counts as repaired too. With anything `lost` the project opens as recovered work: unsaved, with no path, so Save asks for a
new location and the damaged original stays as it is.

## Writing

1. Write to a temporary sibling and sync it.
2. Reopen it: read the central directory and check every part's hash.
3. Rename over the target.

The parts of the file being replaced go to the backups before that, and those of the new one after it. A
backup equal to the newest one is not stored again, so this adds one only for a file saved elsewhere.

Where only an in-place write is possible (Android documents, the portal), the verified file is made in
`<AppData>/pending-saves/` first with a note of its destination, copied, read back and compared, then
removed. One that is still there at launch is offered for recovery.

A project folder keeps writing only changed files, each atomically, `project.json` last, and then deletes
the files of its own that are no longer needed. Unknown files are left alone. Unlike a `.drift`, a folder
with a damaged part does not load at all: its files are edited by hand, and the error names the line.

A folder in the old layout (one file per track, `sidecars/`; told by `version` in `project.json`) is read
by `OldFolderLayout.cpp` and converted by its next save. Until the new `project.json` is there it still
reads as the old one, so an interrupted conversion loses nothing.

## Autosave and backups

Both are `.drift` files without media, so they can be opened like any other. So are the snapshots of the MCP
op `take_snapshot` (`<AppData>/history/<hash>.drift`), the projects the render queue keeps for its jobs and
the ones the farm sends its workers.

- `<AppData>/recovery/<sessionId>/<n>.drift`, the newest 3, with undo history. A session file is
  removed only when that same document is saved, or by an explicit discard. Opening another project
  never removes one. At launch every session whose process is gone is offered.
- `<AppData>/backups/<projectPathKey>/<UTC time>.drift`: the last 10 saves, without history. File >
  Restore previous version opens one as unsaved work. That of a file in the old container is its JSON
  document (`.snap`).
