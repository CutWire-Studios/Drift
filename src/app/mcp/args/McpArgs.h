#pragma once

#include "app/mcp/protocol/McpJson.h"

#include <QString>

#include <optional>

// Shared pieces of the typed op args in args/*Args.h. These headers hold plain structs only: the
// Glaze code that parses them and writes their schema lives in args/*Ops.cpp, so the dispatcher
// files that include them don't pay for it.

namespace drift::mcp {

// The clip reference most clip ops take: clip (uuid), or track + index. Glaze reflects a struct
// through structured bindings, which can't see a base class's members, so each op's Args repeats
// these three fields (with kClipRefSchema in McpOpThunk.h) and passes clipRef(args) on.
struct ClipRefArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

template <class Args>
ClipRefArgs clipRef(const Args &args)
{
    return {args.clip, args.track, args.index};
}

// clipRefError(QJsonObject) for typed args: the same replies.
inline QJsonObject clipRefError(const ClipRefArgs &ref)
{
    const QString id = ref.clip.value_or(QString()).trimmed();
    if (!id.isEmpty()) {
        return err("not_found",
                   QStringLiteral("clip %1 not found — re-read inspect({clips:true}); ids change after "
                                  "set_speed_curve/undo")
                       .arg(id));
    }
    if (ref.track && ref.index)
        return err("not_found", QStringLiteral("no clip at track %1 index %2").arg(*ref.track).arg(*ref.index));
    return err("bad_args", QStringLiteral("clip (uuid from inspect({clips:true})) or track+index required"));
}

} // namespace drift::mcp
