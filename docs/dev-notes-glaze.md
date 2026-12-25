# Glaze notes (v9.1.0, vendored)

Findings from reading `third_party/glaze/include/glaze` while writing `src/core/base/Json.h`.
Paths are relative to `third_party/glaze/include/glaze/`. "Verified" means exercised in
`tests/tst_json.cpp` or a scratch program with GCC 16; everything else was read from source only.

## Custom serialisation

- **`glz::meta<T>::value = glz::custom<read, write>`** (`core/wrappers.hpp`, dispatch in
  `core/custom.hpp`). Whole-type adapter. `read` must be a non-generic lambda `(T&, Input)` or
  `(T&, Input, glz::context&)`; `write` is `(const T&) -> X`. Glaze derives the schema type and the
  variant category from `Input` (`core/custom_meta.hpp`, `custom_read_input_type`). Function
  pointers are not inspected, only lambdas (`is_invocable_concrete` needs `operator()`). Verified.
- Errors from a custom read: set `ctx.error = glz::error_code::...` and
  `ctx.custom_error_message` (a `std::string_view`, so it must point at a literal). Verified.
- **`glz::to<glz::JSON, T>` / `glz::from<glz::JSON, T>`** with
  `template <auto Opts> static void op(value, glz::is_context auto&& ctx, auto&& it, auto end)`
  (read) and `op(value, ctx, auto&&... args)` (write). Delegate with
  `glz::parse<glz::JSON>::op<Opts>(x, ctx, it, end)` / `glz::serialize<glz::JSON>::op<Opts>(x, ctx, args...)`.
  A full specialisation beats Glaze's constrained partial ones; use it when a `glz::meta` would
  be ambiguous (QByteArray, which Glaze already sees as a string). Verified.
- `glz::meta<T>::mimic = std::string;` (`core/meta.hpp:896`) marks a type as string-like for
  variants and map keys. Not used.
- Pitfall: Glaze picks a container's reader from concepts, so Qt containers can land in the wrong
  one. `QList<int>` satisfies `emplaceable` (`QList::emplace(qsizetype, ...)`) and gets no reader;
  `QString`, `QMap`, `QHash` are plain ranges (arrays of values). `Json.h` handles all of these.
- Pitfall: reflected structs must have linkage. Clang rejects aggregates in an anonymous
  namespace (`get_name.hpp`: "used but not defined ... does not have linkage"). Verified.

## Options (`core/opts.hpp`)

- `glz::opts` fields: `error_on_unknown_keys = true`, `skip_null_members = true`, `prettify`,
  `error_on_missing_keys = false`, `null_terminated = true`, `comments`, `minified`, `partial_read`.
- Extra options are fields on a struct derived from `glz::opts` (listed in comments in
  `core/opts.hpp`): `validate_trailing_whitespace`, `error_on_missing_array_elements` (tuples and
  `glz::array` only, **not** `std::array`), `indentation_width` (default 3), `skip_default_members`,
  `bools_as_numbers`, `concatenate`, ... Verified for the first three.
- `null_terminated` must be false for a `std::string_view` / `QByteArrayView` input that is not
  null terminated (Glaze only clears it itself for resizable buffers, `core/read.hpp:62`). Verified.
- **`std::optional` + `skip_null_members`** (default on): empty optionals are not written; a
  missing key leaves the optional empty. Verified.
- **Skip-if-default: yes, two ways.**
  - `skip_default_members = true` option (`core/opts.hpp:532`, `core/reflect.hpp:596`): skips
    members equal to the *type's* zero value (0, false, empty string/range), not the struct's
    initialiser. Adapted Qt types (`glz::custom`) are not skipped: an empty QString was still
    written; an empty QStringList was skipped. Verified.
  - `glz::meta<T>::skip_if(auto&& value, std::string_view key, const glz::meta_context&) -> bool`
    (`core/meta.hpp:723`, `json/write.hpp:2554`): runtime per-field predicate, so it can compare
    against a default-constructed `T`. It is instantiated for every field type; guard with
    `if constexpr`. Verified.
