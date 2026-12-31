#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/KeyframesArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::KeyframeInterpolation>
{
    using enum drift::mcp::KeyframeInterpolation;
    static constexpr auto value = glz::enumerate(linear, hold, ease, smooth);
};

template <>
struct glz::meta<drift::mcp::KeyframeDirection>
{
    using enum drift::mcp::KeyframeDirection;
    static constexpr auto value = glz::enumerate(prev, next);
};

template <>
struct glz::meta<drift::mcp::KeyframeEasingFn>
{
    using enum drift::mcp::KeyframeEasingFn;
    static constexpr auto value = glz::enumerate(elasticIn, elasticOut, elasticInOut, bounceIn, bounceOut, bounceInOut);
};

namespace {

const glz::schema kAnimProp{.description =
    "Animated property: positionX, positionY, scaleX, scaleY, rotation, rotationX, rotationY, z, anchorX, anchorY, anchorZ, perspective, "
    "opacity, volume, a clip's 3D sound spatialX, spatialY, spatialZ (metres), spatialWidth (degrees), spatialRoomSend (0..2), fx.<effectIndex>.<paramKey>, afx.<audioEffectIndex>.<paramKey> "
    "(e.g. fx.0.amount), mask.<x|y|w|h|rotation|feather|roundness>, or on a text/subtitle clip text.<key> with "
    "key one of pixelSize, letterSpacing, lineHeight, boxPadding, pathBend, or a shading layer field "
    "text.layer.<layerId>.<opacity|offsetX|offsetY|blur|width|spread|trimStart|trimEnd|dashOffset|"
    "sketchLength|sketchDeviation|sketchSeed|color.r|color.g|color.b|color.a|gradient.angle|gradient.offset|"
    "gradient.scale|gradient.center.x|gradient.center.y|gradient.stop.<n>.pos|effect.<param>> (the legacy names "
    "outlineWidth, shadowBlur, glowRadius, gradientAngle, color.r… still map onto the "
    "stroke/shadow/glow/fill layers; colour channels 0..1). On a shape clip the same layer fields "
    "are shape.layer.<layerId>.<field> (a fresh shape's layers are \"fill\" and \"stroke\") and the "
    "geometry knobs shape.<cornerRadius|points|innerRatio|headSize|thickness|tailX|tailSize|sweep>. On "
    "an SVG vector clip the svg.* overrides: vector.svg.<strokeWidth|opacity>, "
    "vector.svg.<fill|stroke>.<r|g|b|a>, or the same under vector.svg.<elementId>. On a 3D "
    "model clip model3d.<ambient|modelScale|modelScaleZ|light<n>_<x|y|z|intensity|radius|cone|aimX|aimY>> (n 1..4); a model is placed by its "
    "transform like any 3D layer (positionX, positionY, scaleX, scaleY, z, rotationX, rotationY, rotation, "
    "perspective), and the older model3d.<scale|depth|rotX|rotY|rotZ> are still accepted as "
    "shorthands that write those; model3d.modelScale and modelScaleZ resize the model about the clip's anchor "
    "(modelScaleZ only its depth). On a procedural clip proc.<paramKey> for any numeric, switch, enum or colour-channel param of its package (proc.tint.r, proc.origin.x for vec2). On a PDF clip pdf.scrollX and pdf.scrollY (page units: 1 moves "
    "one page, or one grid row/column) and pdf.zoom (0.1..10). On a light clip lightIntensity (0..100), lightRange (px) and lightCone (degrees). On an environment clip lightIntensity and environmentRotation (degrees). On a camera clip focusDistance (px), fStop (0.5..64), fogStart (px) and fogDensity (0..10). "
    "positionX/Y is the clip anchor on the canvas (px), scaleX/Y a factor on the clip's frame (1 = fit size). Spellings live in this "
    "schema — list_animated_properties returns only properties that already have keys (empty on a "
    "fresh clip), so do not use it to learn names."};

} // namespace

