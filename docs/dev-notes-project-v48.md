# Project format v48: Glaze layout (design)

This is the design for Phase 4 of the Glaze migration: the project file read and written through
typed structs and `glz::meta` instead of hand-written `QJsonObject` code. It covers the meta
conventions, the v48 save-file root, every legacy reader branch that `migrateToV48` takes over,
the consumers, what gets deleted, and how the work splits. The Glaze APIs are described in
[dev-notes-glaze.md](dev-notes-glaze.md).

`EasingSpec` and `FadeShape` already use this pattern (`src/core/animation/Easing.cpp`,
`FadeShape.cpp`, tested by `CoreTest::easingAndFadeShapeJsonUnchanged`). Their bytes are unchanged
and the format is still 47.

Line numbers are as of `b58013bb` (branch `refactor/glaze-json`).

## 1. Glaze 9.1.0 features this design uses

Header paths are relative to `third_party/glaze/include/glaze/`. **Verified** means it compiled and
ran (GCC 16, a scratch program or `tst_core`). **Source** means it was read in the source only.

| Feature | Where | Status |
| :- | :- | :- |
| Skip empty `std::optional` (`skip_null_members`, on by default) | `core/opts.hpp:81`, `json/write.hpp:2568` | Verified |
| Skip a `glz::custom` field whose getter returns an empty optional | `core/reflect.hpp:513` (`custom_getter_returns_nullable`, handles lambdas on the parent), `json/write.hpp:2595` | Source |
| `skip_default_members` (the type's zero value, not the initialiser) | `core/opts.hpp:532`, `core/reflect.hpp:596` | Verified in dev-notes-glaze |
| `meta<T>::skip_if(value, key, ctx)`: gets the field, not the parent object | `core/meta.hpp:723`, `json/write.hpp:2554` | Verified in dev-notes-glaze |
| Enums as strings with explicit names: `glz::enumerate("linear", Linear, ...)` | `core/common.hpp:790`, key extraction `core/reflect.hpp:270` | Verified |
| **An enum name `""` is broken**: written as `"fn":` with no value, and reading `""` fails (error 17) | | Verified |
| `glz::get_enum_name(e)` gives the name, so `xToString` can come from the meta | `core/reflect.hpp:1442` | Verified |
| Lightweight forward declaration of `glz::meta` (includes only `<cstdint>`), for `friend struct glz::meta<T>;` in a type header | `forward.hpp:78` | Source |
| Whole-type adapter `glz::custom<read, write>`, used for `EasingSpec` and `FadeShape` | `core/wrappers.hpp`, `core/custom.hpp` | Verified |
| `std::variant` deduced from the JSON kind (array or object; number or object) | `json/read.hpp:3300` | Verified (`FadeShape`: array or object) |
| Tagged variants (`meta<V>::tag`/`ids`) and adjacent tagging (`content`) | `core/meta.hpp:706-715` | Source |
| Merge two objects into one (`meta<T>::value = glz::merge{&T::a, &T::b}`), read and write | `core/common.hpp:102,547`, `core/reflect.hpp:337` | Source |
| Required keys (`requires_key`, `error_on_missing_keys`) | `reflection/requires_key.hpp`, `core/common.hpp:867` | Verified in dev-notes-glaze |
| `glz::write_json_schema<T>()` | `json/schema.hpp:1399` | Verified in dev-notes-glaze |
| Numbers: `1.0` is written as `1`. Exponents are `1E-7`, `1E21`, `5E-324`. QJsonDocument spells exponents its own way (`QByteArray::number(d, 'g', shortest)`), so very small or very large values change spelling in v48. The value does not change. | | Glaze side verified |

Base-class members are not reflected before C++26 (see dev-notes-glaze). No serialized type here
inherits its fields, but `TrackList` derives from `QList<Track>`. It reads as a range and has no
fields of its own. Check it compiles before you rely on it.

## 2. Meta conventions

### Where meta lives: one `<Area>Json.h` per folder, never in a widely included header

`glaze/json.hpp` is heavy, and `Clip.h`, `Keyframe.h` and `Easing.h` are included almost
everywhere. Put the meta in one header per folder and include it only from the `.cpp` files that
serialize:

- `src/core/animation/AnimationJson.h`
- `src/core/effects/EffectJson.h`
- `src/core/project/ProjectJson.h`
- `src/core/text/TextJson.h`
- `src/core/shapes/ShapeJson.h`
- `src/core/project/sources/SourcesJson.h`
- `src/core/tracking/TrackingJson.h`

**Hazard:** a public aggregate whose `glz::meta` is not visible in the translation unit that calls
`glz::write` is reflected silently, member by member, with the C++ names. The result is valid JSON
with the wrong shape, and nothing fails at compile time. Two rules prevent it:

1. Only the `.cpp` that owns a type's JSON instantiates `json::read<T>` / `json::write<T>` for it.
   Everyone else calls a non-template function, such as today's `toJson`/`fromJson` wrappers or,
   after wave 2, `writeProjectFile` / `readProjectFile`.
2. That `.cpp` includes its area's `*Json.h` first.

For this one proof commit, the `EasingSpec` and `FadeShape` meta sit at the top of `Easing.cpp` and
`FadeShape.cpp`, because this change may only touch those files. Wave 2 part 2 moves them to
`AnimationJson.h` unchanged.

Wire helper structs (shapes that exist only on disk) go in `namespace drift::json::wire`. They need
linkage: Clang rejects reflected structs in an anonymous namespace.

### Keys

- Keys keep their current names. Where the C++ name differs, rename it in
  `glz::object("srcInUs", &Clip::srcIn, ...)`. Examples: `projectName`↔`m_name`, `z`↔`positionZ`,
  `timelineStartUs`↔`timelineStart`, `kind`↔`kindId`.
- Declare fields in **alphabetical order**. QJsonObject always wrote its keys sorted, so a v48 file
  diffs against v47 only where the shape really changed. The project folder keeps its own canonical
  order (`ProjectFolder.cpp:25` `keyBefore`) because it prints through its own writer.
- Members that are not saved (`Clip::stabilizing`, `Clip::legacyStabilizePath`,
  `Model3dSource::legacyPose`, ...) are simply left out of an explicit `glz::object`. Every type
  that has such members needs an explicit `glz::object`, not reflection.

### Enums are strings

- `glz::meta<E>` with `glz::enumerate("name", Value, ...)`. Use exactly the strings the current
  `xToString` writes.
- If a value currently writes `""` (`EasingFn::None` writes `"fn":""`), don't use an enum name for
  it. Make the field optional (absent means that value) or read it as a string, as
  `EasingSpecJson::fn` does.
- Unknown names become read errors. Today every `xFromString` silently falls back to a default.
  Old aliases are rewritten by `migrateToV48` (section 4).
- `Track::clipDisplay` becomes a string in v48: `"video"`, `"both"`, `"waveform"` (it was the int
  0..2).

### Optional fields: which of the three tools to use

| Field class | Tool | Examples |
| :- | :- | :- |
| A block that exists only for some types | `std::optional<T>` member in a wire struct, or a `glz::custom` field whose getter on the parent returns `std::optional<T>` (skipped when empty) | Clip `vector`/`model3d`/`pdf`/`procedural` (by `ClipType`), Transition `easingShape` (by curve), Track `spanEndTrackId` (transform layers), paint `gradient`/`texture`/`effect` (by kind), TextStyle `caption`/`roles`/`solid3d`/`scroll*`/`look*`, asset `transcript` |
| A plain value omitted when it equals its default (`if (x) insert`, `if (!x.isEmpty())`, `if (x != 100)`) | `glz::custom` field with getter `-> std::optional<T>` that returns `nullopt` at the default. The setter takes `T`. The C++ member is unchanged. | Clip `hiddenInLane`, `enabled:false`, `preservePitch:false`, `layer3d`, ... Asset `editFriendly`, `rating`, `sourceUri`, ... Mask `lockAspect`/`faceSlot`/`sequenceId`. Keyframe tangents and `fn*`. TextAnimator `putParam`/`putDouble` params. Background `blurScalePercent`. |
| A whole type whose output depends on its own state | `glz::custom<read, write>` on the type, with a wire struct or variant | `EasingSpec`, `FadeShape`, `TextAnimParam`, `TextEaseSpec`, mask vertex, `VectorSlotValue`, `KeyframeTrack<T>`, `Transcript` (column form) |

Don't use the `skip_default_members` option. It compares against the type's zero value, not the
field's default, and it does not skip adapted Qt types. `skip_if` cannot see the parent object, so
it is only an alternative to row 2 when a field's skip test depends on that field alone.

**Missing-key defaults.** A missing key keeps the C++ initialiser. Where a current reader's default
differs from the initialiser, there are two cases:

- The writer always writes the key, so it is missing only in old files. `migrateToV48` inserts the
  reader's default for documents before v48.
- The writer omits the key conditionally. The omit condition must test the same value the reader
  defaults to.

Each wave 2 part must check every reader default in its files against the struct initialiser.
Known mismatches:

- Model3d `loop`: missing reads as Hold, but the struct default is Loop.
- Selector `domain`: missing reads as `"word"`.
- Track `type`: missing reads as `"video"`.
- Asset `trimOutUs`: -1. `rotationOverride`: -1. Clip `stabilizeAppliedSmoothing`: -1.
- Background `color`: `#ff000000`.
- TextHighlight: the caller passes the fallback.

### Variant shapes that are still current

| Type | Shapes | Meta |
| :- | :- | :- |
| `TextAnimParam` (`TextAnimator.cpp:1107-1125`) | a number when constant, or `{"curve": <keyframes>, "value": n}` | `glz::custom` with input `std::variant<double, wire::AnimatedParam>`. `AnimatedParam` is a plain reflected struct, so it counts as an object. A `glz::custom` type that reads an object (`KeyframeTrack`) cannot be a variant alternative. |
| `TextEaseSpec` (`:1127-1155`) | a kind string, or `{"c1":[x,y],"c2":[x,y],"kind":"bezier"}` | `glz::custom` with input `std::variant<std::string, wire::BezierEase>`. The CSS string form is legacy (section 4). |
| Mask vertex (`Project.cpp:29-62`) | `[x,y]`, `[x,y,inX,inY,outX,outY]`, or the same plus `"mirrored"\|"aligned"\|"free"` | `glz::custom` with input `std::vector<std::variant<double, std::string>>`. Check the length is 2, 6 or 7 and that only element 7 is a string; otherwise set `ctx.error`. Today 3-5 elements read as just the point, and fewer than 2 are skipped. Those shapes are never written, so they become errors. |
| `VectorSlotValue` (`VectorSource.cpp:147-195`) | `{"type": scalar\|color\|vec2\|text\|image, "value": n \| "#aarrggbb" \| [x,y] \| string}` | `glz::custom` with input `{VectorSlotType type; glz::generic_i64 value;}`, converted per type. A mismatch is `constraint_violated`. Tagged `std::variant` with `content` would work only if `text` and `image` had distinct C++ types. |
| `FadeShape` | `[{g,t}...]`, or `{c1, c2, points}` once it has handles | Done: `glz::custom`, input `std::variant<std::vector<FadePointJson>, FadeShapeHandlesJson>` |
| `EasingSpec` | per-kind keys | Done: `glz::custom`, wire struct of optionals |

### Private members

- `Project` (`Project.h:332-366`) does not map 1:1 to its JSON: assets come from order plus a
  hash, tracks are the root tracks, sequences are sorted, transcripts are nested in assets. Use a
  plain aggregate `ProjectDoc` (the v48 `project` object) with members `Project::toDoc(bool
  includeTranscripts) const` and `static Expected<Project> Project::fromDoc(ProjectDoc &&, int
  fromVersion)`. Project needs no friend.
- `KeyframeTrack<T>` (`Keyframe.h:422-431`, `m_values`, `m_enabled`): use a partial specialisation
  `template <class T> struct glz::meta<drift::KeyframeTrack<T>>` with `glz::custom` through the
  public API (`keyframes()`, `setKeyframe`, `setEnabled`). This keeps the current
  `{enabled?, interpolation?, keyframes:[...]}` shape.
- `FadeShape`: `glz::custom` through the public API (done).
- For a class whose JSON does map member for member, add `friend struct glz::meta<T>;` with
  `#include <glaze/forward.hpp>`, which includes only `<cstdint>`. None of the current types needs
  this.
- Assets with their transcript: `struct AssetEntry { MediaAsset asset; AssetExtras extras; }` with
  `glz::meta<AssetEntry>::value = glz::merge{&AssetEntry::asset, &AssetEntry::extras}`, where
  `AssetExtras` holds `std::optional<Transcript> transcript`. This keeps the nested shape (source
  only). The fallback is a top-level `transcripts: {assetId: ...}` map, which also changes the
  folder writer.

### Colours, times, dates

- **Colours.** `QColor` through the `Json.h` adapter is `#aarrggbb`. Fields that write `#rrggbb`
  today use a `glz::custom` field writing `name()`: bookmark `color`, model light `color`, guide
  colour. Fields where `""` means unset (caret `color`) use a custom field mapping `""` to an
  invalid QColor. The adapter rejects `""`.
- **Times.** `TimeUs` is `int64`. Values written as `static_cast<double>` print the same while
  they are below 2^53.
- **Dates.** `createdAt` and `modifiedAt` change from `Qt::ISODate` (local time, no ms) to the
  adapter's UTC ISO with milliseconds. Both forms read.

## 3. The v48 save file

```json
{
    "version": 48,
    "project": { ProjectDoc },
    "session": { SessionDoc },
    "undoHistory": { "index": n, "states": [ ProjectDoc, ... ], "steps": [ {after, before, text} ] },
    "__recovery": { "originalPath": "", "projectName": "", "savedAt": "" }
}
```

- `version` is at the root only. `ProjectDoc` and the undo states carry no version.
- `session`, `undoHistory` and `__recovery` are optional. `__recovery` is written only by
  `writeRecoveryTemp`. It stays at the root so that `detectRecoveryFile` reads v47 and v48 recovery
  files the same way.
- `SessionDoc` (app layer, `AppControllerProject.cpp:71-103`): `allowClipOverlap`, `guides
  {active[], enabled, sets[GuideSet]}`, `loopWorkArea`, `mediaViewMode`, `playheadUs`,
  `rippleEnabled`, `snapEnabled`, `undoHistorySettings {persist?, steps?}`. `mediaGridMode` was
  written only for builds that predate the tree view, and those cannot open v48, so it is dropped.
- The bundle manifest embeds this whole object under `document` (`ProjectBundle.cpp:315,590`).
  `BundleInfo::document` changes from `QJsonObject` to raw JSON bytes (`glz::raw_json` in the
  manifest struct), so the document is parsed once, by the project reader.
- A strict read applies at every level. Unknown keys are errors. `ProjectDoc` requires `tracks`,
  which replaces the "isn't a Drift project" check at `Project.cpp:1691`.

### Load pipeline (`AppController::parseProjectJson`, `AppControllerProject.cpp:162`)

1. Read the bytes into `glz::generic_i64`. The plan says `glz::generic`; `_i64` keeps int64
   values exact, as `Json.h` does for QVariant.
2. Read `version` from the root. It defaults to 1, as at `Project.cpp:1672`. Reject anything
   above `kCurrentVersion` with the existing message.
3. If `version < 48`, run `migrateToV48(doc, version, carry)`. It returns `LegacyCarry` (below)
   and rewrites the document in place into the v48 shape, root split included.
4. Strict parse into `struct SaveFile { int version; ProjectDoc project; std::optional<SessionDoc>
   session; std::optional<HistoryDoc> undoHistory; std::optional<RecoveryMeta> recovery; }` with
   `glz::read<kReadOpts>` from the generic value. Re-serialising the value to a string first is
   acceptable; it happens once per load.
5. `Project::fromDoc(std::move(file.project), version)`:
   - builds the Project;
   - runs the per-load normalisation (the reader's clamps and repairs, kept as they are: track
     `number >= 0` and `heightScale` in 0.6..4, asset `rating` in -1..1, `normalizedSourceAngle`,
     ids minted when empty, `depthOcclude` only with `layer3d`, `spanEndTrackId` only on transform
     layers, sequences with empty ids dropped, `openSequenceTabs` filtered, bin folders with empty
     ids dropped, an invalid work area cleared, subtitle cues sorted, layer ids lower-cased and
     minted, TextStyle `fontWeight` clamped, ...);
   - applies `LegacyCarry`;
   - runs the **existing struct-level migrations unchanged**, gated on the document's original
     `version`: v4 `liftAdjustmentClipsToOwnTracks` + `hoistClipEffectsToAdjustmentLanes`, v5
     `migrateClipMasksToAdjustmentLanes`, v13 `migrateModelPoseToTransform`, v22
     `migrateWorldTo22` + `migrateCameraTo22`, v31 `migrateClipLayoutTo31`, v45
     `migrateTextVideoFillsTo45` (`Project.cpp:1296-1665`, called at 1809-1852), and the
     normalisation pass at 1848-1852. `migrateClipFadeLayers` (`Project.cpp:556`), which today
     runs per clip during the read, moves into this step over every clip, with the same `version`.
6. Each undo state goes through steps 5's `fromDoc` with the same original version. They were
   migrated by step 3 too.

**`LegacyCarry`.** Two pieces of old data are only inputs to a struct migration and have no v48
key: `Model3dSource::legacyPose` (the `scale`/`depth`/`rotX`/`rotY`/`rotZ` keys and keyframes,
input to v13) and `Clip::legacyStabilizePath` (the `stabilizePath` key, input to
`StabilizeController::migrateLegacyClips`). `migrateToV48` removes these keys and stores their
values in `LegacyCarry { QHash<QString, LegacyPose> poseByClipId; QHash<QString, QString>
stabilizePathByClipId; }`, keyed by clip id; it mints ids for clips that lack one first, as the
reader already does at `Project.cpp:580`. `fromDoc` copies them back into the transient members
before the migrations run, so the v13 migration and `migrateLegacyClips` run unchanged.

**Typed sub-migration.** Some rewrites need real code, not key renames: the v15 key light, the
pre-v31 fractional layout, the v6 TextStyle and the v8 ShapeStyle. For these, `migrateToV48`
removes the legacy keys from the object, parses the rest strictly into the v48 struct, calls the
existing legacy function (changed to take the legacy values as a small struct instead of a
`QJsonObject`), and writes the struct back into the generic value.

### Saving

- `serializeProjectJson` (`AppControllerProject.cpp:56`) builds a `SaveFile` and writes it with
  `json::write(file, true)`, indented 4 as today.
- `writeRecoveryTemp` (`ProjectFileController.cpp:2293`) does the same, compact.
- `HistoryState::hash` / `Project::contentHash` / `toCompactJson`: SHA-256 of the compact
  `json::write(toDoc(false))`.
- `TitleTemplate::contentHash`: SHA-1 of compact `json::write`.

## 4. Every legacy branch `migrateToV48` must rewrite

"Reader" is the branch in today's code that wave 2 deletes. Struct-level migrations are not listed;
they stay (section 3, step 5). Branches marked **(also presets)** are reached from preset and style
files too, so their slice function is exported for those loaders (section 6).

### Root and project (`Project.cpp`, `AppControllerProject.cpp`)

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| R1 | `AppControllerProject.cpp:56-103`, `ProjectFileController.cpp:2297-2302` | project, session keys, `undoHistory` and `__recovery` merged into one object | `{version, project, session, undoHistory, __recovery}`. Session keys: `playheadUs`, `snapEnabled`, `rippleEnabled`, `allowClipOverlap`, `mediaViewMode`, `mediaGridMode`, `loopWorkArea`, `undoHistorySettings`, `guides` |
| R2 | `Project.cpp:1672` | no `version` | `version: 1` before any other rewrite |
| R3 | `AppControllerProject.cpp:284-288` | `playheadSeconds` (s) | `session.playheadUs` |
| R4 | `AppControllerProject.cpp:254-258` | `mediaGridMode` without `mediaViewMode` | `session.mediaViewMode` (the mapping in `setMediaGridMode`); `mediaGridMode` dropped |
| R5 | `ProjectCommands.cpp:132-160` | each `undoHistory.states[i]` is a flat project with its own `version` | `ProjectDoc` through every project rewrite below, with that state's version; `version` removed |
| R6 | `Project.cpp:1706-1715` + `assetFromJsonV1` `:874-887` | v1 asset: no `id`, `durationSeconds` (s) | mint `id`, `durationUs` |
| R7 | `Project.cpp:1960-1964` | v1 bookmark `seconds` | `timeUs` |
| R8 | `Project.cpp:1765-1769` + `clipFromJsonV1` `:733-755` | v1 clip: `kind`, `start`/`duration`/`inPoint`/`outPoint` (s), `assetIndex`, no `id` | `type`, `timelineStartUs`/`timelineDurationUs`/`srcInUs`/`srcOutUs`, `assetId` from the v1 asset order, minted `id` |
| R9 | `Project.cpp:1706-1710` | `assets[i].transcript` read only for version ≥ 2 | unchanged (v1 has none) |
| R10 | `Project.cpp:1751-1756` | track `showWaveform: bool` without `clipDisplay` | `clipDisplay: "waveform"` (true) / `"both"` |
| R11 | `Project.cpp:1752-1754`, writer `:2051` | `clipDisplay: 0\|1\|2` | `"video"\|"both"\|"waveform"`. Out-of-range values are clamped first, as the reader does |
| R12 | `Project.cpp:864-870` | asset without `hasAudio` but with `channels > 0` or `sampleRate > 0` | `hasAudio: true`. This is a semantic inference only for old files; v48 writes `hasAudio` whenever it is known |

### Clip (`Project.cpp`)

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| C1 | `:681-685` | `volume: number` | keyframes `{keyframes:[{timeUs:0, value:n}]}` |
| C2 | `:660-673` | shared `fadeCurve`/`fadeShape` (no per-edge key) | `fadeInCurve`/`fadeInShape`/`fadeOutCurve`/`fadeOutShape` copied from them where missing; old keys removed |
| C3 | `:634` | `stabilizePath` | removed into `LegacyCarry` |
| C4 | `:651-655` | a bake with no applied settings (`stabilizePath` set and `stabilizeAppliedSmoothing` missing or < 0) | `stabilizeAppliedSmoothing`/`Tripod`/`Mode` set from the current ones. Runs before C3 removes the key |
| C5 | `:709-723` | version < 31 with pixel layout: `x`/`y`/`width`/`height` | renamed `positionX`/`positionY`/`scaleX`/`scaleY` (still the old rect; `migrateClipLayoutTo31` converts) |
| C6 | `:724-729` + `applyLegacyFractionalLayout` `:526` | version < 31 without pixel layout: `posX`/`posY`/`scale` fractions | typed sub-migration: parse the three tracks, run `applyLegacyFractionalLayout` with the project canvas, write `positionX`/`positionY`/`scaleX`/`scaleY`. Needs `width`/`height` from the project object |
| C7 | `:711` | version ≥ 31 ignores `x`/`y`/`width`/`height`; version < 31 ignores `positionX`/... and `frameW`/`frameH` | the ignored keys are removed, so the strict parse doesn't fail on them |
| C8 | `:696-699` | `layer3d` missing although `rotationX`/`rotationY`/`z`/`perspective`/`anchor*` are present | `layer3d: true` |
| C9 | `ClipAnimation.cpp:128` (`animIn`/`animOut`) | `kind: "none"` | `kind` removed (empty) |
| C10 | `ClipAnimation.cpp:131-132` | `duration` (s, default 0.5) without `durationUs` | `durationUs` |
| C11 | `ClipAnimation.cpp:135-136` | `ease` (`linear`/`easeInOut`/`back`/`easeOut`) without `curve` | `curve` = `fadeCurveToString(clipAnimEaseToCurve(...))`. A missing `ease` means `easeOut` |

`migrateClipFadeLayers` (v30) stays a struct migration (section 3).

### Mask (`Project.cpp`, `Mask.cpp`)

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| M1 | `:151-157` | `mattePath`/`matteFgrPath`/`matteSrcOffsetUs` (before v5) | `mediaPath`/`mediaFgrPath`/`mediaSrcOffsetUs` where the new key is missing |
| M2 | `:188-195`, `Mask.cpp:51` | `shape: "matte"` | `shape: "media"` with `x=y=0.5`, `w=h=1`, `rotation=0`, `feather=0` |
| M3 | `:43-62` | vertices of 3-5 elements, or fewer than 2 | 3-5 truncated to `[x,y]`; fewer than 2 dropped (as the reader does). Never written by any version; defensive only |

### Effects and keyframes (`Effect.cpp`)

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| E1 | `Effect.cpp:56,75-82` | a keyframe track with a track-wide `interpolation` (`hold`/`ease`) | typed sub-migration: parse the track, apply `setEasing` per key as the reader does, write the track back without `interpolation`. Applies to every keyframes object: clip, mask, effect `paramKeyframes`, TextStyle, TextAnimParam `curve`, sources |

### Text (`TextStyle.cpp`, `TextShading.cpp`, `TextAnimator.cpp`), all **(also presets)**

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| T1 | `TextStyle.cpp:801-804` | `bold: bool` (missing = true) without `fontWeight` | `fontWeight: 700/400` |
| T2 | `:833, 848-853` + `legacyLayersFromJson` `:733-764` | v6 flat style (no `layers`): `shadow*`, `glow*`, `outline*`, `color`/`fillKind`/`colorSecondary`/`gradientAngle` | typed sub-migration: build `layers[]` with the existing code; flat keys removed. `lookId`/`lookParams` are read only in the new branch, so they are dropped from v6 objects |
| T3 | `legacyAnimationFromJson` `:766-788` + `TextAnimationPreset.cpp:537-568` | `animIn*`/`animOut*` keys (`Kind`, `DurationUs`, `Ease`, `Unit`, `StaggerUs`, `Order`), `wave` → loop slot | `animation.{in,out,loop}` with `preset`/`params` |
| T4 | `:527-544` (used at `:857`) | v6 keyframe keys `outlineWidth`, `shadow*`, `glow*`, `gradientAngle`, `color.r/g/b/a` | `layer.<id>.<field>` paths; unknown keys dropped |
| T5 | `TextShading.cpp:713-716` | `strokeOutside: bool` (missing = true) | `strokeAlign: "outside"\|"center"` |
| T6 | `TextShading.cpp:111` | gradient space `"character"` | `"glyph"` |
| T7 | `:159` | `"centre"` | `"center"` |
| T8 | `:187` | dash `"dashDot"` | `"dashdot"` |
| T9 | `:207` | join `"mitre"` | `"miter"` |
| T10 | `TextAnimator.cpp:1080-1087` | domain `all`, `chars`/`characters`/`characterNoSpaces`, `words`, `lines` | `block`, `character`, `word`, `line` |
| T11 | `:1212` | selector without `domain` | `domain: "word"` |
| T12 | `:1420-1423` | props `scale` shorthand | `scaleX` = `scaleY` = that value; `scale` removed |
| T13 | `:1052-1059` (`jsonBool`) | bool fields written as numbers (> 0.5 = true): selector `pulse`/`accumulate`, animator `enabled`/`collapseHidden`, wipe/slice/scramble/echo/particles `enabled`, echo `rainbow`, particles `additive`/`textColor`, caret `enabled`, slot `enabled` | JSON bools. Open decision D3: the number form comes from preset parameter substitution, so the preset path must also produce bools |
| T14 | `:1139-1145` | ease as `"cubic-bezier(x1,y1,x2,y2)"` | `{c1:[x1,y1], c2:[x2,y2], kind:"bezier"}`. An out-of-range CSS string maps to `easeOut` as today |

Normalisations that stay after the parse, not migrations: an empty `layers: []` becomes one white
fill (`TextStyle.cpp:837-838`); layer ids are lower-cased (`TextShading.cpp:702`) and minted
(`TextStyle.cpp:839-842`); missing `accent`, `wordHighlight` and `highlight` keep their defaults.
Check D5 on whether the UI can produce `layers: []`.

### Shapes and sources

| # | Reader | Old shape | v48 shape |
| -: | :- | :- | :- |
| S1 | `ShapeStyle.cpp:754-764` + `legacyShapeLayersFromJson` `:717-744` | v7 flat shape (no `layers`): `fill`, `fillSecondary`, `fillKind`, `stroke`, `strokeWidth`, `strokeStyle`, `gradientAngle` | typed sub-migration into `layers[]` (stroke becomes an Inside layer). **(also presets: title templates)** |
| S2 | `ShapeStyle.cpp:660-663` | vertex `smooth: true` without `mode` | `mode: "mirrored"`. `smooth` is still written today (`:636-637`); decide D6 whether v48 drops it |
| S3 | `ShapeStyle.cpp:297-307` | `kind` given as a catalog id (`"circle"`) | the kind name |
| S4 | `ShapeStyle.cpp:784-788` | non-canonical keyframe keys | dropped |
| S5 | `Model3dSource.cpp:303-330` | top-level `scale`/`depth`/`rotX`/`rotY`/`rotZ` and the same names in `keyframes` | removed into `LegacyCarry` (v13 input) |
| S6 | `Model3dSource.cpp:332-337` + `migrateKeyLight` `:96-148` | `lightYaw`/`lightPitch`/`lightIntensity` (+ keyframes) without `light1_enabled` (before v15) | typed sub-migration: `light1_*` scalars and keyframes, lights 2-4 disabled; old keys removed. Needs `aabbMin`/`aabbMax` from the same object |
| S7 | `Model3dSource.cpp` `loop` | `loop` missing (reads Hold, struct default Loop) | `loop: "hold"` inserted |

`VectorSlotValue`, `PdfSource`, `ProceduralSource`, `MotionTracker`, `SourceLab`, `Transcript`,
`GuideSet`, `SubtitleCue`/`CueWord`, `Transition`, `Background` and `BinFolder` have no legacy
branches. Their readers only fall back to defaults for missing keys, which the struct initialisers
cover. Two current reader branches are not legacy and are not rewritten: the Transition `kind`
default when it is empty (`Project.cpp:233-235`) and `blurScalePercent` missing (before v47) meaning
100, which is the initialiser.

## 5. Consumers

| Consumer | Today | v48 |
| :- | :- | :- |
| `ProjectDiff.cpp:80-106` `assetEdited` | `assetJson` `QJsonObject`, removes keys, `!=` | compare `MediaAsset` fields directly, or write both to `glz::generic_i64`, erase the keys and compare (`generic` has `==`) |
| `ProjectDiff.cpp:142-160` `changedFields` | union of `clipJson` keys, value `==`, `fieldName` key list `:13-62` | write both clips to `glz::generic_i64` and walk `get_object()`; keep `fieldName` (keys are unchanged) |
| `ProjectDiff.cpp:168`, `AppControllerComposite.cpp:2170` | `transitionJson` / `clipJson` equality | `json::write` byte equality, or `operator==` where it exists |
| `TimelineOps.cpp:2225` | `speedCurve.toJson()` equality | `SpeedCurve::operator==` (add it if missing) or `json::write` |
| `ProjectFolder.cpp` (`keyBefore` `:25`, `canonicalJson` `:289`, `splitProject` `:371`, `splitTracks` `:239`, `joinTracks` `:480`) | `QJsonObject` tree, hand-written printer | the same algorithm on `glz::generic_i64`; keep `keyBefore` and its own printer, so `canonicalJsonIsStable` keeps its bytes. The sidecar threshold (600 bytes compact, `ProjectFormat.h:34`) is measured with `json::write` |
| `ProjectSchema.cpp:76,176-319` | hand-written field lists per kind | `glz::write_json_schema<Clip/Track/MediaAsset/...>()` per folder kind, plus the folder-only keys (`$schema`, `sidecars`, `assetOrder`). Keep `schemaDescribesEveryKeyTheWriterEmits` (`tst_projectfolder.cpp:328`) |
| `ProjectLint.cpp` | parsed `QJsonValue`, `locateKey` on raw bytes | unchanged in v48 (folder files stay plain JSON); port to `generic` only if folder parsing moves. Out of scope unless it blocks |
| `HistoryState::hash` (`ProjectCommands.cpp:7-13`), `Project::contentHash` (`Project.cpp:2133`) | SHA-256 of QJsonDocument compact | SHA-256 of `json::write` compact. History snapshot files on disk are named by this hash (`AppControllerProject.cpp:1814-1842`): see D1 |
| `BakeFingerprint.cpp:149-163` | fingerprint from `toJson(false)` | from `json::write`; bump `kBakeSchemaVersion` (`BakeFingerprint.h:12`) or keep the old bytes: see D2 |
| `TitleTemplate::contentHash` (`TitleTemplate.cpp:199-204`) | SHA-1 of compact `toJson` | compact `json::write`; in-memory and preview cache keys only |
| `textAnimationSetHash` (`TextAnimator.cpp:1588`), `CaptionPages.cpp:159-162,182` | hash or merge through JSON | `json::write`; in-memory only |
| `AppControllerTimeline.cpp:107,142` | walks `toJson(false)` tracks/sequences arrays | walk the `Project` directly |
| `ProjectFolderController.cpp:454` | `toJson(true) ==` current document | compare `json::write` bytes |
| `ProjectFileController.cpp:1361,1905`, `main.cpp:430`, `RenderTask.cpp:39,55`, `RenderQueue.cpp:282`, `FarmCoordinator.cpp:152`, `McpController.cpp:1588` | `Project::toJson`/`fromJson` | `readProjectFile(bytes)` / `writeProjectFile(...)`. A farm task file is a save file (`{version, project}`) |
| `EffectStackStore.cpp:63-64,81-82` | `effectsToJson` through a variant list | `QList<Effect>` field in its typed store struct |
| `EasingPresetStore.cpp:83,100` | `EasingSpec` through `QVariantMap` | `EasingSpec` field in `EasingPresetRecord` |
| `TextPresetStore.cpp:47,63`, `textPresetToJson`/`FromJson` (`TextStyle.cpp:985-1016`), title templates | TextStyle reader incl. v6 | strict read after `migrateTextStyleJson` (T1-T4) and `migrateShapeStyleJson` (S1-S4) |
| MCP goldens (`tests/data/mcp-golden`) | views, not the file | regenerate and review; keyframe and effect shapes reach some views |

## 6. Deletion list (wave 2, part 4's final commit unless a part owns it)

- `Project.cpp`: `maskVertexToJson`, `maskVerticesFromJson`, `maskToJson`, `maskFromJson`,
  `transitionToJson`, `transitionFromJson`, `backgroundToJson`, `backgroundFromJson`,
  `cueWordsToJson`, `cueWordsFromJson`, `subtitleCuesToJson`, `subtitleCuesFromJson`, `clipToJson`,
  `clipFromJsonV2`, `clipFromJsonV1`, `assetToJson`, `assetFromJsonV2`, `assetFromJsonV1`, the
  track/bin folder/bookmark/sequence code in `Project::fromJson`/`toJson`, and `Project::fromJson`
  and `toJson` themselves (replaced by `toDoc`/`fromDoc`). `clipJson`/`assetJson`/`transitionJson`
  (`Project.h:362-366`) go once their consumers move.
- `Effect.cpp`: `keyframesToJson`, `keyframesFromJson`, `effectsToJson`, `effectsFromJson`.
- `ClipAnimation.cpp`: `clipAnimationToJson`/`FromJson`. `SpeedCurve`: `toJson`/`fromJson`.
  `Easing`/`FadeShape`: the `toJson`/`fromJson` wrappers.
- Text: `textStyleToJson`/`FromJson`, `textHighlight*`, `wordAccent*`, `wordRoles*`,
  `legacyLayersFromJson`, `legacyAnimationFromJson` (the code moves into the migration), `captionLayout*`,
  `textPresetEffects*`, `textPreset*`, `gradient*`, `textPaint*`, `textShadingLayer*`,
  `textSolid*`, `textAnimParam*`, `textEaseSpec*`, `textRangeSelector*`, `textParticles*`,
  `textAnimator*`, `textCaret*`, `textAnimationSlot*`, `textAnimationSet*`, the `jsonBool`/`putParam`/
  `putDouble` helpers.
- Shapes/sources: `contoursToJson`/`FromJson`, `shapeStyleToJson`/`FromJson`,
  `legacyShapeLayersFromJson` (moves), `Model3dSource`/`VectorSource`/`VectorSlotValue`/
  `PdfSource`/`ProceduralSource` `toJson`/`fromJson`, `vec3FromJson`, `toJson(MotionTracker)`/
  `motionTrackerFromJson`, `toJson(SourceRange/SourceMarker)`/`source*FromJson`,
  `sourceFrameToJson`/`FromJson`, `guideItem*`/`guideSet*` JSON, `Transcript::toJson`/`fromJson`
  (the column form becomes its `glz::custom`).
- Enum pairs. Delete the pair when only JSON uses it. Otherwise keep `xToString` as
  `QString::fromUtf8(glz::get_enum_name(v))` in the type's `.cpp`, so the meta is the only name
  table, and keep a lenient `xFromString` for UI/MCP input (D4). JSON-only pairs:
  `textAnimOrder*`, `textEaseKind*`, `textSelector{Driver,Domain,Units,Shape,Mode}*`,
  `textWiggleWave*`, `textLengthUnit*`, `particleModeName`, `interpolation*` (from JSON; it has UI
  callers), `transcriptTokenType` (`typeCode`). The rest have UI or MCP callers (lists in the
  survey: `fadeCurve`, `easingFn`, `mask*`, `trackType`, `adjustmentScope`, `mediaKind`,
  `backgroundKind`, `clipType`, `blendMode`, `stabilizeMode`, `adjustmentKind`, `tangentMode`,
  `guideKind`, `shapeKind`, `pdfLayout`, `vector{Kind,Fit,Loop,SlotType}`,
  `motionTracker{Kind,Solve}`, `trackerTargetMode`, `textAlign`, `textVAlign`, `textScroll`,
  `textCase`, `wordAccentRule`, `captionChunking`, `captionEmoji`, `textLayerKind`, `textPaintKind`,
  `textGradient{Kind,Space}`, `textLayerScope`, `stroke{Align,Dash,Join,Cap}`, `textTextureSource`,
  `textBevelProfile`, `textAnchorGrouping`, `textAnimSlotKind`, `textCaretShape`, `clipAnimEase`).

## 7. Wave 2: four parallel parts

Rules for every part:

- Work in your own worktree.
- Don't bump the format and don't touch `Project.h` or `CMakeLists.txt`.
- Keep every existing `toJson`/`fromJson` signature as a thin wrapper over `drift::json`, as
  `EasingSpec`/`FadeShape` do, so callers in other parts compile unchanged.
- A legacy branch you remove from a reader moves into an exported slice function in your own
  `.cpp` that the wrapper calls before the strict read: `void migrateTextStyleJson(glz::generic_i64
  &)`, `void migrateClipJson(glz::generic_i64 &, int version, int canvasW, int canvasH)`, and so
  on. Each slice is idempotent on the v48 shape.
- Old files therefore keep loading at every commit. Wrapper output must stay byte-identical
  (`tst_core` round-trips and the migration fixtures must pass unchanged).
- New `*Json.h` headers need no `CMakeLists.txt` entry to compile. Part 4 lists them.
- Add tests next to the existing tests for your types in `tst_core.cpp`, never at the end of the
  slot list, so the hunks don't collide.

| Part | Owns (exclusively) | Delivers |
| :- | :- | :- |
| **1. Text** | `src/core/text/TextStyle.{h,cpp}`, `TextShading.{h,cpp}`, `TextSolid.{h,cpp}`, `TitleTemplate.cpp`, `CaptionPages.cpp`, `TextPresetStore.cpp`, `src/core/text/animation/TextAnimator.{h,cpp}`, `TextAnimationPreset.cpp`, new `src/core/text/TextJson.h` | meta for every text type; variants `TextAnimParam`/`TextEaseSpec`; slices T1-T14 (`migrateTextStyleJson` exported for presets); `TitleTemplate::contentHash`; D3 fix in preset substitution |
| **2. Project core** | `src/core/project/Project.cpp` (everything except `Project::fromJson`/`toJson`/`toCompactJson`/`contentHash`), `src/core/effects/Effect.{h,cpp}`, `Mask.{h,cpp}`, `EffectStackStore.cpp`, `src/core/animation/*` (`Keyframe.h`, `Easing`, `FadeShape`, `ClipAnimation`, `SpeedCurve`, `EasingPresetStore`), `src/core/project/clip/Clip.{h,cpp}`, `Track.{h,cpp}`, `Transition.{h,cpp}`, `BinFolder.h`, `SubtitleCue.h`, `media/MediaAsset.{h,cpp}`, `src/core/edit/TimelineOps.cpp` (`:2225` only), new `AnimationJson.h`, `EffectJson.h`, `ProjectJson.h` | meta for Clip, Track, Mask (+ vertex variant), Transition, Background, MediaAsset (+ `AssetEntry` merge), BinFolder, Bookmark, Sequence, SubtitleCue/CueWord, Effect, `KeyframeTrack<T>`, ClipAnimation, SpeedCurve; Easing/FadeShape meta moved to `AnimationJson.h`; slices R6-R12, C1-C11, M1-M3, E1 |
| **3. Sources, shapes, tracking, rest** | `src/core/project/sources/*`, `src/core/shapes/ShapeStyle.{h,cpp}`, `ShapeVertex.h`, `src/core/tracking/MotionTracker.h`, `src/core/project/media/SourceLab.h`, `GuideSet.{h,cpp}`, `Transcript.{h,cpp}`, new `ShapeJson.h`, `SourcesJson.h`, `TrackingJson.h` | meta for Model3d/Vector (+ `VectorSlotValue`)/Pdf/Procedural sources, ShapeStyle/contours, MotionTracker (positional arrays as `glz::custom`), SourceRange/SourceMarker, GuideSet, Transcript (column form); slices S1-S7 (`migrateShapeStyleJson` exported) |
| **4. Root, migration, bump, consumers** | `src/core/project/Project.h`, `Project::fromJson`/`toJson`/`toCompactJson`/`contentHash` in `Project.cpp` (rest of the file after part 2 lands), new `src/core/project/ProjectMigrateJson.{h,cpp}`, `CMakeLists.txt`, `ProjectDiff.{h,cpp}`, `folder/*`, `src/core/edit/commands/ProjectCommands.cpp`, `src/app/editor/appcontroller/AppControllerProject.cpp`, `AppControllerTimeline.cpp`, `AppControllerComposite.cpp`, `ProjectFileController.cpp`, `ProjectFolderController.cpp`, `BakeFingerprint.{h,cpp}`, `src/engine/project/ProjectBundle.{h,cpp}`, `src/app/farm/*`, `McpController.cpp`, `main.cpp`, `tests/tst_projectfolder.cpp`, `tst_editorstate.cpp`, `tst_transform3d.cpp`, `tst_engine.cpp`, `tests/data/mcp-golden/*`, the version pin and new migration tests in `tst_core.cpp` | `SaveFile`/`ProjectDoc`/`SessionDoc`/`HistoryDoc`, `toDoc`/`fromDoc`, `LegacyCarry`, R1-R5 and the walk that calls every slice, `kCurrentVersion = 48` (via `bump-project-format`), consumers (section 5), deletions (section 6), file size and load/save time against v47 |

**Ordering:**

1. Part 2's first commit is `AnimationJson.h`: `KeyframeTrack<T>`, Easing, FadeShape and the
   `EasingFn`/`Interpolation`/`FadeCurve` enums. Parts 1 and 3 rebase on it before they give any
   keyframe-bearing type its meta.
2. Part 1 lands the `TextShadingLayer` meta in `TextJson.h` early. Part 3 converts `ShapeStyle`
   (whose layers are `TextShadingLayer`) only after that. Until then ShapeStyle's `layers` keep
   calling `textShadingLayerTo/FromJson`.
3. Parts 1-3 are otherwise independent. Each one builds and passes `Core|EditorState|ProjectFolder|
   TitleTemplates` alone, because `Project::fromJson`/`toJson` still call the old function names
   and the wrappers still run the legacy slices.
4. Part 4 can write the session, recovery and bundle code and the consumers in parallel. Its
   switch-over commit lands last, after 1-3: it rewrites `Project::fromJson`/`toJson`, adds
   `ProjectMigrateJson.cpp` (which calls the slices of 1-3), bumps to 48, removes the wrappers, and
   adds every new file to `CMakeLists.txt`.

## 8. Open decisions for the maintainer

- **D1.** History snapshot files are named by `contentHash` (`AppControllerProject.cpp:1814-1842`).
  The v48 bytes change every hash, so older snapshots no longer match their names. Recommendation:
  treat a name mismatch as "not a snapshot" and let the existing pruning remove them. Alternative:
  re-hash on first load.
- **D2.** The bake fingerprint (`BakeFingerprint.cpp:149`) also changes with the bytes, so every
  bake re-renders once. Recommendation: accept it and bump `kBakeSchemaVersion`.
- **D3.** Text animator bools written as numbers (T13) come from preset parameter substitution.
  Recommendation: substitute bool parameters as JSON bools (the param spec knows the type) and
  keep v48 bools strict. Alternative: a bool-or-number `glz::custom` reader, which is a reader shim.
- **D4.** Enum `FromString` for UI/MCP input: keep the lenient hand-written fallbacks, or make UI
  input strict too? Recommendation: keep them lenient, built from the meta name table.
- **D5.** Can the UI produce `layers: []`? If it can, the "empty means white fill" rule
  (`TextStyle.cpp:837`) changes what the user saved and should become a migration for v<48 only.
- **D6.** Shape vertices still write the legacy `smooth` key beside `mode` (`ShapeStyle.cpp:636`).
  Drop it in v48? Recommendation: drop it (S2 converts old files).
- **D7.** `glz::generic_i64` instead of the plan's `glz::generic` for `migrateToV48`.
  Recommendation: `_i64`.
- **D8.** Asset transcripts: nested through `glz::merge` (recommended, folder unchanged) or a
  top-level `transcripts` map.

## 9. Switch-over checklist

Part 4a (commit `refactor(project): prepare v48 save root and glaze consumers`) adds only
`src/core/project/SaveFileJson.h`: `wire::SaveFile`, `SessionDoc`, `GuidesDoc`, `UndoHistorySettings`,
`HistoryDoc`, `HistoryStep`, `RecoveryMeta`, with meta. It compiles and round-trips (checked with a
scratch program) but nothing includes it yet, and no saved byte changes. Every consumer below needs
either `Clip`/`Track`/`MediaAsset`/`Project` meta from parts 1-3 or the v48 bytes, so none could move
earlier without a throwaway `QJsonObject` <-> `generic_i64` bridge. Line numbers are as of this commit.

**Replace in `SaveFileJson.h` at switch-over:** `ProjectDocValue` -> `ProjectDoc`, `GuideSetValue` ->
`GuideSet`. `project` and `version` are not required keys yet: add `requires_key` (or check after the
read) so a file without `project` is "not a Drift project", as `Project.cpp:1691` does today.
`SessionDoc::guides`, `loopWorkArea` and `mediaViewMode` are optional because the loader keeps the open
session's value when the key is missing (`AppControllerProject.cpp:261-270,273-276`); keep them optional.
`SessionDoc` has no `mediaGridMode` (D-decision in section 3); `migrateToV48` maps it first (R4).

### New API (in `Project.cpp` / `ProjectFile`-style non-template functions, per section 2 rule 1)

- `Expected<LoadedSave> readProjectFile(QByteArrayView)`: steps 1-6 of the load pipeline; returns
  `{Project project; std::optional<SessionDoc> session; std::optional<StoredHistory> history;
  std::optional<RecoveryMeta> recovery;}`. Replaces `ParsedProject::root`.
- `QByteArray writeProjectFile(const Project &, const SaveParts &, bool pretty)` where `SaveParts` holds
  `std::optional<SessionDoc>`, `std::optional<HistoryDoc>`, `std::optional<RecoveryMeta>`. A project-only
  file (farm task, interchange hand-off, snapshot) passes none of them.

### Call sites to flip

| Where | Today | At switch-over |
| :- | :- | :- |
| `AppControllerProject.cpp:56-66` `serializeProjectJson` | `m_project.toJson()` + `sessionJson()` merged key by key + `historyJson`, `QJsonDocument::Indented` | `writeProjectFile(m_project, {sessionDoc(), history}, true)` |
| `:71-103` `sessionJson` | `QJsonObject`; also writes `mediaGridMode` (`:79-81`) | return `SessionDoc`; drop `mediaGridMode`; `guides.sets` from `toGuideSet` per set |
| `:162-181` `parseProjectJson(QByteArray)` / `(QJsonObject)` | `QJsonDocument::fromJson`, `Project::fromJson(root)`, `ParsedProject::root` kept for session keys | one `readProjectFile`; `ParsedProject` carries `std::optional<SessionDoc>` instead of `root`. The `QJsonObject` overload goes (callers: `ProjectFileController.cpp:565` `request.document`, `:1361`, bundle load `:1552`, `ProjectFolderController`) |
| `:184-310` `applyParsedProject` | reads session keys from `root` incl. `playheadSeconds` (`:284-288`), `mediaGridMode` (`:254-258`), `undoHistorySettings` (`:302`) | read from `SessionDoc`; the R3/R4 fallbacks move to `migrateToV48` |
| `AppController::historyJson` (`:1566`, `ProjectCommands.cpp:95-130` `historyToJson`) | `QJsonArray` of `Project::toJson(false)`, steps as objects | build `HistoryDoc`: `states` = `toDoc(false)` per state, same dedup by `state->hash()` |
| `ProjectCommands.cpp:132-165` `historyFromJson` | `Project::fromJson(state)` per state | `Project::fromDoc(std::move(doc), originalVersion)` per state (pipeline step 6); the version comes from the save-file root |
| `ProjectCommands.cpp:7-13` `HistoryState::hash` | `Project::contentHash()` | unchanged call; `Project::contentHash` hashes `json::write(toDoc(false))` |
| `ProjectFileController.cpp:2293-2308` `writeRecoveryTemp` | project + session + `undoHistory` + `__recovery` merged, compact | `writeProjectFile(project, {session, history, RecoveryMeta{...}}, false)`; `meta` becomes `RecoveryMeta` through `writeRecoverySnapshot` (`:2328`) and its callers |
| `:2446-2460` `detectRecoveryFile`, `:220,320` sweep | `__recovery` at the root, `collectJsonStrings` over the whole tree | unchanged: `__recovery` stays at the v47 and v48 root and the string walk is recursive |
| `:565-575` `completeRequest` | `request.document` = merged `QJsonObject` | `BundleInfo`/`WriteRequest::document` -> `QByteArray` (raw JSON, `glz::raw_json` in the manifest struct), set from `writeProjectFile(..., false)`. Tests `tst_projectbundle.cpp:81,195,331`, `tst_skia.cpp:2421,2615` use `QJsonObject document` and must move in the same commit |
| `ProjectBundle.cpp:315-316,590` | `root.value("document").toObject()` / `{"document", request.document}` | `glz::raw_json` field; `isEmpty` check becomes empty bytes |
| `ProjectFileController.cpp:1361` | `QJsonDocument(project.toJson()).toJson(Compact)` then `parseProjectJson` | `writeProjectFile(project, {}, false)` |
| `ProjectFileController.cpp:1905`, `ProjectFolderController.cpp:297,359,453-454,601` | `toJson(true)` as `QJsonObject`, compared with `==` | compare `json::write(toDoc(true))` bytes; `currentDocument()` returns `QByteArray` |
| `ProjectFolder.cpp` (`splitProject(QJsonObject)`, `joinProject` -> `JoinResult::doc`) | `QJsonObject` tree; callers also in `HeadlessApp.cpp`, `McpProjectFolder.cpp`, `McpDispatcherExtended.cpp`, `ProjectLsp.cpp`, `ProjectTemplate.cpp`, `FarmCli.cpp`, `TemplateBatch.cpp`, `tst_farm.cpp`, `tst_interchange_vegas.cpp` | change `splitProject`/`joinProject`/`canonicalJson` to `glz::generic_i64` (keep `keyBefore`, own printer, 600-byte threshold via `json::write`) in one commit with those callers; `joinProject` yields a `ProjectDoc`-shaped value that `Project::fromDoc` reads. Needs the other files' owners, which is why it did not move in 4a |
| `ProjectSchema.cpp` | hand-written field lists | `glz::write_json_schema<>` per kind plus folder-only keys; keep `schemaDescribesEveryKeyTheWriterEmits` |
| `ProjectDiff.cpp:80-106,142-160,168` | `assetJson` / `clipJson` / `transitionJson` as `QJsonObject` | write `Clip`/`MediaAsset`/`Transition` to `glz::generic_i64` and walk `get_object()` (`fieldName` unchanged); `assetEdited` drops keys from the generic object and compares with `==`. `ProjectDiff.h` keeps `projectDiffToJson` unchanged |
| `AppControllerTimeline.cpp:96-148` `trackContentById`, `firstGeneratedClipChange` | walk `project.toJson(false)` | iterate `Project::tracks()` / `forEachTrackList`; compare clips and transitions by `json::write` bytes (no `Clip::operator==`), `generatedBy` and `locked` read from the struct |
| `AppControllerComposite.cpp:2170` | `clipJson(a) == clipJson(b)` | `json::write(a) == json::write(b)` |
| `BakeFingerprint.cpp:149-160` | `project.toJson(false)`, `background`/`tracks`/`sequences` objects, `clipUiKeys` removed (`:89,123`) | walk the generic value of `toDoc(false)` the same way, or write clips individually and erase `clipUiKeys` from the generic object. Output bytes change with v48, so bump the schema (D2 below) |
| `FarmCoordinator.cpp:152` | `QJsonDocument(project.toJson()).toJson(Compact)` | `writeProjectFile(project, {}, false)`; farm task file is `{version, project}` |
| `RenderTask.cpp:36-55`, `RenderQueue.cpp:274-281` (`m_snapshot()` bytes), `main.cpp:424-430`, `McpController.cpp:1588` | `QJsonDocument::fromJson` then `Project::fromJson` | `readProjectFile(bytes)` and use `.project`; the bundle branch in `RenderTask.cpp:36-45` reads `info->document` bytes. A task file written by an older worker is a v47 flat file: `readProjectFile` migrates it |

### Approved decisions to implement at switch-over (not applied in 4a)

- **D1.** A history snapshot file whose name no longer matches its content hash is "not a snapshot" and is
  pruned. Snapshot bytes are `Project::toCompactJson()` named by `Project::contentHash()` (SHA-256 of
  those bytes, `AppControllerProject.cpp:1705,1747`). In v48 `toCompactJson` is the compact `toDoc(false)`
  without a `version`, so a snapshot read back needs the document version wrapped in:
  `restoreSnapshot` (`:1844` `applyProjectJson(json)`) must parse it as `{version: kCurrentVersion, project: <bytes>}`, or
  write snapshots as a save file and hash those bytes. Mismatch handling, with the hash computed once
  per file (at most 32 files, `kMax` at `:1592`):
  - `pruneHistorySnapshots` (`:1590-1598`): remove every `*.json` whose `SHA-256(bytes) != completeBaseName()`
    before the `kMax` trim, so stale v47 files do not take slots;
  - `listSnapshots` (`:1788-1803`): skip a mismatched file;
  - `restoreSnapshot` (`:1816-1832`): the prefix match ignores a mismatched file.
- **D2.** Bump `kBakeSchemaVersion` from 1 to 2 (`BakeFingerprint.h:12`) in the same commit as the version
  bump, because the fingerprint input (`BakeFingerprint.cpp:149-160`) changes bytes.

### Other things the switch-over must keep identical

- The sidecar threshold and canonical order in the project folder (`ProjectFormat.h:34`, `keyBefore`).
- `MCP` views and goldens are regenerated, never edited by hand (`tests/data/mcp-golden`).
- Version pin in `tst_core.cpp` and the new `bump-project-format` tests belong to the switch-over commit.

### Left for the switch-over by the sources, shapes and tracking part

- **Stop writing `smooth` (D6).** `shapeStyleToJson` (`ShapeStyle.cpp`) still adds `smooth: true` to every
  mirrored or aligned vertex and removes `mode` for a mirrored one, so the bytes match v47. The `ShapeContour` meta
  already writes `mode` for every non-corner vertex and has no `smooth`; delete the `addSmooth` pass in the wrapper.
  `migrateShapeStyleJson` (S2) converts and drops `smooth` on read.
- **`ShapeStyle::layers`** still goes through `textShadingLayerToJson`/`FromJson` as `json::Generic` in `ShapeJson.h`;
  replace it with the `TextShadingLayer` meta once `TextJson.h` has it. Layers without an id are given one in
  `migrateShapeStyleJson`, not in the reader.
- **Transcript `createdAt`** is a `QString` in `TranscriptJson` (local time, no milliseconds, as v47). Move it to the
  `QDateTime` adapter.
- **Slices Part 4 calls** (all in `SourcesJson.h` or `ShapeJson.h`): `takeModel3dLegacyPoseJson` (S5, into
  `LegacyCarry`; it is meant to run before `migrateModel3dJson`), `migrateModel3dJson` (E1, S6, S7),
  `migrateVectorJson`, `migratePdfJson`, `migrateProceduralJson` (E1), `migrateShapeStyleJson` (S1-S4, E1).
- **Wrappers hosted in a borrowed `.cpp`** because this part may not add files to `CMakeLists.txt`:
  `toJson(MotionTracker)`/`motionTrackerFromJson` and the tracker enum strings are in `GuideSet.cpp`;
  `toJson(SourceRange/SourceMarker)`/`source*FromJson` are in `Transcript.cpp`. Move them with their
  `TrackingJson.h`/`SourcesJson.h` meta when the wrappers are removed.
- **Enum strings** `tangentMode*` (`ShapeStyle.cpp`), `guideKind*` (`GuideSet.cpp`) and `motionTracker*`/`trackerTargetMode*`
  (`GuideSet.cpp`) are now out of line and built from the meta name tables.