- **Unknown keys:** `error_on_unknown_keys = true` errors with `unknown_key`. **Capture: yes**,
  via `glz::meta<T>::unknown_read = &T::extra` / `unknown_write = &T::extra` (member map, e.g.
  `std::map<std::string, glz::generic>`, or a member function), `json/read.hpp:68`,
  `json/write.hpp:2473`. Capture only runs with `error_on_unknown_keys = false`. Verified (read and write back) with an explicit
  `glz::meta<T>::value = glz::object(...)` beside it; not tried on a purely reflected struct.

## Errors

- `glz::read<Opts>(value, buffer)` returns `glz::error_ctx` (`ec`, `count`, `custom_error_message`).
- `glz::format_error(ec, buffer)` (`core/reflect.hpp:3430`) gives `"line:col: code"`, the source
  line, a caret, and the custom message. Example:
  `1:28: constraint_violated\n   {"title":"t","color":"blue"}\n   ^ expected a colour ...`. Verified.
- Unknown-key error points at the key, wrong-type error at the value
  (`parse_number_failure` for a string where an int was expected). Verified.

## std::variant (`json/read.hpp:3300`)

- Auto-deduced when the alternatives have at most one of each JSON kind (bool, number, string,
  array, object). Objects can also be told apart by `glz::meta<T>::tag` + `ids`
  (`core/meta.hpp:706`), or by unique key sets.
- `glz::custom` types count only as bool / number / **string** by their read input type. A custom
  type that reads an array or object (QPointF, QMap adapters) is not classified, so
  `std::variant<double, QPointF>` will not deduce. `variant<double, QString, bool>` does. Verified
  for the QString case only.

## Generic value

- **`glz::generic`** (`json/generic_fwd.hpp:656`, f64 numbers), `glz::generic_i64` (int64 then
  double), `glz::generic_u64`; `glz::json_t` is a deprecated alias. `.data` is a
  `std::variant<std::nullptr_t, [int64_t,] double, std::string, bool, array_t, object_t>`;
  `object_t` is `glz::ordered_small_map` (insertion order). `Json.h` maps QVariant through
  `generic_i64` so integers keep 64-bit precision. Verified.

## JSON Schema (`json/schema.hpp`)

- **`glz::write_json_schema<T, Opts = glz::opts{}>()`** -> `glz::expected<std::string, glz::error_ctx>`
  (`json/schema.hpp:1395`). `additionalProperties: false` on structs; `required` only from
  `glz::meta<T>::required` (`schema.hpp:1054`). Verified.
- **Per-field metadata:** specialise `glz::json_schema<T>` (`core/meta.hpp:50`), or nest
  `struct glaze_json_schema` in `T`, with one `glz::schema` member per field name:
  `glz::schema opacity{.description = "...", .minimum = 0.0, .maximum = 1.0};`.
  `glz::schema` fields (`schema.hpp:157`): `title`, `description`, `defaultValue`, `deprecated`,
  `examples`, `readOnly`, `writeOnly`, `constant`, `minLength`, `maxLength`, `pattern`, `format`,
  `minimum`, `maximum`, `exclusiveMinimum`, `exclusiveMaximum`, `multipleOf`, `minItems`,
  `maxItems`, `uniqueItems`, `enumeration` (the `enum` keyword), ... A misspelt field name is a
  `static_assert`. Verified for `description`, `minimum`, `maximum`; `enumeration` and
  `defaultValue` read from source only.
- Shape of the output (verified): numbers become `{"$ref": "#/$defs/double"}` with the field's own
  metadata beside the `$ref`; strings are inline `{"type": "string"}` or a `$ref` to a def named
  after the type (`QString`); `std::optional<X>` is `anyOf: [X, {"type": "null"}]`; tuples get
  `prefixItems`, `items: false`, `maxItems` (no `minItems`).
- Custom types: schema comes from the read lambda's input type. To override, specialise
  `glz::detail::to_json_schema<T>` with `template <auto Opts> static void op(auto& s, auto& defs)`
  (done for QVariant, whose derived schema had `$defs` named like `std::vector<glz::generic>`).
  Def names come from `glz::meta<T>::name` or the compiler's type name.

