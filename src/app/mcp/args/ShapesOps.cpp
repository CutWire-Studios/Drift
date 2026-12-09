#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/ShapesArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::ListShapesArgs>
{
    schema q{.description = "Case-insensitive substring over id/label/cat"};
};

template <>
struct glz::json_schema<drift::mcp::ListStickersArgs>
{
    schema q{.description = "Case-insensitive substring over id/label/cat"};
};

template <>
struct glz::json_schema<drift::mcp::ListEmojiArgs>
{
    schema q{.description = "Case-insensitive substring over name, group and keywords"};
    schema group{.description = "Exact group name from the groups list"};
    schema limit{.description = "Max rows", .defaultValue = 50, .minimum = 1.0, .maximum = 2000.0};
};

template <>
struct glz::json_schema<drift::mcp::AddShapeArgs>
{
    schema shape{.description = "Shape id from list_shapes"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema track{.description = "Optional destination track; omitted picks or creates one"};
};

template <>
struct glz::json_schema<drift::mcp::AddStickerArgs>
{
    schema sticker{.description = "Sticker id from list_stickers"};
    schema at{.description = "Start seconds (default: playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::AddEmojiArgs>
{
    schema emoji{.description = "The emoji character itself, e.g. 🎬"};
    schema name{.description = "Optional display name for the clip"};
    schema track{.description = "Graphic track to place on (default: the first free one)"};
    schema at{.description = "Start seconds (default: playhead)"};
};

namespace drift::mcp {

void addShapesOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opListShapes>({
        .name = "list_shapes",
        .toolbox = "shapes",
        .when = "Find a shape id before add_shape",
        .description = "Returns {shapes:[{id, label, cat, kind, aspect}], n} — cat is basic|arrows|bubbles|fun, "
                       "aspect the default box width/height. Use id with add_shape or as set_shape_style style.kind.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListStickers>({
        .name = "list_stickers",
        .toolbox = "shapes",
        .when = "Find a sticker id before add_sticker",
        .description = "Returns {stickers:[{id, label, cat}], n}. Use id with add_sticker.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListEmoji>({
        .name = "list_emoji",
        .toolbox = "shapes",
        .when = "Search emoji by name or group before add_emoji",
        .description = "Returns {emoji:[{id, label, cat}], n, groups:[…]} — id IS the emoji character, which is what "
                       "add_emoji takes. q or group is required (the full catalog is ~1900 rows); q also matches "
                       "hidden keywords.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddShape>({
        .name = "add_shape",
        .toolbox = "shapes",
        .when = "Place a shape",
        .description = "Add a builtin shape clip (5 s, centred), creating a shape track when needed. Returns "
                       "{id, track, index}; an unknown id fails not_found. Style it afterwards with "
                       "set_shape_style (layers fill + stroke, geometry knobs) and animate with set_keyframe "
                       "shape.<key>.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddSticker>({
        .name = "add_sticker",
        .toolbox = "shapes",
        .when = "Place a sticker",
        .description = "Add a sticker clip, creating a track when needed. Returns {id, track, index}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddEmoji>({
        .name = "add_emoji",
        .toolbox = "shapes",
        .when = "Put an emoji character on the timeline",
        .description = "Add an emoji clip. Takes the emoji CHARACTER (e.g. \"🎬\"), not a catalog id. Graphics share "
                       "one track type, so with the target span already occupied this stacks onto its own lane "
                       "rather than sliding down the timeline; pass track to choose one. Returns {id, track, index}.",
    }));
}

} // namespace drift::mcp