template <>
struct glz::json_schema<drift::mcp::ListAnimatedPropertiesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ListKeyframesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
};

template <>
struct glz::json_schema<drift::mcp::OffsetKeyframesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema deltas{.description = "{prop: delta} in the property's own units, e.g. {\"positionX\": 12, \"positionY\": -4}. "
                                 "Every key of each listed animated prop shifts by its delta; static props are skipped"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds"};
    schema value{.description = "Property value, in the property's own units (pixels, degrees, 0..1)"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema keys{.description = "{prop: [[seconds, value], ...]} e.g. {\"positionX\": [[0, 100], [2, 400]], \"z\": [[0, -800], [2, -500]]}"};
    schema replace{.description = "Clear each listed prop's existing keys first (default true); false adds to the keys already there", .defaultValue = true};
    schema interpolation{.description = "Applied to every key of each listed prop after writing"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveKeyframeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds of the key to delete, within 1/120 s of it"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframeInterpolationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds of the key"};
    schema mode{.description = "Interpolation"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframeEasingArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds of the key whose outgoing segment is shaped"};
    schema preset{.description = "Easing preset id from list_easing_presets, e.g. cubicOut"};
    schema bezier{.description = "Four numbers x1, y1, x2, y2; x in 0..1, y may overshoot"};
    schema fn{.description = "Penner curve"};
    schema amplitude{.description = "Elastic amplitude (defaults to 1)"};
    schema period{.description = "Elastic period, above 0 (defaults to 0.3)", .exclusiveMinimum = 0.0};
    schema smooth{.description = "Auto Catmull-Rom tangents instead of preset/bezier/fn (use with all:true for the whole property)"};
    schema all{.description = "Apply to every segment of the property; at is ignored"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframeTangentsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds"};
    schema inDx{.description = "Incoming handle dx in seconds (defaults to 0)"};
    schema inDy{.description = "Incoming handle dy in property units (defaults to 0)"};
    schema outDx{.description = "Outgoing handle dx in seconds (defaults to 0)"};
    schema outDy{.description = "Outgoing handle dy in property units (defaults to 0)"};
    schema corner{.description = "Break tangent collinearity"};
    schema linked{.description = "positionX/positionY only: also copy the shape onto the other axis, scaled by segment delta, like the editor's link toggle (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::SetKeyframeHoldArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema at{.description = "Timeline seconds"};
    schema hold{.description = "Hold until next key"};
};

template <>
struct glz::json_schema<drift::mcp::SeekKeyframeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema direction{.description = "prev or next: which neighbouring key to jump to"};
};

template <>
struct glz::json_schema<drift::mcp::KeyframesAtArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema props{.description = "Properties to act on, spelt as in set_keyframe. Omitted: positionX, positionY, scaleX, "
                                "scaleY and rotation, whichever the clip has"};
    schema at{.description = "Timeline seconds; omitted uses the playhead"};
};

template <>
struct glz::json_schema<drift::mcp::SetPropertyKeyframesEnabledArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema enabled{.description = "Keyframes drive the property"};
};

template <>
struct glz::json_schema<drift::mcp::MoveKeyframeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema prop = kAnimProp;
    schema from{.description = "Existing key's timeline seconds"};
    schema to{.description = "New timeline seconds"};
    schema value{.description = "Optional new value; omitted keeps the value at `from`"};
};