- **Required keys:** with `error_on_missing_keys = true`, every member that is not nullable
  (`std::optional`, pointers) is required on read (`missing_key`, with the key name in
  `custom_error_message`, `json/read.hpp:3004`) and is listed in the schema's `required`
  (`requires_key`, `core/common.hpp:867`) when the same option is passed to
  `write_json_schema`. A member initialiser does not make a key optional. Verified.
- `enumeration` and `defaultValue` are written as `enum` and `default`. `defaultValue` is a
  variant of bool, int64, uint64, double and `std::string_view`: a bare `"txt"` converts to
  **bool**, so write `std::string_view("txt")`. Verified.
- Glaze enums (`glz::meta<E>::value = glz::enumerate(a, b)`) get `oneOf: [{const, title}]`;
  `McpOpThunk.h` overrides that to `{"type": "string", "enum": [...]}`. Automatic enum
  reflection (`reflect_enums`) needs C++26 reflection, so every enum needs its `glz::meta`.
- **No base-class members.** Pre-C++26 reflection uses structured bindings
  (`reflection/to_tuple.hpp`), which fail when members are split between a base and a derived
  class. Only the P2996 path "supports inheritance". Read from source.
- `std::optional<X>` props: string and bool inline as `{"anyOf": [{"type": "string"}, {"type":
  "null"}]}`; numbers as `anyOf: [{"$ref": "#/$defs/int32_t"}, {"type": "null"}]`, with
  `$defs.int32_t` carrying the type's full range as minimum/maximum. Glaze adds a top-level
  `title` (the C++ type name). Verified. The registry compacts this once per op
  (`compactSchema` in `McpOpRegistry.cpp`): `$ref`s are inlined and `$defs` dropped,
  `anyOf [T, null]` becomes `T`, `type: [T, "null"]` becomes `T`, type-range bounds and all
  `title`s go. A `.minimum`/`.maximum` set in `glz::schema` is kept unless it equals a type limit
  (±2^31, 2^32 - 1, ±2^63, float/double max).

## Migrating an MCP op to typed args

Every op lives in the registry (`src/app/mcp/args/`); the catalog lists them from `registeredOps()`
and `McpDispatcher::checkOp` and `applyOneUnchecked` dispatch through `registeredOp`. The homepage
tools (`HomepageOps.cpp`) and the stdio bridge's tools (`BridgeOps.cpp`) are built the same way. A
registry op's args are
parsed strictly: a wrong type, an unknown key or a missing required key is
`{ok:false, error:"bad_args", detail}`, where detail names the key, for example
`unknown key "bogus"; set_duration takes clip, duration, index, track`,
`missing required key "duration"`,
`bad value for "format" (unexpected_enum); expected one of txt, csv, json`.
There is no numeric-string or bool-string leniency, no case folding of enums, no aliases and no
`ignored` list.

Files, one pair per toolbox, already created and wired in (`McpOpRegistry.h/.cpp`, the
includes and `friend` declarations in `McpDispatcher.h`, `CMakeLists.txt`):

- `args/<Toolbox>Args.h`: the Args structs (and enums). Plain C++ and Qt only, no Glaze, because
  `McpDispatcher.h` includes it.
- `args/<Toolbox>Ops.cpp`: `glz::meta` for the enums, `glz::json_schema` metadata for each Args,
  and `add<Toolbox>Ops`, which registers the ops in catalog order. Include `McpOpThunk.h` only
  here: each op costs one strict reader and one schema writer to compile.

Steps for one op:

1. Add `struct <Op>Args` to `args/<Toolbox>Args.h`, one member per schema property, named
   exactly as the JSON key:
   - required: a plain member (`double duration{};`). The initialiser is not a default.
   - optional: `std::optional<T>`. Where today's handler has a default, keep it in the handler
     (`args.ripple.value_or(true)`) and state it in the schema (`.defaultValue = true`).
   - clip / track / index: copy the three `ClipRefArgs` members (`McpArgs.h`); reflection can't
     see base-class members, so they are repeated, not inherited.
   - a fixed set of strings: an `enum class` with a `glz::meta` in the `.cpp`. The handler maps it
     back to a string with a `switch` if the reply needs the name.
   - JSON that is really one of several kinds (`asset`: id string or bin index):
     `std::variant<int, QString>`; Glaze picks the alternative from the JSON kind (see
     std::variant above; a `glz::custom` type that reads an array or object can't be told apart).
   - nested objects: another struct; lists: `QList<T>` / `QStringList`; free-form JSON: `QVariant`
     or `QVariantMap`.
   - type: `QString`, `int`, `double`, `bool`; `QPointF` and friends as in `Json.h`.
   - a key that is a C++ keyword (`return`, `default`, ...): name the member `return_` and rename
     it in the `.cpp` with `glz::meta<XxxArgs> { using T = ...; static constexpr auto modify =
     glz::object("return", &T::return_); };`. The other members stay reflected, and the
     `glz::json_schema` member keeps the C++ name (`return_`). Verified.
2. In `args/<Toolbox>Ops.cpp`, specialise `glz::json_schema<<Op>Args>` with one `glz::schema`
   member per field, named like the field (a misspelt name is a static_assert). Copy the
   description from the legacy row. Designated initialisers must follow `glz::schema`'s member
   order: `description`, `defaultValue`, ..., `minimum`, `maximum`, `exclusiveMinimum`, ...,
   `enumeration` last. Clip refs use `kClipRefClip`, `kClipRefTrack`, `kClipRefIndex`.
   `.minimum`/`.maximum` only document the range: the handler still checks it.
3. Append `makeOp<&McpDispatcher::op<Op>>({...})` to `add<Toolbox>Ops` with name, toolbox,
   when, description (copied from the legacy row; adjacent string literals are fine) and the
   flags the row had (`readOnly`, `destructive`, `idempotent`, in that order in the row).
4. Change the handler to `QJsonObject op<Op>(const <Op>Args &args)` (add `const` if the
   op is read-only and the old one was) and read fields from the struct instead of
   `jsonInt`/`jsonNumber`/`jsonBool`/`argString`. Handlers stay private: `add<Toolbox>Ops` is a
   friend of `McpDispatcher`. An existing handler keeps its declaration where it is (edit that
   line). A handler that was an inline `if (tool == ...)` block in `applyOneExtended` becomes a
   member function: declare it in the toolbox's section at the end of `McpDispatcher`'s private
   part and define it in the toolbox's section above `applyOneExtended` in
   `McpDispatcherExtended.cpp`. A handler shared by several ops (`opProxies`, `opBakes`) is split
   into one per op. Clip refs:
   `resolveClip(clipRef(args))`, `clipRefError(clipRef(args))`, and
   `resolveClip(ClipRefArgs{.clip = id})` to re-find a clip by id. Keep the handler's own checks
   (ranges, `> 0`, ...), which Glaze doesn't do. Where the legacy op trimmed strings
   (`argString`), keep trimming.
5. Delete the `if (tool == "...")` branch, and any special case for the op in `checkOp` /
   `dryRunOp` that the strict parse now covers. In `applyOneExtended`, delete the block but keep
   the blank line between it and the next one, so two agents deleting neighbouring blocks don't
   touch adjacent lines. Leave the legacy `Op` row in `McpCatalog.cpp` / `.inl` alone.
6. Fix tests that relied on leniency (numeric strings, aliases, `ignored`), and add or extend one
   for a strict error if the op had none.

`set_duration` after migration:

```cpp
// args/TimelineArgs.h
struct SetDurationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double duration{};
};

// args/TimelineOps.cpp
template <>
struct glz::json_schema<drift::mcp::SetDurationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema duration{.description = "Seconds", .exclusiveMinimum = 0.0};
};

void addTimelineOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSetDuration>({   // private: addTimelineOps is a friend
        .name = "set_duration",
        .toolbox = "timeline",
        .when = "Change timeline length",
        .description = "Set the clip's timeline duration in seconds. ...",
    }));
}

// tools/McpDispatcher.cpp
QJsonObject McpDispatcher::opSetDuration(const SetDurationArgs &args)
{
    const ClipRef ref = resolveClip(clipRef(args));
    if (!ref.valid())
        return clipRefError(clipRef(args));
    if (args.duration <= 0)
        return err("bad_args", QStringLiteral("duration must be > 0"));
    ...
}
```

An enum with a default (`export_chapters`, `args/ProjectOps.cpp`):

```cpp
enum class ChapterFormat { txt, csv, json };            // ProjectArgs.h
struct ExportChaptersArgs { std::optional<ChapterFormat> format; std::optional<QString> path; };

template <>                                              // ProjectOps.cpp
struct glz::meta<drift::mcp::ChapterFormat>
{
    using enum drift::mcp::ChapterFormat;
    static constexpr auto value = glz::enumerate(txt, csv, json);
};
template <>
struct glz::json_schema<drift::mcp::ExportChaptersArgs>
{
    schema format{.description = "...", .defaultValue = std::string_view("txt")};
    schema path{.description = "Optional absolute output file path"};
};
// handler: const ChapterFormat format = args.format.value_or(ChapterFormat::txt);
```

### Pitfall: no `std::optional<QStringList>` (clang)

Clang rejects `std::optional<QStringList>` (any `std::optional<QList<QString>>`) in a reflected
struct with "call to member function 'append' is ambiguous". Glaze counts members by brace-
initialising with `glz::detail::any_t`, which converts to anything, so QList's Qt 5 compatibility
constructor `QList(const String &)` (enabled when `String` converts to `QString`) is instantiated
and its `append(str)` is ambiguous. GCC does not instantiate it, so a GCC build hides the error.
Use `std::optional<std::vector<QString>>` and convert in the handler. A non-optional `QStringList`
member is fine.

### Pitfall: moving an inline block into a handler (found in wave 1)

`applyOneExtended` blocks often call a local lambda declared earlier in the function (for example
`reply`, which the proxy ops used). When you move a block into an `opXxx` handler, check every
helper it calls still exists in the new scope, and make sure every path ends in a `return`. GCC
only warns about a missing return under `-Werror=return-type` in a full build, and clang
`-fsyntax-only` does not report it at all.

### Range checks

Don't add per-handler min/max checks. `runRegisteredOp` enforces the `minimum`/`maximum`/
`exclusiveMinimum`/`exclusiveMaximum` left in the compacted schema for every op, including at
`dry_run` (the handler does not run). Declare the range in the schema metadata only. A value
outside the range is `bad_args` with `key must be min..max` (or `min or more` / `max or less`
when only one bound is set).

## Migration map

Line numbers as of Phase 2a. "Dispatched in" is the `if (tool == ...)` line; for
`McpDispatcher.cpp` that is the `applyOneUnchecked` chain, where each toolbox's branches are one
contiguous run, and the handler bodies (`McpDispatcher::opXxx`) are elsewhere in the same file.
In `McpDispatcherExtended.cpp` most handlers are inline blocks of `applyOneExtended`, and the
toolboxes are interleaved through the whole function. Rows are listed for reference only:
nobody edits them before the clean-up.

| Toolbox | Ops | Dispatched in `McpDispatcher.cpp` | in `McpDispatcherExtended.cpp` | Rows in `McpCatalog.cpp` | Rows in `.inl` | Not dispatched by `tool ==` |
|:-|-:|:-|:-|:-|:-|:-|
| media | 32 | 6 (1270–1280) | 26 (932–3938) | 15 (614–748) | 17 (2–2074) | |
| timeline | 73 | 22 (1282–1324) | 50 (1768–4501) | 33 (759–1100) | 40 (128–1948) | set_duration |
| canvas | 29 | 2 (1326–1328) | 27 (2174–5133) | 2 (1105–1136) | 27 (318–2263) | |
| playback | 11 | 5 (1330–1338) | 6 (1131–4494) | 10 (1141–1212) | 1 (1944–1944) | |
| text | 34 | 2 (1340–1342) | 32 (2510–4975) | 5 (1218–1247) | 29 (535–2065) | |
| effects | 41 | 14 (1344–1370) | 27 (3520–4829) | 14 (1257–1382) | 27 (1270–2182) | |
| project | 28 | 15 (1372–1400) | 12 (1638–4836) | 19 (1390–1583) | 9 (74–2197) | export_chapters |
| keyframes | 12 | 11 (1402–1422) | 1 (3688–3688) | 11 (1599–1715) | 1 (1340–1340) | |
| speed | 4 | 3 (1424–1428) | 1 (3709–3709) | 3 (1723–1741) | 1 (1351–1351) | |
| ui | 11 | 5 (1430–1438) | 6 (4199–5090) | 9 (1745–1818) | 2 (1767–1872) | |
| shapes | 6 | – | 6 (2987–3184) | – | 6 (518–562) | |
| motion | 8 | – | 8 (2730–2854) | – | 8 (714–806) | |
| model3d | 4 | – | 4 (2869–2928) | – | 4 (955–1011) | |
| subtitles | 15 | – | 15 (3198–4596) | – | 15 (1054–1994) | |
| segmentation | 10 | – | 10 (3727–3809) | – | 10 (1360–1431) | |
| ai | 21 | – | 21 (3509–5126) | – | 21 (1435–2405) | |
| audio | 24 | – | 24 (3981–5299) | – | 24 (1564–2599) | |
| scene | 9 | – | 9 (4120–5164) | – | 9 (1691–2287) | |
| multicam | 5 | – | 5 (5323–5355) | – | 5 (2617–2631) | |
| market | 10 | – | 10 (5362–5380) | – | 10 (2634–2734) | |
| transcript | 6 | – | 6 (3347–3411) | – | 6 (1162–1253) | |
| voice | 12 | – | 12 (3423–3454) | – | 12 (2293–2384) | |
| procedural | 8 | – | 8 (4839–5001) | – | 8 (811–936) | |
| generators | 3 | – | 3 (4851–4920) | – | 3 (869–895) | |

No op is dispatched anywhere else: `McpController.cpp` and the `tools/Mcp*.cpp` helpers are
called from these branches. `market_download` is an alias of `market_install` (`canonicalOp`).

### Splitting the work between agents

Assign **by toolbox**, not by file. Each toolbox owns its `args/` pair and its sections in
`McpDispatcher.h` and `McpDispatcherExtended.cpp`, and nobody edits the catalog rows, so the
only shared lines are the ones each op already owns: its branch, its handler, its existing
declaration. Splitting by file instead would put several agents in the same `args/` files.

What can still conflict:

- `applyOneUnchecked` in `McpDispatcher.cpp` has one-line branches with no blank lines, and the
  ten toolboxes there sit in this order: media, timeline, canvas, playback, text, effects,
  project, keyframes, speed, ui. Two neighbouring toolboxes deleting their last and first
  branches touch adjacent lines. The existing handler declarations in `McpDispatcher.h` are
  grouped the same way. To avoid this entirely, run those ten in two waves so neighbours never
  overlap: **wave 1** media, canvas, text, project, speed; **wave 2** timeline, playback,
  effects, keyframes, ui. The other 14 toolboxes (dispatched only in `McpDispatcherExtended.cpp`)
  can run in either wave. Otherwise the conflict is delete/delete: keep both.
- `applyOneExtended`: none, provided agents keep the blank separator lines (step 5).

Small toolboxes (generators, model3d, speed, multicam, shapes, transcript, motion, procedural)
can share an agent. timeline (73 ops) and effects (41) are the largest; timeline can be split
between two agents by dispatch file, with the `McpDispatcher.cpp` half in its wave and both
appending to `TimelineOps.cpp` in different, pre-agreed places, or run one after the other.

## Not confirmed

- `glz::meta<T>::required`.
- Behaviour with MSVC / clang-cl (only GCC 16 built and ran; clang 23 `-fsyntax-only` passed).
- Whether MCP clients accept `$ref` + sibling keywords and `$defs` names such as `int32_t`
  (the schema is valid 2020-12; older draft-07 consumers ignore siblings of `$ref`).
