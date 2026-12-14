#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/MotionArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::VectorFit>
{
    using enum drift::mcp::VectorFit;
    static constexpr auto value = glz::enumerate(contain, cover, stretch);
};

template <>
struct glz::meta<drift::mcp::VectorLoop>
{
    using enum drift::mcp::VectorLoop;
    static constexpr auto value = glz::enumerate(hold, loop, pingpong, hide);
};

template <>
struct glz::meta<drift::mcp::AddLottieArgs>
{
    using T = drift::mcp::AddLottieArgs;
    static constexpr auto modify = glz::object("slots", &T::slots_);
};

template <>
struct glz::meta<drift::mcp::AddSvgArgs>
{
    using T = drift::mcp::AddSvgArgs;
    static constexpr auto modify = glz::object("slots", &T::slots_);
};

// Explicit fields skip Glaze's aggregate member count, which on MSVC 14.52 tests
// optional<QVariant> against QVariant constructors taking incomplete Qt types and fails.
template <>
struct glz::meta<drift::mcp::SetLottieSlotArgs>
{
    using T = drift::mcp::SetLottieSlotArgs;
    static constexpr auto value =
        glz::object("clip", &T::clip, "track", &T::track, "index", &T::index, "name", &T::name, "value", &T::value);
};

template <>
struct glz::json_schema<drift::mcp::AddLottieArgs>
{
    schema json{.description = "Lottie JSON text, or an absolute path to a .json file"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema track{.description = "Optional destination graphic track; omitted picks or creates one"};
    schema duration{.description = "Clip length in seconds (default: the animation's own length)"};
    schema fit{.description = "How the animation fills the clip box (default contain)",
               .defaultValue = std::string_view("contain")};
    schema loop{.description = "Past the animation's end: hold the last frame, loop, ping-pong, or hide (default hold)",
                .defaultValue = std::string_view("hold")};
    schema offset{.description = "Seconds into the animation at the clip's start (default 0)", .defaultValue = 0.0};
    schema slots_{.description = "Slot overrides {id: value}, typed as in set_lottie_slot"};
    schema name{.description = "Clip name (default: the document's title)"};
};

template <>
struct glz::json_schema<drift::mcp::AddSvgArgs>
{
    schema svg{.description = "SVG text, or an absolute path to a .svg file"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema track{.description = "Optional destination graphic track"};
    schema duration{.description = "Clip length in seconds (default 5)"};
    schema fit{.description = "How the drawing fills the clip box (default contain)",
               .defaultValue = std::string_view("contain")};
    schema slots_{.description = "Overrides {key: value}: svg.fill / svg.stroke (colour), svg.strokeWidth / "
                                "svg.opacity (number), svg.<id>.<fill|stroke|strokeWidth|opacity|visible>"};
    schema name{.description = "Clip name"};
};

template <>
struct glz::json_schema<drift::mcp::InspectLottieArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema json{.description = "Lottie JSON text"};
    schema svg{.description = "SVG text"};
    schema path{.description = "Absolute .json or .svg path"};
};

template <>
struct glz::json_schema<drift::mcp::SetLottieSourceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema json{.description = "Lottie JSON text"};
    schema svg{.description = "SVG text"};
    schema path{.description = "Absolute .json or .svg path"};
};

template <>
struct glz::json_schema<drift::mcp::SetLottieOptionsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema fit{.description = "contain | cover | stretch"};
    schema loop{.description = "hold | loop | pingpong | hide"};
    schema offset{.description = "Seconds into the animation at the clip's start"};
    schema name{.description = "Clip name"};
};

template <>
struct glz::json_schema<drift::mcp::SetLottieSlotArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema name{.description = "Slot id"};
    schema value{.description = "Typed value, or null to clear"};
};

template <>
struct glz::json_schema<drift::mcp::ListLottieSlotsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::GetLottieSourceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