namespace drift::mcp {

QString toName(KeyframeInterpolation value)
{
    switch (value) {
    case KeyframeInterpolation::linear:
        return QStringLiteral("linear");
    case KeyframeInterpolation::hold:
        return QStringLiteral("hold");
    case KeyframeInterpolation::ease:
        return QStringLiteral("ease");
    case KeyframeInterpolation::smooth:
        return QStringLiteral("smooth");
    }
    return {};
}

void addKeyframesOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opListAnimatedProperties>({
        .name = "list_animated_properties",
        .toolbox = "keyframes",
        .when = "See what already has keys",
        .description = "Returns {props:[…]} — only the properties that already carry keyframes on this clip. Empty "
                       "on a fresh clip. Property spellings live in the `prop` schema of the other keyframes ops "
                       "(positionX, positionY, scaleX, scaleY, rotation, opacity, volume, fx.<i>.<key>, afx.<i>.<key>, mask.<key>, text.<key>, shape.<key>, vector.svg.<key>, model3d.<key>, pdf.<key>, proc.<key>), not here.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListKeyframes>({
        .name = "list_keyframes",
        .toolbox = "keyframes",
        .when = "Read keys for one property",
        .description = "Returns {prop, enabled, keys:[{seconds, value, inDx, inDy, outDx, outDy, corner, hold, "
                       "easing, custom}]}. Times are timeline seconds. enabled is false when the property was muted "
                       "via set_property_keyframes_enabled.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSeekKeyframe>({
        .name = "seek_keyframe",
        .toolbox = "keyframes",
        .when = "Jump the playhead to the previous or next key of a clip",
        .description = "Move the playhead to the nearest key of the clip before (direction prev) or after (next) "
                       "the playhead, across every animated property of that clip. Returns {moved, at}; moved is "
                       "false and the playhead stays when the clip has no key in that direction.",
    }));
    ops.append(makeOp<&McpDispatcher::opInsertKeyframes>({
        .name = "insert_keyframes",
        .toolbox = "keyframes",
        .when = "Key the current values at the playhead",
        .description = "Add a key at `at` (default: the playhead) on each of `props` holding the value the property "
                       "has there, one undo step. Default props: positionX, positionY, scaleX, scaleY, rotation. A "
                       "property that already has a key there keeps it. Works on static properties too (the key "
                       "takes the static value). Returns {at, props, changed}. For a chosen value use set_keyframe.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteKeyframes>({
        .name = "delete_keyframes",
        .toolbox = "keyframes",
        .when = "Remove the keys at the playhead",
        .description = "Remove the keys within 1/120 s of `at` (default: the playhead) on each of "
                       "`props`, one undo step. Default props: positionX, positionY, scaleX, scaleY, rotation. "
                       "Unlike remove_keyframe, a prop with no key there is skipped, not an error. Returns {at, props, changed}.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opOffsetKeyframes>({
        .name = "offset_keyframes",
        .toolbox = "keyframes",
        .when = "Shift every key of animated properties by a delta",
        .description = "Add each delta in `deltas` to every key of that property, keeping key times, tangents, "
                       "holds and easing, one undo step. Static properties are skipped. Returns {changed}, the "
                       "props actually offset. An unknown prop fails bad_args.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframe>({
        .name = "set_keyframe",
        .toolbox = "keyframes",
        .when = "Add or update a key",
        .description = "Add a keyframe, or overwrite the value of an existing one at that time. Creates the "
                       "animation if the property had no keys yet. A prop the clip does not have (a text.* key "
                       "on a video clip, a misspelt layer id) fails bad_args.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframes>({
        .name = "set_keyframes",
        .toolbox = "keyframes",
        .when = "Write many keys at once (bulk path, smooth)",
        .description = "Write many keys on one or more properties in ONE call and one undo step; use it instead of a "
                       "set_keyframe per key for camera paths and other dense animation. `keys` maps each prop to an "
                       "array of [seconds, value] pairs ({at, value} objects work too); times are timeline seconds, "
                       "clamped to the clip like set_keyframe. The listed props keep only the keys given here; "
                       "`replace:false` adds to the existing keys instead. `interpolation` is applied to "
                       "every key of each listed prop afterwards: linear, hold, ease, or smooth (Catmull-Rom auto "
                       "tangents from neighbouring keys, written as bezier handles, so velocity is continuous "
                       "across keys; dense linear keys look jerky, ease stops at every key). Omit it to leave the "
                       "tangents alone. Props are validated like set_keyframe; one bad prop fails bad_args and "
                       "nothing is written. Never writes the other axis of positionX/positionY. Returns {written:{prop:count}}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveKeyframe>({
        .name = "remove_keyframe",
        .toolbox = "keyframes",
        .when = "Delete a key",
        .description = "Remove the keyframe nearest to `at`, within 1/120 s of it. A time further than that from "
                       "every key removes nothing and fails not_found, as does a prop with no keys at all (so do "
                       "the other per-key ops). Confirm the exact key time with list_keyframes first.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframeInterpolation>({
        .name = "set_keyframe_interpolation",
        .toolbox = "keyframes",
        .when = "Set linear/hold/ease/smooth on a key",
        .description = "Set the easing preset on the key nearest `at`; the playhead does not move. Mode smooth writes "
                       "Catmull-Rom auto tangents from the neighbouring keys onto that key (velocity continuous "
                       "through it; for a whole property use set_keyframe_easing smooth+all, or set_keyframes). For "
                       "custom beziers, elastic or bounce curves, or saved presets, use set_keyframe_easing.",
    }));
    ops.append(makeOp<&McpDispatcher::opListEasingPresets>({
        .name = "list_easing_presets",
        .toolbox = "keyframes",
        .when = "See the easing presets",
        .description = "List built-in and saved easing presets for keyframe segments.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframeEasing>({
        .name = "set_keyframe_easing",
        .toolbox = "keyframes",
        .when = "Ease a segment with a preset or custom curve",
        .description = "Shape the segment that leaves the key at `at` (on the last key, the segment that arrives "
                       "there). Give exactly one of `preset` (an id from list_easing_presets; linear and hold are "
                       "presets too), `bezier` [x1, y1, x2, y2] with x in 0..1, or `fn` (elastic or bounce, with "
                       "optional amplitude and period). Or `smooth:true` instead of those: Catmull-Rom auto "
                       "tangents from the neighbouring keys (slope = chord between neighbours, handles a third of "
                       "each segment), so velocity is continuous across keys; it shapes the key at `at`, and with "
                       "`all:true` every key of the property. `all:true` applies the curve to every segment of the "
                       "property and `at` is then not needed; the reply carries {all, segments} and the curve as "
                       "given, since there is no one segment to read back. Otherwise the reply reads the segment "
                       "back, which a segment between two equal values reports with y1 0 however it was set. "
                       "Does NOT move the playhead.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframeTangents>({
        .name = "set_keyframe_tangents",
        .toolbox = "keyframes",
        .when = "Shape bezier handles",
        .description = "Set tangent handles on the key at `at`, relative to it. Omitted handle fields are sent as 0, "
                       "not left alone — pass all four to avoid flattening the ones you skip. Writes only this "
                       "property: the editor's X/Y link (which copies x's handles onto y) is OFF over MCP unless "
                       "you pass linked:true.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetKeyframeHold>({
        .name = "set_keyframe_hold",
        .toolbox = "keyframes",
        .when = "Step-hold a key",
        .description = "When hold is true the property steps: it keeps this key's value until the next key instead "
                       "of interpolating.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetPropertyKeyframesEnabled>({
        .name = "set_property_keyframes_enabled",
        .toolbox = "keyframes",
        .when = "Mute animation without deleting keys",
        .description = "When false the keys are kept but the property holds its first key's value. Use this before "
                       "set_transform when you want a constant value on an already-animated property.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveKeyframe>({
        .name = "move_keyframe",
        .toolbox = "keyframes",
        .when = "Move a key",
        .description = "Move a keyframe from one time to another, optionally changing its value. `from` must match "
                       "an existing key — confirm with list_keyframes. When value is omitted the property's current "
                       "value at `from` is carried over.",
    }));
}

} // namespace drift::mcp
