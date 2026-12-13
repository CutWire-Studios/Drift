#pragma once

#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/protocol/McpJson.h"
#include "core/base/Json.h"

#include <string>
#include <type_traits>

// The Glaze side of the op registry: include it only from args/*Ops.cpp. Each makeOp<Handler>
// instantiates one strict reader and one JSON Schema writer for the handler's Args, which is what
// makes these files slow to compile, so they are split per toolbox.

namespace drift::mcp {

namespace detail {

// Json.h's strict read (unknown keys, wrong types and trailing text are errors), and every
// member that is not a std::optional is a required key.
inline constexpr auto kArgsReadOpts = [] {
    auto o = drift::json::detail::kReadOpts;
    o.error_on_missing_keys = true;
    return o;
}();

// The same rule fills the schema's "required".
inline constexpr glz::opts kArgsSchemaOpts{.error_on_missing_keys = true};

template <class F>
struct HandlerArgs;
template <class C, class A>
struct HandlerArgs<QJsonObject (C::*)(const A &)>
{
    using type = A;
    using self = C;
};
template <class C, class A>
struct HandlerArgs<QJsonObject (C::*)(const A &) const>
{
    using type = A;
    using self = C;
};
template <class A>
struct HandlerArgs<QJsonObject (*)(const A &)>
{
    using type = A;
    using self = void;
};

// Defined in McpOpRegistry.cpp, so QJsonDocument parsing isn't instantiated per op.
QJsonObject schemaObject(const std::string &json);

template <class Args, auto Handler>
QJsonObject runOp(void *self, QByteArrayView json, ArgsParseError *error)
{
    Args args{};
    const std::string_view text(json.data(), size_t(json.size()));
    if (const auto ec = glz::read<kArgsReadOpts>(args, text)) {
        *error = {glz::meta<glz::error_code>::keys[uint32_t(ec.ec)], ec.custom_error_message, qsizetype(ec.count)};
        return {};
    }
    if (!self)
        return ok();
    if constexpr (std::is_member_function_pointer_v<decltype(Handler)>)
        return (static_cast<typename HandlerArgs<decltype(Handler)>::self *>(self)->*Handler)(args);
    else
        return Handler(args);
}

template <class T>
concept ArgsEnum = glz::glaze_enum_t<T> && std::is_enum_v<T>;

} // namespace detail

// An op whose handler is a McpDispatcher (or StdioBridge) member taking `const XxxArgs &`:
//   ops.append(makeOp<&McpDispatcher::opSetDuration>({.name = "set_duration", ...}));
// A homepage tool that needs no dispatcher state may use a free function of the same shape.
template <auto Handler>
RegisteredOp makeOp(const OpSpec &spec)
{
    using Args = typename detail::HandlerArgs<decltype(Handler)>::type;
    // Writing a schema for a reflected struct reports no error.
    return {spec, detail::schemaObject(*glz::write_json_schema<Args, detail::kArgsSchemaOpts>()),
            &detail::runOp<Args, Handler>};
}

// Schema metadata for the clip / track / index fields of ClipRefArgs (McpArgs.h), for an Args
// struct's glz::json_schema: `glz::schema clip = kClipRefClip;` and so on.
inline const glz::schema kClipRefClip{
    .description = "Clip UUID from inspect({clips:true}) — preferred, stable across edits. Required unless "
                   "both track and index are given; with neither the op fails not_found (it does not fall "
                   "back to the selection)."};
inline const glz::schema kClipRefTrack{
    .description = "Track index if clip is omitted (0 = top). Positional — shifts when tracks are added or reordered."};
inline const glz::schema kClipRefIndex{.description = "Clip index on that track if clip is omitted"};

} // namespace drift::mcp

// An enum's schema as {"type": "string", "enum": [...]}, the form MCP clients and the old
// hand-written schemas use, instead of Glaze's oneOf of {const, title} rows. glz::meta<E> with
// glz::enumerate(...) gives the names.
template <drift::mcp::detail::ArgsEnum T>
struct glz::detail::to_json_schema<T>
{
    template <auto Opts>
    static void op(auto &s, auto &)
    {
        // This specialization is defined outside namespace glz. GCC does not search that
        // namespace for an unqualified name here; Clang does. glz::sv is std::string_view.
        s.type = glz::sv{"string"};
        std::vector<glz::sv> names;
        for (const glz::sv name : glz::reflect<T>::keys)
            names.push_back(name);
        s.enumeration = std::move(names);
    }
};