namespace drift::mcp {

namespace {

template <class T>
QString wireName(T value)
{
    const QByteArray json = drift::json::write(value);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

} // namespace

QString toName(VectorFit value) { return wireName(value); }
QString toName(VectorLoop value) { return wireName(value); }

void addMotionOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opAddLottie>({
        .name = "add_lottie",
        .toolbox = "motion",
        .when = "Place a Lottie animation",
        .description = "Add a Lottie (Bodymovin JSON) clip on a graphic track, creating one when needed. The "
                       "document is the JSON text itself (inline, up to 8 MB) or an absolute .json path. Plays "
                       "once at its own length unless duration is given; loop decides what happens past the "
                       "end. Returns {id, track, index} plus the inspect summary: durationSec, width, height, "
                       "fps, slots:[{id,type}], namedProperties, expressions, unsupported, hints. Read "
                       "unsupported and expressions — Skottie evaluates no expressions, so an animation that "
                       "relies on them renders static. A slot override that fails is reported in slotErrors "
                       "and does not fail the add.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddSvg>({
        .name = "add_svg",
        .toolbox = "motion",
        .when = "Place an SVG as a vector still",
        .description = "Add an SVG clip on a graphic track, drawn as vectors at any size (unlike an image import, "
                       "which rasterises once). The document is the SVG text itself or an absolute .svg path. "
                       "SMIL animation and scripts are ignored and reported in unsupported. Returns {id, track, "
                       "index, width, height, elements:[{id, tag, classes, inDefs, fill, stroke, strokeWidth, "
                       "opacity}], unsupported, hints}. Restyle it through slots: svg.fill, svg.stroke, "
                       "svg.strokeWidth, svg.opacity for the whole drawing (drawing-wide colours replace paints "
                       "the file already has, so fill=\"none\" outlines stay hollow and no stroke is added), or "
                       "svg.<elementId>.<fill|stroke|strokeWidth|opacity|visible> for one element from "
                       "`elements`. Colour and scalar overrides are keyframable as vector.svg.<…> (colour "
                       "channels .r/.g/.b/.a in 0..1); visible takes 0/1 and is not.",
    }));
    ops.append(makeOp<&McpDispatcher::opInspectLottie>({
        .name = "inspect_lottie",
        .toolbox = "motion",
        .when = "Check a Lottie/SVG before or after placing it",
        .description = "Parse a document and report what it declares and what this renderer will skip, without "
                       "touching the timeline: version, fps, durationSec, width, height, layers, slots, "
                       "namedProperties, fonts, markers, expressions (property paths that carry an expression — "
                       "these render as their static value), unsupported, hints; for an SVG also elements:[{id, "
                       "tag, classes, inDefs, fill, stroke, strokeWidth, opacity}], the ids set_lottie_slot's "
                       "svg.<id>.* keys address. Give json, svg or path for a document, or clip for one already "
                       "on the timeline.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetLottieSource>({
        .name = "set_lottie_source",
        .toolbox = "motion",
        .when = "Swap the document under a vector clip",
        .description = "Replace the clip's Lottie/SVG document, keeping its position, length, fit and loop. Slot "
                       "overrides survive only for slots the new document declares with the same type. Returns "
                       "the inspect summary of the new document.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetLottieOptions>({
        .name = "set_lottie_options",
        .toolbox = "motion",
        .when = "Fit, loop, offset or name of a vector clip",
        .description = "Change how a vector clip plays; only supplied keys change.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetLottieSlot>({
        .name = "set_lottie_slot",
        .toolbox = "motion",
        .when = "Override a Lottie slot (template input)",
        .description = "Set one of the animation's declared slots — see list_lottie_slots or the slots array "
                       "add_lottie returned. The value must match the slot's type: color takes \"#rrggbb\", "
                       "\"#aarrggbb\", a colour name or [r,g,b,a] in 0..1; scalar a number; vec2 [x,y]; text a "
                       "string; image an absolute image path. Pass value:null to remove the override (and any "
                       "keyframes on it). Fails bad_args on an undeclared slot or a wrong type. Slots are the way "
                       "to re-theme an animation; documents without slots can only be edited as JSON and re-sent "
                       "with set_lottie_source. An SVG declares no slots and takes the svg.* override keys "
                       "instead (see add_svg): svg.fill, svg.stroke, svg.strokeWidth, svg.opacity, or "
                       "svg.<elementId>.<fill|stroke|strokeWidth|opacity|visible>.",
    }));
    ops.append(makeOp<&McpDispatcher::opListLottieSlots>({
        .name = "list_lottie_slots",
        .toolbox = "motion",
        .when = "Slots a vector clip's document declares",
        .description = "Returns {slots:[{id, type, value?}], n}: every declared slot with the clip's current "
                       "override where one is set. For an SVG: the four whole-drawing svg.* keys plus whichever "
                       "element overrides are set.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGetLottieSource>({
        .name = "get_lottie_source",
        .toolbox = "motion",
        .when = "Read a vector clip's document",
        .description = "Returns {kind, inline, path, hash, source} — the full document text, which can be large. "
                       "Read it to edit a document that has no slots, then send it back with set_lottie_source.",
        .readOnly = true,
        .idempotent = true,
    }));
}

} // namespace drift::mcp
