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

## Not confirmed

- `enumeration` / `defaultValue` schema output, and `glz::meta<T>::required`.
- Behaviour with MSVC / clang-cl (only GCC 16 built and ran; clang 23 `-fsyntax-only` passed).
- Whether MCP clients accept `$ref` + sibling keywords and `$defs` names such as `int32_t`
  (the schema is valid 2020-12; older draft-07 consumers ignore siblings of `$ref`).
