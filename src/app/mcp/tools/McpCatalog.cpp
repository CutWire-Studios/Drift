#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/protocol/McpValidate.h"
#include "app/mcp/protocol/McpJson.h"

#include "core/project/Project.h"
#include "core/shapes/ShapeStyle.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace drift::mcp {
namespace {

const QStringList kTrackTypes = {QStringLiteral("video"), QStringLiteral("audio"),
                                 QStringLiteral("text"), QStringLiteral("subtitle"),
                                 QStringLiteral("shape"), QStringLiteral("transform")};

QJsonObject clipRefProps()
{
    return {
        {QStringLiteral("clip"),
         stringProp(QStringLiteral(
             "Clip UUID from inspect({clips:true}) — preferred, stable across edits. Required unless "
             "both track and index are given; with neither the op fails not_found (it does not fall "
             "back to the selection)."))},
        {QStringLiteral("track"),
         integerProp(QStringLiteral("Track index if clip is omitted (0 = top). Positional — shifts "
                                    "when tracks are added or reordered."))},
        {QStringLiteral("index"),
         integerProp(QStringLiteral("Clip index on that track if clip is omitted"))},
    };
}

QJsonObject assetRefProp()
{
    QJsonObject prop = stringProp(QStringLiteral(
        "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A "
        "numeric value is tried as a bin index first, so prefer the id from list_assets."));
    prop.insert(QStringLiteral("type"), QJsonArray{QStringLiteral("string"), QStringLiteral("integer")});
    return prop;
}

// Effect/audio-effect stack position. Repeated across ~10 ops, so the discovery path lives here.
QJsonObject effectIndexProp()
{
    return integerProp(QStringLiteral(
        "0-based position in this clip's effect stack — NOT a catalog id. Read the stack from "
        "inspect({clips:true,detail:true}), or use the effectIndex returned by add_effect/add_audio_effect."));
}

QJsonObject bookmarkIndexProp()
{
    return integerProp(QStringLiteral(
        "0-based position in inspect({detail:true}).bookmarks — bookmarks have no stable id, so "
        "re-read that list before using this and after any bookmark is removed."));
}

QJsonObject transitionIdProp()
{
    return stringProp(QStringLiteral(
        "Transition id returned by add_transition, or from inspect({clips:true,detail:true}) under "
        "tracks[].transitions. Unique within a track only."));
}

QJsonObject effectKindProp()
{
    return enumProp(QStringLiteral("Which catalog the package belongs to"),
                    {QStringLiteral("effect"), QStringLiteral("transition"), QStringLiteral("animation"),
                     QStringLiteral("audio_effect")});
}

QJsonObject animPropProp()
{
    return stringProp(QStringLiteral(
        "Animated property: positionX, positionY, scaleX, scaleY, rotation, rotationX, rotationY, z, anchorX, anchorY, anchorZ, perspective, "
        "opacity, volume, fx.<effectIndex>.<paramKey>, afx.<audioEffectIndex>.<paramKey> "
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
        "one page, or one grid row/column) and pdf.zoom (0.1..10). "
        "positionX/Y is the clip anchor on the canvas (px), scaleX/Y a factor on the clip's frame (1 = fit size). Spellings live in this "
"schema — list_animated_properties returns only properties that already have keys (empty on a "
        "fresh clip), so do not use it to learn names."));
}

// Which grid detect_beats' result is read through. Repeated across four ops.
QJsonObject beatUnitProp()
{
    return propWithDefault(
        enumProp(QStringLiteral(
                     "Grid to use from the last detect_beats. beat = every beat; bar = every "
                     "beatsPerBar-th beat counted from firstDownbeat; onset = detected transients, "
                     "which need no tempo and work when bpm is 0."),
                 {QStringLiteral("beat"), QStringLiteral("bar"), QStringLiteral("onset")}),
        QStringLiteral("beat"));
}

QJsonObject maskSchema()
{
    QJsonObject s = objectSchema({
        {QStringLiteral("shape"),
         enumProp(QStringLiteral("Mask shape. Omitted or unrecognised = none, i.e. mask off."),
                  {QStringLiteral("none"), QStringLiteral("rectangle"), QStringLiteral("ellipse"),
                   QStringLiteral("star"), QStringLiteral("heart"), QStringLiteral("bars"),
                   QStringLiteral("split"), QStringLiteral("freeform"), QStringLiteral("media"), QStringLiteral("matte"),
                   QStringLiteral("sequence")})},
        {QStringLiteral("x"), numberProp(QStringLiteral("Center x, fraction of canvas (default 0.5)"), 0, 1)},
        {QStringLiteral("y"), numberProp(QStringLiteral("Center y, fraction of canvas (default 0.5)"), 0, 1)},
        {QStringLiteral("w"), numberProp(QStringLiteral("Width, fraction of canvas (default 0.6)"), 0, 1)},
        {QStringLiteral("h"), numberProp(QStringLiteral("Height, fraction of canvas (default 0.6)"), 0, 1)},
        {QStringLiteral("rotation"), numberProp(QStringLiteral("Degrees clockwise (default 0)"))},
        {QStringLiteral("feather"), numberProp(QStringLiteral("Alpha edge blur in pixels (default 0)"))},
        {QStringLiteral("roundness"),
         numberProp(QStringLiteral("rectangle only: corner rounding, 0 sharp to 1 pill (default 0)"), 0, 1)},
        {QStringLiteral("invert"), boolProp(QStringLiteral("Invert coverage (default false)"))},
        {QStringLiteral("lockAspect"), boolProp(QStringLiteral("Editing only: the corner handles and the inspector keep w:h; rendering ignores it. Omitted: the clip's current lock is kept"))},
        {QStringLiteral("points"),
         arrayProp({{QStringLiteral("type"), QJsonArray{QStringLiteral("array"), QStringLiteral("object")}}},
                   QStringLiteral("freeform only: closed bezier path as vertices [{x,y,inX?,inY?,outX?,outY?,mode?}, ...] as inspect emits them. x,y is the vertex; inX,inY / outX,outY are the handle offsets from it (omitted or 0 = straight corner); mode is corner|mirrored|aligned|free and records how the handles are kept while editing. Plain [{x,y}, ...] and [[x,y], ...] still work and give a corner polygon. Normalised 0..1 across the clip frame"))},
        {QStringLiteral("op"), enumProp(QStringLiteral("How the mask combines (default add)"),
                                        {QStringLiteral("add"), QStringLiteral("subtract"), QStringLiteral("intersect")})},
        {QStringLiteral("enabled"), boolProp(QStringLiteral("Mask on/off without losing it (default true)"))},
        {QStringLiteral("name"), stringProp(QStringLiteral("Display name"))},
        {QStringLiteral("mediaPath"), stringProp(QStringLiteral("matte/media only: absolute path of the matte video or image"))},
        {QStringLiteral("sequenceId"), stringProp(QStringLiteral("sequence only: id of the nested sequence whose render is the matte; mediaChannel and mediaFit apply"))},
        {QStringLiteral("mediaFgrPath"), stringProp(QStringLiteral("matte/media only: foreground pass of a cutout, when one exists"))},
        {QStringLiteral("mediaSrcOffsetUs"), integerProp(QStringLiteral("matte/media only: source offset in microseconds"))},
        {QStringLiteral("mediaFit"), enumProp(QStringLiteral("matte/media only: how the matte fills the clip"),
                                              {QStringLiteral("stretch"), QStringLiteral("fit"), QStringLiteral("fill")})},
        {QStringLiteral("mediaChannel"), enumProp(QStringLiteral("matte/media only: which channel is the coverage"),
                                                  {QStringLiteral("luma"), QStringLiteral("alpha")})},
        {QStringLiteral("mediaLoop"), boolProp(QStringLiteral("matte/media only: loop a matte shorter than the clip"))},
        {QStringLiteral("mediaTimeBase"), enumProp(QStringLiteral("matte/media only: index frames by the masked clip's source time (host) or from the mask's own start (adjustment)"),
                                                   {QStringLiteral("host"), QStringLiteral("adjustment")})},
    });
    s.insert(QStringLiteral("description"),
             QStringLiteral("The whole mask; every omitted key reverts to its default (lockAspect excepted: it is kept) and omitting shape turns the mask off"));
    return s;
}

QJsonObject mergeProps(QJsonObject a, const QJsonObject &b)
{
    for (auto it = b.begin(); it != b.end(); ++it)
        a.insert(it.key(), it.value());
    return a;
}

// Schema props for ops that take an effect stack position as `index`. clipRefProps() also has an
// `index` (the clip's position on a track), and merged after the effect props it used to replace
// their description, so agents read `index` as a clip index. On these ops `index` is the effect,
// so the clip is addressed by id only.
QJsonObject effectOpProps(const QJsonObject &props)
{
    QJsonObject merged{
        {QStringLiteral("clip"),
         stringProp(QStringLiteral("Clip UUID from inspect({clips:true}) — required: on effect ops "
                                   "`index` is the effect's stack position, not the clip's"))},
    };
    for (auto it = props.begin(); it != props.end(); ++it)
        merged.insert(it.key(), it.value());
    return merged;
}

QJsonObject textHighlightSchema(const QString &description)
{
    QJsonObject s = objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("On/off"))},
                                  {QStringLiteral("color"), stringProp(QStringLiteral("Pill colour"))},
                                  {QStringLiteral("padding"), numberProp(QStringLiteral("Padding in px at pixelSize"))},
                                  {QStringLiteral("radius"), numberProp(QStringLiteral("Corner radius in px"))},
                                  {QStringLiteral("tweenMs"), integerProp(QStringLiteral("Active role only: glide the pill from the previous spoken word to the next over this many ms; 0 snaps"), 0, 2000)},
                                  {QStringLiteral("ease"), stringProp(QStringLiteral("Tween easing: linear, easeIn, easeOut, easeInOut, back, bounce, smooth"))}});
    s.insert(QStringLiteral("description"), description);
    return s;
}

// Enum spellings are TextStyle.cpp's; a misspelling silently falls back to the default.
// The v6 {kind, duration, …} form, still accepted for animIn/animOut and mapped onto presets.
QJsonObject legacyTextAnimationSchema(const QString &description)
{
    QJsonObject s = objectSchema({
        {QStringLiteral("kind"), enumProp(QStringLiteral("Motion (legacy; prefer animation.in/out presets)"),
                                          {QStringLiteral("none"), QStringLiteral("fade"), QStringLiteral("slideUp"), QStringLiteral("slideDown"),
                                           QStringLiteral("slideLeft"), QStringLiteral("slideRight"), QStringLiteral("pop"), QStringLiteral("blur"),
                                           QStringLiteral("typewriter"), QStringLiteral("rise"), QStringLiteral("bounce"), QStringLiteral("wave")})},
        {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds"), 0.0, 10.0)},
        {QStringLiteral("ease"), enumProp(QStringLiteral("Easing"),
                                          {QStringLiteral("linear"), QStringLiteral("easeIn"), QStringLiteral("easeOut"), QStringLiteral("easeInOut"),
                                           QStringLiteral("back"), QStringLiteral("bounce"), QStringLiteral("smooth")})},
        {QStringLiteral("unit"), enumProp(QStringLiteral("What animates separately"),
                                          {QStringLiteral("block"), QStringLiteral("word"), QStringLiteral("character"), QStringLiteral("line")})},
        {QStringLiteral("stagger"), numberProp(QStringLiteral("Seconds between units"), 0.0, 2.0)},
        {QStringLiteral("order"), enumProp(QStringLiteral("Unit order"),
                                           {QStringLiteral("forward"), QStringLiteral("backward"), QStringLiteral("centerOut"), QStringLiteral("random")})},
    });
    s.insert(QStringLiteral("description"), description);
    return s;
}

QJsonObject textAnimationSlotSchema(const QString &description)
{
    QJsonObject s = objectSchema({
        {QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_text_animations; \"\" or \"none\" clears the slot. Switching to a different preset resets its params to that preset's defaults (re-sending the current id keeps them)."))},
        {QStringLiteral("keepControls"), boolProp(QStringLiteral("When switching preset, carry duration/stagger/unit/order/ease/period/amount over instead of resetting them"))},
        {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                               {QStringLiteral("description"), QStringLiteral("Preset param overrides {id: value}; ids and types come from the preset's params list")}}},
        {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds per unit (In/Out)"), 0.0, 10.0)},
        {QStringLiteral("stagger"), numberProp(QStringLiteral("Seconds between units"), 0.0, 2.0)},
        {QStringLiteral("unit"), enumProp(QStringLiteral("What animates separately"),
                                          {QStringLiteral("block"), QStringLiteral("word"), QStringLiteral("character"), QStringLiteral("line")})},
        {QStringLiteral("order"), enumProp(QStringLiteral("Unit order"),
                                           {QStringLiteral("forward"), QStringLiteral("backward"), QStringLiteral("centerOut"), QStringLiteral("random")})},
        {QStringLiteral("ease"), enumProp(QStringLiteral("Easing"),
                                          {QStringLiteral("linear"), QStringLiteral("easeIn"), QStringLiteral("easeOut"), QStringLiteral("easeInOut"),
                                           QStringLiteral("back"), QStringLiteral("bounce"), QStringLiteral("smooth")})},
        {QStringLiteral("period"), numberProp(QStringLiteral("Loop period in seconds; 0 = once over the whole clip (hold motion)"), 0.0, 60.0)},
        {QStringLiteral("amount"), numberProp(QStringLiteral("Loop strength shortcut, for presets that declare an amount param"))},
        {QStringLiteral("delay"), numberProp(QStringLiteral("Seconds after the start (In) / before the end (Out)"), 0.0, 10.0)},
        {QStringLiteral("durationOverride"), numberProp(QStringLiteral("Seconds: total length of the slot's motion, overriding the preset's own timing; 0 = preset default"), 0.0, 60.0)},
        {QStringLiteral("enabled"), boolProp(QStringLiteral("On/off without losing the preset"))},
        {QStringLiteral("animators"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                  {QStringLiteral("description"), QStringLiteral("Inline AE-style animator tree (expert): [{selectors:[{driver, domain, …}], props:{position, scale, rotation, opacity, blur, tracking, fillColor, …}}]. Replaces the preset.")}}},
    });
    s.insert(QStringLiteral("description"), description);
    return s;
}

QJsonObject textLayerSchema(const QString &description)
{
    QJsonObject paint = objectSchema({
        {QStringLiteral("kind"), enumProp(QStringLiteral("Paint source"),
                                          {QStringLiteral("solid"), QStringLiteral("gradient"), QStringLiteral("texture"), QStringLiteral("effect")})},
        {QStringLiteral("color"), stringProp(QStringLiteral("Solid colour, or the tint for texture/effect"))},
        {QStringLiteral("gradient"), objectSchema({
             {QStringLiteral("kind"), enumProp(QStringLiteral("Gradient shape"), {QStringLiteral("linear"), QStringLiteral("radial"), QStringLiteral("sweep")})},
             {QStringLiteral("stops"), arrayProp(objectSchema({{QStringLiteral("pos"), numberProp(QStringLiteral("Position along the axis"), 0.0, 1.0)},
                                                              {QStringLiteral("color"), stringProp(QStringLiteral("#RRGGBB or #AARRGGBB"))}}),
                                                 QStringLiteral("Colour stops in order; list_gradient_presets has ready-made sets"))},
             {QStringLiteral("angle"), numberProp(QStringLiteral("Degrees: 0 = left→right, 90 = top→bottom"))},
             {QStringLiteral("center"), arrayProp({{QStringLiteral("type"), QStringLiteral("number")}},
                                                  QStringLiteral("[x, y] radial/sweep centre as box fractions (default [0.5, 0.5]; keyframable as gradient.center.x/y)"))},
             {QStringLiteral("offset"), numberProp(QStringLiteral("Shift along the axis in box widths (keyframable)"))},
             {QStringLiteral("offsetSpeed"), numberProp(QStringLiteral("Box widths per second: a moving gradient"))},
             {QStringLiteral("scale"), numberProp(QStringLiteral("Axis length multiplier"))},
             {QStringLiteral("repeat"), boolProp(QStringLiteral("Tile instead of clamp"))},
             {QStringLiteral("oklab"), boolProp(QStringLiteral("Interpolate in OKLab"))},
             {QStringLiteral("space"), enumProp(QStringLiteral("Box the gradient maps onto (text only; a shape always uses its own box)"),
                                                {QStringLiteral("block"), QStringLiteral("line"), QStringLiteral("word"), QStringLiteral("glyph"), QStringLiteral("accentRun")})}})},
        {QStringLiteral("texture"), objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute image path; for source video prefer asset"))},
                                                  {QStringLiteral("asset"), stringProp(QStringLiteral("Video: id of a video or image in the bin (list_assets). Proxies, relink and missing-media reports then work through the bin; a path-based fill keeps working"))},
                                                  {QStringLiteral("source"), enumProp(QStringLiteral("image (default) or video: the text is a window onto the playing video (fill and stroke layers only)"),
                                                                                      {QStringLiteral("image"), QStringLiteral("video")})},
                                                  {QStringLiteral("videoOffset"), numberProp(QStringLiteral("Video: seconds into the file at the text clip's start"))},
                                                  {QStringLiteral("videoSpeed"), numberProp(QStringLiteral("Video: playback speed (default 1)"))},
                                                  {QStringLiteral("videoLoop"), boolProp(QStringLiteral("Video: wrap at the end (default true), else hold the last frame"))},
                                                  {QStringLiteral("scale"), numberProp(QStringLiteral("Scale"))},
                                                  {QStringLiteral("angle"), numberProp(QStringLiteral("Degrees"))},
                                                  {QStringLiteral("offset"), arrayProp({{QStringLiteral("type"), QStringLiteral("number")}},
                                                                                       QStringLiteral("[x, y] shift as box fractions"))},
                                                  {QStringLiteral("tile"), boolProp(QStringLiteral("Tile (else cover the block)"))}})},
        {QStringLiteral("effect"), objectSchema({{QStringLiteral("id"), enumProp(QStringLiteral("Shader effect; list_text_effects has each one's params"),
                                                                                  {QStringLiteral("shine"), QStringLiteral("shimmer"), QStringLiteral("neon-pulse"), QStringLiteral("glitch"), QStringLiteral("chrome"), QStringLiteral("dissolve")})},
                                                 {QStringLiteral("params"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}, {QStringLiteral("description"), QStringLiteral("{id: {type, value}} typed params — the type (scalar|color|text) and ids come from list_text_effects; a bare number is NOT accepted here. Scalar params keyframe as layer.<id>.effect.<param>")}}}})},
    });
    QJsonObject s = objectSchema({
        {QStringLiteral("id"), stringProp(QStringLiteral("Stable layer id (lowercase); minted when omitted"))},
        {QStringLiteral("kind"), enumProp(QStringLiteral("Layer kind"),
                                          {QStringLiteral("fill"), QStringLiteral("stroke"), QStringLiteral("shadow"), QStringLiteral("glow"), QStringLiteral("extrude")})},
        {QStringLiteral("enabled"), boolProp(QStringLiteral("On/off"))},
        {QStringLiteral("paint"), paint},
        {QStringLiteral("opacity"), numberProp(QStringLiteral("0..1"), 0.0, 1.0)},
        {QStringLiteral("blend"), enumProp(QStringLiteral("Blend mode"),
                                           {QStringLiteral("normal"), QStringLiteral("multiply"),
                                               QStringLiteral("screen"), QStringLiteral("overlay"),
                                               QStringLiteral("add"), QStringLiteral("darken"),
                                               QStringLiteral("lighten"), QStringLiteral("colorBurn"),
                                               QStringLiteral("linearBurn"), QStringLiteral("darkerColor"),
                                               QStringLiteral("colorDodge"), QStringLiteral("lighterColor"),
                                               QStringLiteral("softLight"), QStringLiteral("hardLight"),
                                               QStringLiteral("vividLight"), QStringLiteral("linearLight"),
                                               QStringLiteral("pinLight"), QStringLiteral("hardMix"),
                                               QStringLiteral("difference"), QStringLiteral("exclusion"),
                                               QStringLiteral("subtract"), QStringLiteral("divide"),
                                               QStringLiteral("hue"), QStringLiteral("saturation"),
                                               QStringLiteral("color"), QStringLiteral("luminosity")})},
        {QStringLiteral("offsetX"), numberProp(QStringLiteral("px at pixelSize"))},
        {QStringLiteral("offsetY"), numberProp(QStringLiteral("px at pixelSize"))},
        {QStringLiteral("blur"), numberProp(QStringLiteral("Shadow blur / glow radius in px"))},
        {QStringLiteral("width"), numberProp(QStringLiteral("Stroke width / extrude depth / long shadow length, px"))},
        {QStringLiteral("spread"), numberProp(QStringLiteral("Shadow/glow dilation in px"))},
        {QStringLiteral("strokeAlign"), enumProp(QStringLiteral("Where a stroke sits on the outline (default outside on text, inside on shapes)"),
                                                 {QStringLiteral("center"), QStringLiteral("outside"), QStringLiteral("inside")})},
        {QStringLiteral("dash"), enumProp(QStringLiteral("Stroke dash pattern"),
                                          {QStringLiteral("solid"), QStringLiteral("dash"), QStringLiteral("dot"), QStringLiteral("dashdot")})},
        {QStringLiteral("join"), enumProp(QStringLiteral("Stroke corner join (default round)"),
                                          {QStringLiteral("miter"), QStringLiteral("round"), QStringLiteral("bevel")})},
        {QStringLiteral("cap"), enumProp(QStringLiteral("Stroke end cap, visible on open paths and dashes (default round)"),
                                         {QStringLiteral("butt"), QStringLiteral("round"), QStringLiteral("square")})},
        {QStringLiteral("miterLimit"), numberProp(QStringLiteral("Miter join limit, 1-100 (default 4); lower it to cut off spikes on sharp corners"))},
        {QStringLiteral("dashOffset"), numberProp(QStringLiteral("Dash phase in stroke widths (keyframe for marching ants)"))},
        {QStringLiteral("sketchLength"), numberProp(QStringLiteral("Hand-drawn jitter segment length in px; 0 = off"))},
        {QStringLiteral("sketchDeviation"), numberProp(QStringLiteral("Hand-drawn jitter amount in px"))},
        {QStringLiteral("sketchSeed"), integerProp(QStringLiteral("Jitter seed"))},
        {QStringLiteral("sketchBoilFrames"), integerProp(QStringLiteral("Reseed the jitter every N frames (1-24) for a boiling hand-drawn look; 0 = off"))},
        {QStringLiteral("knockout"), boolProp(QStringLiteral("A fill that punches through the layers beneath (hollow)"))},
        {QStringLiteral("trimStart"), numberProp(QStringLiteral("Stroke write-on start 0..1"), 0.0, 1.0)},
        {QStringLiteral("trimEnd"), numberProp(QStringLiteral("Stroke write-on end 0..1"), 0.0, 1.0)},
        {QStringLiteral("extrudeSteps"), integerProp(QStringLiteral("Extrude copies"))},
        {QStringLiteral("extrudeAngle"), numberProp(QStringLiteral("Extrude direction in degrees"))},
        {QStringLiteral("extrudeDarken"), numberProp(QStringLiteral("How much the far end darkens 0..1"), 0.0, 1.0)},
        {QStringLiteral("extrudeMode"), enumProp(QStringLiteral("long = one swept shadow (width = length)"),
                                                 {QStringLiteral("extrude"), QStringLiteral("long")})},
        {QStringLiteral("extrudeFade"), numberProp(QStringLiteral("Long shadow tail fade 0..1"), 0.0, 1.0)},
        {QStringLiteral("extrudeColorEnd"), stringProp(QStringLiteral("Long shadow tail colour #AARRGGBB"))},
        {QStringLiteral("scope"), enumProp(QStringLiteral("Which words the layer paints (text only)"),
                                           {QStringLiteral("all"), QStringLiteral("base"), QStringLiteral("accent"), QStringLiteral("role")})},
        {QStringLiteral("scopeRole"), integerProp(QStringLiteral("Word role a role scope paints: 0 base, 1 active, 2-4 emphasis"), 0, 4)},
    });
    s.insert(QStringLiteral("description"), description);
    return s;
}

QStringList shapeCatalogIds()
{
    QStringList ids;
    for (const drift::ShapeCatalogEntry &entry : drift::shapeCatalog())
        ids.append(entry.id);
    ids.append(QStringLiteral("path"));
    return ids;
}

QJsonObject shapeStyleSchema()
{
    QJsonObject layerPatch = textLayerSchema(QStringLiteral("Partial patch of one existing layer, addressed by id or index"));
    layerPatch.insert(QStringLiteral("properties"),
                      mergeProps(layerPatch.value(QStringLiteral("properties")).toObject(),
                                 {{QStringLiteral("index"), integerProp(QStringLiteral("Layer index, when no id"))}}));
    QJsonObject s = objectSchema({
        {QStringLiteral("kind"), enumProp(QStringLiteral("Shape catalog id (circle is an ellipse with a square box); changes the geometry, keeps the layers. \"path\" is a custom outline: on a preset shape it converts it to an editable path, on a path clip it keeps the path; supply `path` to draw one"), shapeCatalogIds())},
        {QStringLiteral("layers"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                               {QStringLiteral("items"), textLayerSchema(QStringLiteral("A shading layer"))},
                                               {QStringLiteral("description"), QStringLiteral("The whole shading stack, replaced as given; layers[0] is drawn first (back-most). A fresh shape has a fill (id \"fill\") under a stroke (id \"stroke\"). Use `layer` to patch one.")}}},
        {QStringLiteral("layer"), layerPatch},
        {QStringLiteral("fillKind"),
         enumProp(QStringLiteral("Legacy: none hides the fill layer; solid / linear / radial set its paint"),
                  {QStringLiteral("none"), QStringLiteral("solid"), QStringLiteral("linear"), QStringLiteral("radial")})},
        {QStringLiteral("fill"), stringProp(QStringLiteral("Legacy: fill layer colour #RRGGBB or #AARRGGBB (also the first gradient stop)"))},
        {QStringLiteral("fillSecondary"), stringProp(QStringLiteral("Legacy: gradient end stop colour"))},
        {QStringLiteral("gradientAngle"), numberProp(QStringLiteral("Legacy: degrees; 0 = left to right"))},
        {QStringLiteral("stroke"), stringProp(QStringLiteral("Legacy: stroke layer colour"))},
        {QStringLiteral("strokeWidth"), numberProp(QStringLiteral("Legacy: stroke width px; 0 hides the stroke"), 0, 200)},
        {QStringLiteral("strokeStyle"),
         enumProp(QStringLiteral("Legacy: stroke dash pattern; none hides the stroke"),
                  {QStringLiteral("none"), QStringLiteral("solid"), QStringLiteral("dash"),
                   QStringLiteral("dot"), QStringLiteral("dashdot")})},
        {QStringLiteral("cornerRadius"), numberProp(QStringLiteral("Corner px: native on the rect family, rounds the corners of any other kind"), 0, 2000)},
        {QStringLiteral("points"), integerProp(QStringLiteral("Point count: star, burst"), 3, 60)},
        {QStringLiteral("innerRatio"), numberProp(QStringLiteral("Inner radius: star, burst"), 0.05, 0.95)},
        {QStringLiteral("headSize"), numberProp(QStringLiteral("Head size: arrow, double-arrow, block-arrow, chevron; banner notch"), 0.05, 0.9)},
        {QStringLiteral("thickness"), numberProp(QStringLiteral("Shaft thickness: arrow, double-arrow, chevron, curved-arrow, cross"), 0.05, 1)},
        {QStringLiteral("tailX"), numberProp(QStringLiteral("Tail x: speech-bubble, speech-bubble-rect, thought-bubble, callout"), 0.08, 0.92)},
        {QStringLiteral("tailSize"), numberProp(QStringLiteral("Tail size: the same four bubbles"), 0.05, 0.5)},
        {QStringLiteral("sweep"), numberProp(QStringLiteral("Angle covered in degrees: pie, arc"), 1, 359)},
        {QStringLiteral("path"), stringProp(QStringLiteral("A custom outline as an SVG path `d` string (M L C Q A Z, absolute or relative) in the shape's box, 0..1 on both axes with y down, e.g. \"M 0 1 L 0.5 0 L 1 1 Z\". Sets the kind to path, replaces the outline and clears its keys. A sub-path without Z is an open line (give it a stroke; the fill still closes it); the box is refitted to the drawn extent without moving the shape. inspect returns it for path clips"))},
        {QStringLiteral("fillRule"), enumProp(QStringLiteral("Which regions of a path count as inside: nonzero (default) or evenodd (overlaps become holes)"),
                                              {QStringLiteral("nonzero"), QStringLiteral("evenodd")})},
    });
    s.insert(QStringLiteral("description"),
             QStringLiteral("Partial style patch; only supplied keys change. Each geometry knob is read by a subset of shape kinds"));
    return s;
}

QJsonObject textStyleSchema()
{
    QJsonObject layerPatch = textLayerSchema(QStringLiteral("Partial patch of one existing layer, addressed by id or index"));
    layerPatch.insert(QStringLiteral("properties"),
                      mergeProps(layerPatch.value(QStringLiteral("properties")).toObject(),
                                 {{QStringLiteral("index"), integerProp(QStringLiteral("Layer index, when no id"))}}));
    return objectSchema({
        {QStringLiteral("fontFamily"), stringProp(QStringLiteral("Font family name"))},
        {QStringLiteral("fontWeight"), integerProp(QStringLiteral("Font weight (e.g. 400, 700; any 1-1000 on variable fonts)"), 1, 1000)},
        {QStringLiteral("pixelSize"), numberProp(QStringLiteral("Font size in pixels"), 8, 800)},
        {QStringLiteral("layers"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                               {QStringLiteral("items"), textLayerSchema(QStringLiteral("A shading layer"))},
                                               {QStringLiteral("description"), QStringLiteral("The whole shading stack, replaced as given; layers[0] is drawn first (back-most). Use `layer` to patch one.")}}},
        {QStringLiteral("layer"), layerPatch},
        {QStringLiteral("lookId"), stringProp(QStringLiteral("\"\" clears the look bookkeeping (and the packId); any other value is ignored — use apply_text_look to apply one"))},
        {QStringLiteral("lookParams"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                   {QStringLiteral("description"), QStringLiteral("Read-only in inspect: the current look's params. Change them by re-applying the look with apply_text_look({look, params})")}}},
        {QStringLiteral("color"), stringProp(QStringLiteral("Primary text colour (#RRGGBB or #AARRGGBB): edits the front-most fill layer"))},
        {QStringLiteral("fillKind"), enumProp(QStringLiteral("Legacy: solid, or a two-stop gradient on the fill layer"),
                                              {QStringLiteral("solid"), QStringLiteral("linearGradient"), QStringLiteral("radialGradient")})},
        {QStringLiteral("colorSecondary"), stringProp(QStringLiteral("Legacy: gradient end colour"))},
        {QStringLiteral("gradientAngle"), numberProp(QStringLiteral("Legacy: gradient angle in degrees"))},
        {QStringLiteral("pathBend"), numberProp(QStringLiteral("Arch a single-line block along an arc: -100..100, positive bends upward; ignored on multi-line blocks"), -100.0, 100.0)},
        {QStringLiteral("italic"), boolProp(QStringLiteral("Italic"))},
        {QStringLiteral("align"), enumProp(QStringLiteral("Horizontal alignment"),
                                          {QStringLiteral("left"), QStringLiteral("center"),
                                           QStringLiteral("right")})},
        {QStringLiteral("valign"), enumProp(QStringLiteral("Vertical alignment"),
                                            {QStringLiteral("top"), QStringLiteral("center"),
                                             QStringLiteral("bottom")})},
        {QStringLiteral("lineHeight"), numberProp(QStringLiteral("Line height multiplier"), 0.5, 4.0)},
        {QStringLiteral("letterSpacing"), numberProp(QStringLiteral("Letter spacing"))},
        {QStringLiteral("textCase"), enumProp(QStringLiteral("Display case transform; the clip's text is unchanged"),
                                             {QStringLiteral("none"), QStringLiteral("upper"), QStringLiteral("lower"),
                                              QStringLiteral("title"), QStringLiteral("sentence")})},
        {QStringLiteral("wordWrap"), boolProp(QStringLiteral("Wrap long lines"))},
        {QStringLiteral("scroll"), enumProp(QStringLiteral("Move the block across the canvas over the clip's length: rollUp = credits, crawl = one-line ticker"),
                                          {QStringLiteral("none"), QStringLiteral("rollUp"), QStringLiteral("crawlLeft"),
                                           QStringLiteral("crawlRight")})},
        {QStringLiteral("scrollEnterOffscreen"), boolProp(QStringLiteral("Start fully off-canvas (default true)"))},
        {QStringLiteral("scrollExitOffscreen"), boolProp(QStringLiteral("End fully off-canvas (default true)"))},
        {QStringLiteral("outlineEnabled"), boolProp(QStringLiteral("Legacy: the stroke layer on/off"))},
        {QStringLiteral("outlineWidth"), numberProp(QStringLiteral("Legacy: stroke width in px at pixelSize"))},
        {QStringLiteral("outlineColor"), stringProp(QStringLiteral("Legacy: stroke colour"))},
        {QStringLiteral("shadowEnabled"), boolProp(QStringLiteral("Legacy: the shadow layer on/off"))},
        {QStringLiteral("shadowOffsetX"), numberProp(QStringLiteral("Legacy: shadow x offset in px"))},
        {QStringLiteral("shadowOffsetY"), numberProp(QStringLiteral("Legacy: shadow y offset in px"))},
        {QStringLiteral("shadowBlur"), numberProp(QStringLiteral("Legacy: shadow blur radius in px"))},
        {QStringLiteral("shadowOpacity"), numberProp(QStringLiteral("Legacy: shadow opacity 0..1"))},
        {QStringLiteral("shadowColor"), stringProp(QStringLiteral("Legacy: shadow colour"))},
        {QStringLiteral("glowEnabled"), boolProp(QStringLiteral("Legacy: the glow layer on/off"))},
        {QStringLiteral("glowColor"), stringProp(QStringLiteral("Legacy: glow colour"))},
        {QStringLiteral("glowRadius"), numberProp(QStringLiteral("Legacy: glow radius in px"))},
        {QStringLiteral("glowOpacity"), numberProp(QStringLiteral("Legacy: glow opacity 0..1"))},
        {QStringLiteral("boxEnabled"), boolProp(QStringLiteral("Filled box behind the block"))},
        {QStringLiteral("boxColor"), stringProp(QStringLiteral("Box colour"))},
        {QStringLiteral("boxPadding"), numberProp(QStringLiteral("Box padding in px"))},
        {QStringLiteral("boxRadius"), numberProp(QStringLiteral("Box corner radius in px"))},
        {QStringLiteral("boxFrame"), boolProp(QStringLiteral("The box spans the clip's frame instead of the text; with a knockout fill layer the text is a hole in it"))},
        {QStringLiteral("underlineEnabled"), boolProp(QStringLiteral("Underline"))},
        {QStringLiteral("underlineColor"), stringProp(QStringLiteral("Underline colour"))},
        {QStringLiteral("underlineWidth"), numberProp(QStringLiteral("Underline thickness in px"))},
        {QStringLiteral("underlineOffset"), numberProp(QStringLiteral("Underline distance below the baseline in px"))},
        {QStringLiteral("strikethroughEnabled"), boolProp(QStringLiteral("Strikethrough rule through each line"))},
        {QStringLiteral("wordHighlight"), textHighlightSchema(QStringLiteral("Filled pill behind every word"))},
        {QStringLiteral("accent"),
         objectSchema({{QStringLiteral("rule"), enumProp(QStringLiteral("Which words get the accent"),
                                                         {QStringLiteral("none"), QStringLiteral("firstWord"), QStringLiteral("lastWord"),
                                                          QStringLiteral("everyOther"), QStringLiteral("everyNth"), QStringLiteral("longestWord"),
                                                          QStringLiteral("randomStable"), QStringLiteral("karaoke")})},
                       {QStringLiteral("n"), integerProp(QStringLiteral("Stride for everyNth"), 1, 16)},
                       {QStringLiteral("phase"), integerProp(QStringLiteral("Index of the first accented word"), 0, 16)},
                       {QStringLiteral("colorEnabled"), boolProp(QStringLiteral("Recolour accented words"))},
                       {QStringLiteral("color"), stringProp(QStringLiteral("Accent colour"))},
                       {QStringLiteral("sizeScale"), numberProp(QStringLiteral("Accented word size relative to pixelSize"), 0.25, 4.0)},
                       {QStringLiteral("outlineEnabled"), boolProp(QStringLiteral("Outline accented words"))},
                       {QStringLiteral("outlineWidth"), numberProp(QStringLiteral("Accent outline width in px"))},
                       {QStringLiteral("outlineColor"), stringProp(QStringLiteral("Accent outline colour"))},
                       {QStringLiteral("highlight"), textHighlightSchema(QStringLiteral("Pill behind accented words"))}})},
        {QStringLiteral("roles"),
         arrayProp(objectSchema({{QStringLiteral("colorEnabled"), boolProp(QStringLiteral("Recolour the role's words"))},
                                 {QStringLiteral("color"), stringProp(QStringLiteral("Role colour"))},
                                 {QStringLiteral("scale"), numberProp(QStringLiteral("Size relative to pixelSize"), 0.25, 4.0)},
                                 {QStringLiteral("weight"), integerProp(QStringLiteral("Font weight 1..1000 (100..900 on static fonts); omit to inherit"), 1, 1000)},
                                 {QStringLiteral("italic"), boolProp(QStringLiteral("Force italic on or off; omit to inherit"))},
                                 {QStringLiteral("fontFamily"), stringProp(QStringLiteral("Font family; omit to inherit"))},
                                 {QStringLiteral("strokeEnabled"), boolProp(QStringLiteral("Outline the role's words"))},
                                 {QStringLiteral("strokeColor"), stringProp(QStringLiteral("Outline colour"))},
                                 {QStringLiteral("strokeWidth"), numberProp(QStringLiteral("Outline width in px"))},
                                 {QStringLiteral("highlight"), textHighlightSchema(QStringLiteral("Pill behind the role's words"))},
                                 {QStringLiteral("underline"),
                                  objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Underline the role's words"))},
                                                {QStringLiteral("color"), stringProp(QStringLiteral("Underline colour"))},
                                                {QStringLiteral("width"), numberProp(QStringLiteral("Thickness in px at pixelSize"))},
                                                {QStringLiteral("offset"), numberProp(QStringLiteral("Distance below the baseline in px at pixelSize"))},
                                                {QStringLiteral("sweep"), boolProp(QStringLiteral("Grow left to right across the word over its duration"))}})},
                                 {QStringLiteral("emphasisAnimation"), stringProp(QStringLiteral("Text animation preset id played on each word of the role from the word's start time (In presets once; Loop presets while the word lasts)"))}}),
                   QStringLiteral("Word role palette indexed by role: 0 base, 1 active (follows the speech; never reflows the text), 2-4 emphasis 1-3. Replaces the whole list; absent roles derive from accent."))},
        {QStringLiteral("animation"),
         objectSchema({{QStringLiteral("in"), textAnimationSlotSchema(QStringLiteral("Entrance"))},
                       {QStringLiteral("out"), textAnimationSlotSchema(QStringLiteral("Exit"))},
                       {QStringLiteral("loop"), textAnimationSlotSchema(QStringLiteral("While on screen (loops and hold motion)"))},
                       {QStringLiteral("caret"), objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Typewriter caret"))},
                                                               {QStringLiteral("lead"), numberProp(QStringLiteral("Seconds the caret blinks alone first"))},
                                                               {QStringLiteral("blinkOn"), numberProp(QStringLiteral("Seconds on"))},
                                                               {QStringLiteral("blinkOff"), numberProp(QStringLiteral("Seconds off"))},
                                                               {QStringLiteral("holdAfter"), numberProp(QStringLiteral("Seconds to keep blinking after the reveal; -1 = whole clip"))},
                                                               {QStringLiteral("widthEm"), numberProp(QStringLiteral("Caret width in em"), 0.01, 2.0)},
                                                               {QStringLiteral("heightEm"), numberProp(QStringLiteral("Caret height in em"), 0.1, 2.0)},
                                                               {QStringLiteral("shape"), enumProp(QStringLiteral("Caret shape"), {QStringLiteral("bar"), QStringLiteral("underscore"), QStringLiteral("block")})},
                                                               {QStringLiteral("color"), stringProp(QStringLiteral("Caret colour; \"\" = the text colour"))}})},
                       {QStringLiteral("anchorGrouping"), enumProp(QStringLiteral("What per-fragment scale/rotation pivots on"),
                                                                    {QStringLiteral("character"), QStringLiteral("word"), QStringLiteral("line"), QStringLiteral("all")})},
                       {QStringLiteral("anchorAlignment"), arrayProp({{QStringLiteral("type"), QStringLiteral("number")}},
                                                                     QStringLiteral("[x, y] pivot inside each group, -1..1 (0,0 = centre)"))}})},
        {QStringLiteral("solid3d"),
         objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Draw the text as a real extruded, bevelled 3D solid. Turning it on also makes a flat clip a 3D layer with a slight tilt, in the same undo step. Inspect reports `solid3dFallback` on the clip when it is drawn flat instead (emoji-only text, too big)"))},
                       {QStringLiteral("depth"), numberProp(QStringLiteral("Extrusion depth in em (multiples of pixelSize), default 0.25"), 0.0, 4.0)},
                       {QStringLiteral("bevelSize"), numberProp(QStringLiteral("Bevel size in em, default 0.03; limited to half the depth"), 0.0, 2.0)},
                       {QStringLiteral("bevelSegments"), integerProp(QStringLiteral("Round-bevel smoothness, default 2; 0 reads as a chamfer"), 0, 8)},
                       {QStringLiteral("bevelProfile"), enumProp(QStringLiteral("Bevel shape, default round"), {QStringLiteral("chamfer"), QStringLiteral("round")})},
                       {QStringLiteral("sideColor"), stringProp(QStringLiteral("Side wall colour (#RRGGBB or #AARRGGBB); \"\" = the front colour, darkened"))},
                       {QStringLiteral("bevelColor"), stringProp(QStringLiteral("Bevel colour; \"\" = the front colour, slightly darkened"))},
                       {QStringLiteral("metallic"), numberProp(QStringLiteral("Metalness 0..1, default 0"), 0.0, 1.0)},
                       {QStringLiteral("roughness"), numberProp(QStringLiteral("Surface roughness 0..1, default 0.45"), 0.0, 1.0)},
                       {QStringLiteral("lightYaw"), numberProp(QStringLiteral("Key light direction in degrees, positive from the right, default 30"), -180.0, 180.0)},
                       {QStringLiteral("lightPitch"), numberProp(QStringLiteral("Key light elevation in degrees, positive from above, default 20"), -90.0, 90.0)},
                       {QStringLiteral("lightIntensity"), numberProp(QStringLiteral("Key light brightness, default 1"), 0.0, 4.0)},
                       {QStringLiteral("ambient"), numberProp(QStringLiteral("Ambient light 0..1, default 0.35"), 0.0, 1.0)}})},
        {QStringLiteral("animIn"), legacyTextAnimationSchema(QStringLiteral("Legacy entrance animation (maps onto animation.in)"))},
        {QStringLiteral("animOut"), legacyTextAnimationSchema(QStringLiteral("Legacy exit animation (maps onto animation.out)"))},
    });
}

QJsonObject speedPointSchema()
{
    return objectSchema({
        {QStringLiteral("pos"), numberProp(QStringLiteral("Normalised position 0..1 over trimmed source"))},
        {QStringLiteral("speed"), numberProp(QStringLiteral("Playback rate at this point"))},
        {QStringLiteral("inDx"), numberProp(QStringLiteral("Incoming tangent dx (curve space)"))},
        {QStringLiteral("inDy"), numberProp(QStringLiteral("Incoming tangent dy"))},
        {QStringLiteral("outDx"), numberProp(QStringLiteral("Outgoing tangent dx"))},
        {QStringLiteral("outDy"), numberProp(QStringLiteral("Outgoing tangent dy"))},
        {QStringLiteral("corner"), boolProp(QStringLiteral("Break tangent collinearity"))},
    });
}

// One entry of a model clip's `lights`; the array's index is the light's (1..4).
QJsonObject model3dLightsProp()
{
    return arrayProp(
        objectSchema({
            {QStringLiteral("enabled"), boolProp(QStringLiteral("Light on"))},
            {QStringLiteral("x"), numberProp(QStringLiteral("Across the clip's rect, 0 left .. 1 right"), -1.0, 2.0)},
            {QStringLiteral("y"), numberProp(QStringLiteral("Down the clip's rect, 0 top .. 1 bottom"), -1.0, 2.0)},
            {QStringLiteral("z"), numberProp(QStringLiteral("Clip heights from the model's centre; negative is nearer the viewer"), -3.0, 3.0)},
            {QStringLiteral("color"), stringProp(QStringLiteral("#rrggbb"))},
            {QStringLiteral("intensity"), numberProp(QStringLiteral("Brightness"), 0.0, 4.0)},
            {QStringLiteral("radius"), numberProp(QStringLiteral("Reach in clip heights"), 0.05, 5.0)},
            {QStringLiteral("cone"), numberProp(QStringLiteral("Spot angle in degrees; 180 is a point light"), 10.0, 180.0)},
            {QStringLiteral("aimX"), numberProp(QStringLiteral("Where a spot points, across the rect 0..1 on the plane through the model's centre"), 0.0, 1.0)},
            {QStringLiteral("aimY"), numberProp(QStringLiteral("Where a spot points, down the rect 0..1"), 0.0, 1.0)},
        }),
        QStringLiteral("Up to four lights, by index; give only the fields to change, or null to leave a light alone"));
}

QJsonObject exportSettingsProps()
{
    return {
        {QStringLiteral("bakes"), enumProp(QStringLiteral("Range bakes the export may reuse: fresh (default) skips stale ones and renders their range live; all reuses stale ones too (the old picture, faster); none renders everything live"),
                                           {QStringLiteral("fresh"), QStringLiteral("all"), QStringLiteral("none")})},
        {QStringLiteral("scale"), stringProp(QStringLiteral("Scale id from list_export_options"))},
        {QStringLiteral("height"), integerProp(QStringLiteral("Target height in pixels; 0 = project height"))},
        {QStringLiteral("fps"), QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("number"), QStringLiteral("string")}},
                                            {QStringLiteral("description"), QStringLiteral("Output fps; 0 = project rate. An fps id from list_export_options is also accepted as a string.")}}},
        {QStringLiteral("video"), stringProp(QStringLiteral("Video codec id from list_export_options.video (h264, h265, …)"))},
        {QStringLiteral("audio"), stringProp(QStringLiteral("Audio codec id from list_export_options.audio (aac, opus, …)"))},
        {QStringLiteral("rate"), enumProp(QStringLiteral("Rate control mode — decides whether crf or bitrate is honoured. Defaults to crf. Not listed by list_export_options; crf is only applied by codecs that support it, otherwise the encoder falls back to bitrate."),
                                          {QStringLiteral("crf"), QStringLiteral("bitrate")})},
        {QStringLiteral("crf"), integerProp(QStringLiteral("Quality when rate is crf (lower is better)"), 0, 51)},
        {QStringLiteral("bitrate"), integerProp(QStringLiteral("Video kbps when rate is bitrate"))},
        {QStringLiteral("preset"), stringProp(QStringLiteral("Encoder speed/quality preset. Defaults to the codec's own default (medium for x264, p4 for NVENC)."))},
        {QStringLiteral("audio_bitrate"), integerProp(QStringLiteral("Audio kbps"))},
        {QStringLiteral("audio_only"), boolProp(QStringLiteral("Encode audio only. Forced off when gif is true."))},
        {QStringLiteral("gif"), boolProp(QStringLiteral("Encode animated GIF. Forces audio_only off and, when no fps is given, 15fps."))},
        {QStringLiteral("work_area"), boolProp(QStringLiteral("Limit to the In/Out work area. Fails bad_args when no work area is set. Ignored when in/out are given."))},
        {QStringLiteral("embed_chapters"), boolProp(QStringLiteral("Embed timeline bookmarks as container chapters (default true when bookmarks exist)"))},
        {QStringLiteral("in"), numberProp(QStringLiteral("Range start seconds. Overrides work_area."))},
        {QStringLiteral("out"), numberProp(QStringLiteral("Range end seconds; must be greater than in."))},
        {QStringLiteral("sequence"), stringProp(QStringLiteral("Timeline to render: a sequence id from list_composites. Omitted or \"\" = the main timeline. Another timeline renders without bakes."))},
        // The app's own settings-map spellings, accepted so a map read from list_export_presets or a
        // saved profile can be sent back verbatim.
        {QStringLiteral("scaleId"), stringProp(QStringLiteral("Alias of scale"))},
        {QStringLiteral("targetHeight"), integerProp(QStringLiteral("Alias of height"))},
        {QStringLiteral("fpsNum"), integerProp(QStringLiteral("Output fps numerator (with fpsDen); alias of fps"))},
        {QStringLiteral("fpsDen"), integerProp(QStringLiteral("Output fps denominator"), 1, 1000)},
        {QStringLiteral("videoCodecId"), stringProp(QStringLiteral("Alias of video"))},
        {QStringLiteral("audioCodecId"), stringProp(QStringLiteral("Alias of audio"))},
        {QStringLiteral("rateControl"), enumProp(QStringLiteral("Alias of rate"), {QStringLiteral("crf"), QStringLiteral("bitrate")})},
        {QStringLiteral("videoBitrateKbps"), integerProp(QStringLiteral("Alias of bitrate"))},
        {QStringLiteral("videoPreset"), stringProp(QStringLiteral("Alias of preset"))},
        {QStringLiteral("audioBitrateKbps"), integerProp(QStringLiteral("Alias of audio_bitrate"))},
        {QStringLiteral("audioOnly"), boolProp(QStringLiteral("Alias of audio_only"))},
        {QStringLiteral("gifExport"), boolProp(QStringLiteral("Alias of gif"))},
        {QStringLiteral("exportWorkAreaOnly"), boolProp(QStringLiteral("Alias of work_area"))},
        {QStringLiteral("embedChapters"), boolProp(QStringLiteral("Alias of embed_chapters"))},
    };
}

struct Op {
    const char *name;
    const char *toolbox;
    const char *when;
    const char *description;
    QJsonObject schema;
    bool readOnly = false;
    bool destructive = false;
    bool idempotent = false;
};

// The hand-written op rows. A row whose op is in the typed registry (args/*Ops.cpp) is replaced by
// the registry's entry in ops(), so migrating an op never edits this list; the rows go in one
// clean-up at the end. The others are checked by validateArgs and dispatched by McpDispatcher's
// if-chains.
const QList<Op> &legacyOps()
{
    static const QList<Op> k = {
        { "import_media", "media", "Bring files into the bin",
          "Import local media files and block until each probe finishes (15s cap). Paths must be "
          "absolute (or file://). There is no directory-listing op: if the user named a file loosely "
          "(\"GX010023.mp4 in Downloads\", \"the wedding clip\"), glob or search with YOUR own "
          "filesystem tools, then pass the hits here. Returns {assets:[{id, index, name, kind, dur, "
          "pending}]}, plus missing:[paths that do not exist] and refreshed:[paths already in the bin] "
          "— treat a non-empty missing as \"search again\", not as a bin problem. A path already in "
          "the bin whose file changed on disk (same path, new content) is re-probed in place: its id "
          "is listed in reprobed and dur is the new length; clips keep the asset and are clamped if "
          "the media got shorter (undoable, \"Media refreshed\"). An id in stale could not be "
          "re-read and still describes the old file. On timeout returns "
          "error import_timeout with the same assets array and pending:true on the stragglers. Adding "
          "new files is not undoable.",
          objectSchema({{QStringLiteral("paths"),
                         arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                   QStringLiteral("Absolute file paths from your own filesystem search"))},
                        {QStringLiteral("folder"), stringProp(QStringLiteral("Bin folder id (or unique name) new files land in; \"\" for the bin root. Default: the folder the user is viewing. Paths already in the bin stay where they are"))},
                        {QStringLiteral("previews"), propWithDefault(boolProp(QStringLiteral("false: probe only; video and audio get no thumbnail or filmstrip until something needs one (the bin showing the file, or place_clip), which saves decoding on big scripted imports")), true)}},
                       {QStringLiteral("paths")}) },
        { "list_assets", "media", "See what is in the bin",
          "List imported assets. Returns {assets:[{index, id, name, kind, dur, w, h, folderId, proxy?}]}; "
          "proxy, on videos, is the create_proxies state; "
          "folderId \"\" is the bin root (see list_folders). usage:true adds clips, how many clips use "
          "each asset (inside composites too), and derived, how many assets were made from it (a "
          "stabilized render's original; in use even with clips 0; absent when none). There is no "
          "recording timestamp — \"in the order I shot them\" cannot be recovered from this list; "
          "sort by name or by the order they were imported.",
          objectSchema({{QStringLiteral("usage"),
                         boolProp(QStringLiteral("Add each asset's clip count"))}}),
          true, false, true },
        { "remove_unused_assets", "media", "Clear media no clip uses",
          "Remove every asset no clip uses (inside composites too), in one undo step. Kept: "
          "composite assets, each a whole nested timeline (kept_composites), and the originals of "
          "stabilized renders, which re-stabilizing reads (kept_sources); remove_asset takes one "
          "explicitly. dry_run:true only lists them. Returns {assets:[{id, name, kind}], removed, "
          "dry_run, kept_composites, kept_sources}. The files on disk are untouched.",
          objectSchema({{QStringLiteral("dry_run"),
                         boolProp(QStringLiteral("List what would go without removing it"))}}),
          false, true },
        { "list_missing_media", "media", "Find media whose file is gone",
          "Returns {missing:[{asset, name, path, clips}], n}: assets whose file isn't there any more "
          "(moved, renamed, or on a drive this session can't see), with how many clips use each. Fix "
          "them with relink_media.",
          objectSchema({}), true, false, true },
        { "relink_media", "media", "Point moved media at its new place",
          "Relinks missing media in one undo step. {from, to}: a folder or drive that moved, e.g. "
          "{from:\"/mnt/hd/VIDEOS\", to:\"/mnt/x/VIDEOS\"} (from may be another platform's path, e.g. "
          "\"D:/footage\"): each missing file under from is pointed at the same place under to (assets, "
          "clips, masks, transcripts, effect files). {search_dir}: finds each missing asset's file by name "
          "under that folder; missing files of one name it can't tell apart (no known size, or the same "
          "one) aren't guessed, and a search cut short at 200,000 files relinks nothing. A file is only "
          "relinked when it's there, isn't another asset's, and is the "
          "same size as before (when known); files still in place aren't touched. Returns {relinked:"
          "[{from, to}], n (paths), matched (from/to only: paths under from), still_missing:[{path, "
          "reason, tried?, asset?, candidates?}], still_missing_n, truncated?}; lists cut at 200. Error "
          "locked when a locked track holds one of the clips (a dry_run can't foresee that). "
          "dry_run:true reports without changing anything.",
          objectSchema({{QStringLiteral("from"), stringProp(QStringLiteral("Old folder or drive (absolute)"))},
                        {QStringLiteral("to"), stringProp(QStringLiteral("New folder or drive (absolute)"))},
                        {QStringLiteral("search_dir"), stringProp(QStringLiteral("Folder to search for missing files by name"))},
                        {QStringLiteral("dry_run"), boolProp(QStringLiteral("Report only"))}}) },
        { "create_proxies", "media", "Make preview proxies for footage",
          "Queue preview proxies (small, fast-decoding copies preview reads instead of the original; "
          "export always reads the original). Pick assets, the assets of clips, all:true (every video "
          "in the bin) or all_slow:true (every video that would preview slowly: past 1080p, or "
          "10-bit HEVC/AV1/VP9; probes each file, error timeout past a minute). A composite isn't a "
          "video: pick the clips inside it. Built one at a time in the background: poll "
          "proxy_status. Preview only reads them with useProxies on "
          "(set_ui_preferences). Not undoable: a proxy is a cache. Returns {queued:[ids], already:"
          "[{asset, state}], skipped:[{asset|clip, reason: not_video|missing|no_media|gone}], not_slow? (all_slow), queue:"
          "{busy, progress, current, queued}, useProxies, proxySize, proxyLocation, proxyFolder}.",
          objectSchema({{QStringLiteral("assets"),
                         arrayProp(assetRefProp(), QStringLiteral("Asset ids, names or indexes"))},
                        {QStringLiteral("clips"),
                         arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                   QStringLiteral("Clip ids whose assets get proxies"))},
                        {QStringLiteral("all"), boolProp(QStringLiteral("Every video asset"))},
                        {QStringLiteral("all_slow"), boolProp(QStringLiteral("Every video asset that would preview slowly"))}}) },
        { "proxy_status", "media", "Check preview proxies",
          "Per-asset proxy state for video assets: none, queued, building, ready (made by Drift at "
          "the current size) or linked (a file made elsewhere, matched by name). A failed build reads "
          "none with error. Default every video asset; or pick assets/clips. Returns {proxies:[{asset, "
          "name, state, error?, location?, path?}], counts:{state: n}, truncated? (rows cut at 500), queue:{busy, "
          "progress, current, queued}, useProxies, proxySize, proxyLocation, proxyFolder}; picked assets or clips with no video "
          "come back in skipped. location (ready/linked rows): beside, folder, cache or linked.",
          objectSchema({{QStringLiteral("assets"),
                         arrayProp(assetRefProp(), QStringLiteral("Asset ids, names or indexes"))},
                        {QStringLiteral("clips"),
                         arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                   QStringLiteral("Clip ids"))}}),
          true, false, true },
        { "remove_proxies", "media", "Delete preview proxies",
          "Drop queued proxies, stop one being built and delete the proxies Drift made at the current "
          "size (assets, clips or all:true). A linked proxy (made elsewhere) is never deleted. Not "
          "undoable. Returns {removed:[ids], kept:[{asset|clip, reason: none|linked|not_video|"
          "no_media}], queue, useProxies, proxySize, proxyLocation, proxyFolder}.",
          objectSchema({{QStringLiteral("assets"),
                         arrayProp(assetRefProp(), QStringLiteral("Asset ids, names or indexes"))},
                        {QStringLiteral("clips"),
                         arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                   QStringLiteral("Clip ids whose assets lose their proxies"))},
                        {QStringLiteral("all"), boolProp(QStringLiteral("Every video asset"))}}),
          false, true },
        { "cancel_proxies", "media", "Stop building proxies",
          "Empty the proxy queue (automatic ones from import included) and stop the one being built; "
          "one whose last frames already landed may still finish. Proxies already made stay. Returns "
          "{cancelled, queue, useProxies, proxySize, proxyLocation, proxyFolder}.",
          objectSchema({}) },
        { "rename_asset", "media", "Rename a bin row",
          "Rename an asset in the bin. Does not rename the file on disk. On a composite asset it renames "
          "that timeline, tab included.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("name"), stringProp(QStringLiteral("New display name"))}},
                       {QStringLiteral("asset"), QStringLiteral("name")}) },
        { "list_folders", "media", "See the bin's folder tree",
          "List media-bin folders. Returns {folders:[{id, name, parentId, count}]}; parentId \"\" is "
          "the bin root and count is the number of assets directly inside.",
          objectSchema({}), true, false, true },
        { "create_folder", "media", "Make a bin folder",
          "Create a media-bin folder. Names need not be unique. Returns {id}.",
          objectSchema({{QStringLiteral("name"), stringProp(QStringLiteral("Folder name"))},
                        {QStringLiteral("parent"), stringProp(QStringLiteral("Parent folder id (or unique name); omit or \"\" for the bin root"))}},
                       {QStringLiteral("name")}) },
        { "move_asset_to_folder", "media", "File an asset into a bin folder",
          "Move a bin asset into a folder. Clips on the timeline are unaffected. Returns {asset, "
          "folderId, changed}.",
          objectSchema({{QStringLiteral("asset"), assetRefProp()},
                        {QStringLiteral("folder"), stringProp(QStringLiteral("Folder id (or unique name); \"\" for the bin root"))}},
                       {QStringLiteral("asset"), QStringLiteral("folder")}) },
        { "rename_folder", "media", "Rename a bin folder",
          "Rename a media-bin folder. Returns {id, name, changed}.",
          objectSchema({{QStringLiteral("folder"), stringProp(QStringLiteral("Folder id (or unique name)"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("New name"))}},
                       {QStringLiteral("folder"), QStringLiteral("name")}) },
        { "delete_folder", "media", "Remove a bin folder",
          "Delete a media-bin folder. By default its assets and subfolders move up to its parent, "
          "as in the app. recursive:true instead removes every subfolder and every asset under it "
          "from the bin; it fails in_use (changing nothing) if any of those assets has clips on the "
          "timeline, and locked if one of them is a timeline with a locked track. One undo step. Returns "
          "{deleted:[folder ids], removedAssets}.",
          objectSchema({{QStringLiteral("folder"), stringProp(QStringLiteral("Folder id (or unique name)"))},
                        {QStringLiteral("recursive"), boolProp(QStringLiteral("Also remove subfolders and their assets (default false)"))}},
                       {QStringLiteral("folder")}),
          false, true },

        { "add_track", "timeline", "Need a new lane",
          "Prepend a track. New track becomes index 0, so every existing track index shifts down by "
          "one — re-read inspect before reusing track/index clip references. type transform adds a "
          "transform layer: a parent transform over every visual track from just below it down to "
          "span_end (default: the lowest visual track), holding one identity clip over the whole "
          "timeline. Returns {track, clip, span:{end, covers}} for it; move the group with "
          "set_transform on that clip.",
          objectSchema({{QStringLiteral("type"), enumProp(QStringLiteral("Track type"), kTrackTypes)},
                        {QStringLiteral("span_end"), integerProp(QStringLiteral("transform only: index (as numbered before the add) of the last track the layer covers"))}},
                       {QStringLiteral("type")}) },
        { "make_transform_layer", "timeline", "Move several tracks as one",
          "Add a transform layer directly above the topmost track holding one of `clips`, covering "
          "down to the lowest, with one clip over their time range (or [at, at+dur)). The clips keep "
          "their own transforms; set_transform on the returned clip moves, scales, rotates, turns in 3D "
          "(layer3d) and fades the whole group. One undo step. Returns {clip, track, index, "
          "span:{end, covers}}.",
          objectSchema({{QStringLiteral("clips"), arrayProp({{QStringLiteral("type"), QStringLiteral("string")}},
                                                            QStringLiteral("Clip ids to group"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start in seconds (default: the clips' earliest start)"))},
                        {QStringLiteral("dur"), numberProp(QStringLiteral("Duration in seconds (default: to the clips' latest end)"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Name for the transform clip"))}},
                       {QStringLiteral("clips")}) },
        { "add_camera", "timeline", "Add the scene camera, or cut to a new framing",
          "One viewpoint the whole timeline is seen through: position, rotation, an optional point "
          "of interest and zoom, all animatable. Adds the camera lane if it is missing. Without `at` "
          "the clip covers the whole sequence (what a first camera wants); with `at` it is one clip "
          "starting there, so two in a row read as a camera cut. A camera at rest looks exactly like "
          "no camera, so adding one changes nothing until you move it. Frame it with set_keyframe on "
          "the returned clip (for a path of several keys, write them with set_keyframes and "
          "interpolation \"smooth\" in one call) using positionX/positionY/z (the eye, world px: canvas top-left origin, y down, +z away "
          "from the viewer; at rest [w/2, h/2, -zoom]), rotationX/rotationY/rotation (pitch, yaw, "
          "roll, degrees; yaw is applied first, so the horizon stays level with zero roll), "
          "anchorX/anchorY/anchorZ (the point of interest, used when camera_look_at is given "
          "aimAtTarget:true) and perspective (zoom, px; real zoom, the eye does not move). With no "
          "keys, set_transform moves it too. While a camera runs it replaces each clip's own "
          "perspective, because a scene has one viewer. "
          "Returns {clip, track, index}.",
          objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Start in seconds (default: the whole sequence)"))},
                        {QStringLiteral("dur"), numberProp(QStringLiteral("Duration in seconds; only with `at`"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Name for the camera clip"))}},
                       {}) },
        { "set_transform_span", "timeline", "Change which tracks a transform layer covers",
          "Set the last track the transform layer at `track` covers, by track index (`end`) or by a "
          "clip on it (`end_clip`). The end must be a visual track below the layer and may not cut "
          "through a nested layer's span or reach past an enclosing one; bad_args lists the valid "
          "ends. Returns {track, span:{end, covers}}.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Transform layer track index"))},
                        {QStringLiteral("end"), integerProp(QStringLiteral("Index of the last covered track"))},
                        {QStringLiteral("end_clip"), stringProp(QStringLiteral("A clip id on the last covered track"))}},
                       {QStringLiteral("track")}) },
        { "remove_track", "timeline", "Delete a lane and its clips",
          "Delete a track and everything on it.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))}},
                       {QStringLiteral("track")}),
          false, true },
        { "set_track", "timeline", "Mute, solo, hide, lock or keep a lane out of export",
          "Set track muted/hidden/locked/solo. solo:true makes only soloed tracks heard (mute and hide "
          "still apply to a soloed track), in every timeline mix: playback, get_waveform, loudness and "
          "range measurements, export_video; solo:false clears it. The picture is unaffected, it is "
          "saved with the project, and inspect marks the track solo:true. Only an audio or video track "
          "can be soloed; solo:false works on any track. "
          "exclude_from_export:true makes it a review track: still "
          "shown and heard while editing, but left out of export_video and flatten_composite (e.g. a "
          "subtitle lane with the VO script to read along); export_video doesn't reuse a bake where its clips show (the preview still plays it). Refused "
          "on a transform or camera layer. Undoable.",
          objectSchema(mergeProps({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                                   {QStringLiteral("muted"), boolProp(QStringLiteral("Mute"))},
                                   {QStringLiteral("hidden"), boolProp(QStringLiteral("Hide from composite"))},
                                   {QStringLiteral("locked"), boolProp(QStringLiteral("Lock against edits"))},
                                   {QStringLiteral("solo"), boolProp(QStringLiteral("Hear only soloed tracks (audio; the picture is unaffected)"))},
                                   {QStringLiteral("exclude_from_export"), boolProp(QStringLiteral("Keep this track out of export (a review track)"))}},
                                  {}),
                       {QStringLiteral("track")}) },
        { "place_clip", "timeline", "Put media on the timeline",
          "Place an asset as a clip and return the new clip's id. When overlap is off (default) the "
          "start is pushed to the next free gap; the reply carries requested, placed, and "
          "reason:\"gap\" when they differ. Note `track` means two different things: with "
          "new_track:true it is the insert position of the new track, otherwise it is the destination "
          "track and a type mismatch fails type_mismatch. With `track` omitted, the first track "
          "accepting this asset is used, and a new track is created if none does. A composite asset "
          "(a timeline) goes on the main timeline only, and only once it has content.",
          objectSchema(mergeProps({{QStringLiteral("asset"), assetRefProp()},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Timeline start seconds (default: playhead)"))},
                                   {QStringLiteral("track"), integerProp(QStringLiteral("Destination track, or insert position when new_track is true"))},
                                   {QStringLiteral("new_track"), boolProp(QStringLiteral("Insert a new matching track above"))}},
                                  {})) },
        { "insert_clip", "timeline", "Insert media and push the rest along",
          "Insert an asset as a clip at an exact point, in one undo step. The point is `at` (seconds), "
          "or `before`/`after` a clip id. With ripple (default true) every later clip on the track "
          "moves right by the new clip's length, and so does every later clip on the tracks holding "
          "their linked audio, so A/V stays in sync; effect adjustments follow their clips. A locked "
          "track it would change refuses the insert. With ripple the "
          "point must be at a clip boundary or in a gap, not inside a clip (split it first); "
          "without it the space must already be free. `in`/`out` are source seconds within the "
          "media (default: the asset's bin trim, else its whole length); a range past the media "
          "fails bad_args. `track` defaults to the track of `before`/`after`, else the first that "
          "accepts the asset. Returns the new clip {id, track, index, start, dur, in, out}, "
          "moved:[{id, start}] with the final start of every clip the ripple moved, and "
          "removed_transitions:[ids] when a transition at the cut had to go (its clips no longer touch).",
          objectSchema(mergeProps({{QStringLiteral("asset"), assetRefProp()},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds to insert at"))},
                                   {QStringLiteral("before"), stringProp(QStringLiteral("Clip id to insert before (its start)"))},
                                   {QStringLiteral("after"), stringProp(QStringLiteral("Clip id to insert after (its end)"))},
                                   {QStringLiteral("track"), integerProp(QStringLiteral("Destination track"))},
                                   {QStringLiteral("in"), numberProp(QStringLiteral("Source in, seconds (default: the bin trim's in, else 0)"))},
                                   {QStringLiteral("out"), numberProp(QStringLiteral("Source out, seconds (default: the bin trim's out, else the media's end)"))},
                                   {QStringLiteral("ripple"), propWithDefault(boolProp(QStringLiteral("Push later clips right to make room")), true)}},
                                  {}),
                       {QStringLiteral("asset")}) },
        { "move_clip", "timeline", "Change a clip's start time",
          "Move a clip on its track. When overlap is off (default) the start may be pushed forward to "
          "the next gap; the reply carries requested, placed, and reason:\"gap\" when they differ. "
          "Or reorder: before/after (a clip id on the same track) puts it at that clip's start or "
          "end and moves the clips in between by its length, linked tracks too, in one undo step; "
          "the reply adds moved:[{id, start}] and any removed_transitions. Refused when the two are "
          "linked, a track is locked, or a clip would land on another or before 0.",
          objectSchema(mergeProps({{QStringLiteral("at"), numberProp(QStringLiteral("New start seconds"))},
                                   {QStringLiteral("before"), stringProp(QStringLiteral("Clip id to move in front of"))},
                                   {QStringLiteral("after"), stringProp(QStringLiteral("Clip id to move behind"))}},
                                  clipRefProps()),
                       {}) },
        { "set_sequence", "timeline", "Lay a track out from a list",
          "Make `track` exactly `clips`, end to end from `start` (default 0), in one undo step. An "
          "entry is {clip} (a clip on this track, keeping its settings) or {asset}, each with "
          "optional in/out (source seconds) and name. Unlisted clips on the track are deleted with "
          "their linked audio and effects; listed clips' linked audio moves with them. Refused, "
          "nothing changed, for a clip from another track or listed twice, a range past the media, "
          "clips linked to each other, a locked or adjustment track, or linked audio landing on "
          "another clip or before 0. Clear a track with delete_clips. Returns "
          "clips:[{id, start, dur}] in order, created, removed and any removed_transitions.",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("clips"),
                         arrayProp(objectSchema({{QStringLiteral("clip"), stringProp(QStringLiteral("Clip id on this track"))},
                                                 {QStringLiteral("asset"), assetRefProp()},
                                                 {QStringLiteral("in"), numberProp(QStringLiteral("Source in, seconds"))},
                                                 {QStringLiteral("out"), numberProp(QStringLiteral("Source out, seconds"))},
                                                 {QStringLiteral("name"), stringProp(QStringLiteral("Clip name"))}},
                                                {}),
                                   QStringLiteral("The track's clips, in order"))},
                        {QStringLiteral("start"), numberProp(QStringLiteral("Where the first clip starts, seconds"))}},
                       {QStringLiteral("track"), QStringLiteral("clips")}) },
        { "replace_clip", "timeline", "Put new media under a clip",
          "Swap the clip's media for another asset in place, in one undo step. The clip keeps its "
          "name, transform, effects and keyframes; linked audio follows when the new file has sound. "
          "A silent file leaves linked audio in place, loosely linked. in/out set the new source "
          "range (neither: the clip's length, shorter if the file runs out; a still takes none). "
          "With ripple (default) later clips, linked tracks too, move by the change in length; "
          "without, a longer clip must not land on the next. Returns moved:[{id, start}] and any "
          "removed_transitions.",
          objectSchema(mergeProps({{QStringLiteral("asset"), assetRefProp()},
                                   {QStringLiteral("in"), numberProp(QStringLiteral("Source in, seconds (alone: to the media's end)"))},
                                   {QStringLiteral("out"), numberProp(QStringLiteral("Source out, seconds (alone: from 0)"))},
                                   {QStringLiteral("ripple"), propWithDefault(boolProp(QStringLiteral("Move later clips by the change in length")), true)}},
                                  clipRefProps()),
                       {QStringLiteral("asset")}) },
        { "swap_clips", "timeline", "Exchange two clips' places",
          "Swap two clips on one track in one undo step: each takes the other's place, the clips "
          "between them move by the difference in length, and linked A/V moves along. Refused for "
          "different tracks, linked clips, a locked track, or a clip landing on another or before 0. "
          "Returns moved:[{id, start}] and any removed_transitions.",
          objectSchema({{QStringLiteral("a"), stringProp(QStringLiteral("Clip id"))},
                        {QStringLiteral("b"), stringProp(QStringLiteral("Clip id"))}},
                       {QStringLiteral("a"), QStringLiteral("b")}) },
        { "set_duration", "timeline", "Change timeline length",
          "Set the clip's timeline duration in seconds. Trims source out (or in if reversed). Clamped "
          "to the source material left after the current trim, so the applied dur in the reply may be "
          "shorter than requested; clips with no intrinsic length (text, shape, still image) accept "
          "any duration.",
          objectSchema(mergeProps({{QStringLiteral("duration"), numberProp(QStringLiteral("Seconds"))}},
                                  clipRefProps()),
                       {QStringLiteral("duration")}) },
        { "set_trim", "timeline", "Set source in/out",
          "Set source in/out points in seconds. Recomputes timeline duration from the span and speed. "
          "Values are not validated here — out <= in or a span past the end of the source is clamped "
          "downstream; read back in/out/dur from the reply. ripple:true (default false) also trims the "
          "clip's linked audio the same way and moves every later clip on its track (and on the tracks "
          "of their linked audio) by the change in length, whatever set_ripple says, in the same undo "
          "step; the reply then adds moved:[{id, start}]. A locked track it would change refuses it, "
          "and so does a clip sitting in the space a shorter trim would close.",
          objectSchema(mergeProps({{QStringLiteral("in"), numberProp(QStringLiteral("Source in seconds"))},
                                   {QStringLiteral("out"), numberProp(QStringLiteral("Source out seconds"))},
                                   {QStringLiteral("ripple"),
                                    propWithDefault(boolProp(QStringLiteral("Later clips follow the new length")), false)}},
                                  clipRefProps()),
                       {QStringLiteral("in"), QStringLiteral("out")}) },
        { "slip_clip", "timeline", "Show another part of the media in the same slot",
          "Slip: move the clip's source window and keep its start and length. by: source seconds "
          "(+ = later in the media, at any speed or direction), or in: the new source in point. Linked "
          "audio slips with it; a loosely linked clip doesn't. Stops at the media's ends: the reply has "
          "requested (echoes by, or the in point), slipped (the applied move, a delta in source seconds), and reason:\"media_start\"|\"media_end\" when it stopped short. A looped "
          "clip shifts its repeat instead, with no limit (by only; the reply adds loop_offset). "
          "Keyframes, fades, effects and transitions stay on the timeline. Face, depth, tracker and matte "
          "data follow the source but only cover the range they were analysed on (source_data lists "
          "them), and keys baked from them stay (baked_keys). Generated captions follow their words; "
          "cues whose words slip out are removed, and a caption clip left empty goes too (retimed_subtitles). One undo step. Refused for clips "
          "with no media (titles, shapes, stills, adjustments) and on a locked track, including a locked caption track or a locked lane holding a pinned effect of a removed caption clip (the whole slip is refused).",
          objectSchema(mergeProps({{QStringLiteral("by"), numberProp(QStringLiteral("Source seconds to move the window; + is later in the media"))},
                                   {QStringLiteral("in"), numberProp(QStringLiteral("New source in point, seconds"))}},
                                  clipRefProps())) },
        { "move_to_track", "timeline", "Move a clip to another lane",
          "Move a clip to another track. Type must match the destination, else type_mismatch. As in "
          "place_clip, `to_track` means two different things: with new_track:true it is the insert "
          "position of a new matching track (one past the last track appends), and the clip and the "
          "new track land in one undo step; otherwise it is the destination track. An adjustment "
          "clip or a locked source refuses new_track with type_mismatch.",
          objectSchema(mergeProps({{QStringLiteral("to_track"),
                                    integerProp(QStringLiteral("Destination track, or insert position when "
                                                               "new_track is true"))},
                                   {QStringLiteral("new_track"),
                                    boolProp(QStringLiteral("Insert a new matching track above and move the clip "
                                                            "onto it"))},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: current)"))}},
                                  clipRefProps()),
                       {QStringLiteral("to_track")}) },
        { "split_clip", "timeline", "Cut a clip in two",
          "Split a clip at `at` seconds (default: playhead). `at` must fall strictly inside the clip, "
          "else bad_args. Returns {clips:[original id, new id], at}; the original id keeps the left "
          "part.",
          objectSchema(mergeProps({{QStringLiteral("at"), numberProp(QStringLiteral("Timeline time seconds"))}},
                                  clipRefProps())) },
        { "delete_clip", "timeline", "Remove a clip",
          "Delete a clip and its linked A/V partner. Reversible with undo. The clip's effects and "
          "masks live on adjustments pinned to it; by default they stay on the timeline, unlinked, "
          "and keep applying to whatever sits under them. with_effects:true deletes them too, in "
          "the same undo step.",
          objectSchema(mergeProps({{QStringLiteral("with_effects"),
                                    boolProp(QStringLiteral("Also delete the adjustments pinned to the "
                                                            "clip (its effects and masks). Default false"))}},
                                  clipRefProps())),
          false, true },
        { "delete_clips", "timeline", "Remove several clips and close up",
          "Delete several clips in one undo step, with their linked A/V partners. With ripple "
          "(default true) the space they leave is closed, whatever set_ripple says: later clips "
          "move left, together with every track joined to theirs by linked clips, so A/V stays in "
          "sync. Overlapping or adjacent spaces close as one. A clip in the way on one of those "
          "tracks, or a locked one, refuses the delete (nothing changes). with_effects (default "
          "true, unlike delete_clip) also deletes the adjustments pinned to them. All ids must "
          "exist, or nothing is deleted (not_found lists the unknown ones). Returns removed:[ids] "
          "(partners and effects included) and moved:[{id, start}] with the final start of every "
          "clip that moved.",
          objectSchema({{QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip id")),
                                                            QStringLiteral("Clips to delete"))},
                        {QStringLiteral("ripple"), propWithDefault(boolProp(QStringLiteral("Close the space they leave")), true)},
                        {QStringLiteral("with_effects"),
                         propWithDefault(boolProp(QStringLiteral("Also delete the adjustments pinned to them")), true)}},
                       {QStringLiteral("clips")}),
          false, true },
        { "duplicate_clip", "timeline", "Copy a clip after itself",
          "Duplicate a clip immediately after it on the same track. Returns the new clip's id.",
          objectSchema(clipRefProps()) },
        { "undo", "timeline", "Revert the last edit",
          "Undo the last project edit; one apply batch is one step. Fails bad_args when the stack is "
          "empty. Does not cover the ops in catalog.limitations (import, save, playback, export, "
          "view-state toggles). set_beat_layers is the dangerous one: it changes the user's own "
          "snapping and cannot be undone. Use list_history and undo_to to jump further back.",
          objectSchema({}) },
        { "redo", "timeline", "Re-apply an undone edit",
          "Redo the last undone edit. Fails bad_args when there is nothing to redo.",
          objectSchema({}) },
        { "list_history", "timeline", "Read the undo stack",
          "Linear history (no branches). Returns {entries:[{index, label, short, snapshot?}] newest "
          "first, current, hash, short, total, linear:true}. index 0 is Origin (empty/loaded project); "
          "each later entry is one undo step. short is the first 12 chars of that version's SHA-256 "
          "(undo_to takes any ≥8-char prefix); hash is the full HEAD hash — the same bytes "
          "take_snapshot writes to <hash>.json. With an undo step limit set, each new step can drop the "
          "oldest and renumber the rest: keep the hash, not the index, across edits. Read-only.",
          objectSchema({{QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Newest entries to return"), 1, 10000), 20)}}),
          true, false, true },
        { "undo_to", "timeline", "Jump to a history version",
          "Restore the project to a linear history version. Pass index (from list_history) or hash "
          "(full SHA-256 or unique 8+ char prefix). Redo of later steps remains until the next edit, "
          "which discards them — there is no branching. Not itself undoable.",
          objectSchema({{QStringLiteral("index"),
                         integerProp(QStringLiteral("Target index from list_history (0 = Origin)"))},
                        {QStringLiteral("hash"),
                         stringProp(QStringLiteral("Content hash from list_history, or a unique prefix"))}}) },
        { "take_snapshot", "timeline", "Keep a JSON copy of HEAD",
          "Write the current history version as compact project JSON named <hash>.json under the app "
          "history folder. The file's SHA-256 is the same hash list_history reports. Does not change "
          "the project. Caps at 32 files (oldest dropped). Not undoable.",
          objectSchema({{QStringLiteral("label"),
                         stringProp(QStringLiteral("Optional note stored only in the reply"))}}) },
        { "clear_history", "timeline", "Free undo history",
          "Drop undo history to free memory and shrink the next save: keeps the newest keep_last "
          "steps that can be undone (default 0: none) and drops every undone (redo) step. The "
          "project is unchanged; media only the dropped steps used is no longer kept for them. "
          "Returns {removed, steps, index}. Not undoable.",
          objectSchema({{QStringLiteral("keep_last"),
                         propWithDefault(integerProp(QStringLiteral("Newest undoable steps to keep"), 0, 100000), 0)}}),
          false, true },
        { "set_history_limit", "timeline", "Cap or stop undo history",
          "This project's own undo history setting, saved with it; each part set overrides the app "
          "setting the user picks in Settings › General. steps: most steps that can be undone, "
          "oldest dropped first; 0 = no history, -1 = no limit; a non-zero value turns history on "
          "even when the app has it off. persist: true saves history into the project, false keeps "
          "it for this session only (with history on again, unset persist follows the app setting, "
          "or the session when the app has history off). reset:true drops both parts first. "
          "Returns {mode, steps, source, steps_kept}. Not undoable.",
          objectSchema({{QStringLiteral("steps"),
                         integerProp(QStringLiteral("Most undoable steps; 0 = no history, -1 = no limit"), -1, 100000)},
                        {QStringLiteral("persist"),
                         boolProp(QStringLiteral("Save history into the project (true) or keep it for this session only (false)"))},
                        {QStringLiteral("reset"),
                         boolProp(QStringLiteral("Drop this project's setting and use the app's"))}}) },
        { "history_stats", "timeline", "How much undo history holds",
          "Returns {steps, undoable, redoable, snapshots (project copies held in memory), "
          "saved_with_project, history_only_media (count of files only history still uses), "
          "history_only_media_paths (first 20), settings:{mode, steps, source}}. size:true adds "
          "json_bytes, the history as uncompressed JSON (what a save adds before compression; memory "
          "use is higher and not measured); it serialises every state, so it is slow on a long history.",
          objectSchema({{QStringLiteral("size"),
                         boolProp(QStringLiteral("Also measure json_bytes (serialises every state)"))}}),
          true, false, true },
        { "list_snapshots", "timeline", "On-disk history JSON files",
          "Snapshots written by take_snapshot. Returns {snapshots:[{hash, short, path, bytes, savedAt}]}.",
          objectSchema({}), true, false, true },
        { "restore_snapshot", "timeline", "Reset to a saved JSON",
          "If hash is still on the undo stack, same as undo_to. Otherwise load the on-disk JSON and "
          "clear the stack (new Origin). Linear — redo history is discarded. Not undoable.",
          objectSchema({{QStringLiteral("hash"),
                         stringProp(QStringLiteral("Snapshot hash or unique prefix"))}},
                       {QStringLiteral("hash")}) },
        { "changes", "timeline", "What changed since a revision",
          "The edits after revision `since` (from inspect or a previous call), oldest first, made in "
          "the editor or by you, undo/redo included. Each: {revision, source:mcp|ui, kind:edit|undo|redo, "
          "label, clips:[{id, change:added|removed|changed, track, sequence, fields, from_track, "
          "split_from}], tracks, assets, settings}; a batch is one entry. Without since, just the "
          "current revision. more:true: call again from the last revision. The log starts at your "
          "first call this session and keeps 500 edits; truncated:true (or detail:false on an old "
          "entry) means some detail is gone: re-read inspect.",
          objectSchema({{QStringLiteral("since"), integerProp(QStringLiteral("Revision you last saw"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Most edits to return"), 1, 500), 50)}}),
          true, false, true },
        { "diff", "timeline", "Compare two project versions",
          "What differs between two states: clips added, removed or changed (with the fields), "
          "tracks and assets. from/to: a hash from list_history or take_snapshot (8+ chars) or "
          "\"head\" (default for to). E.g. check a scripted round, or what undo_to would revert.",
          objectSchema({{QStringLiteral("from"), stringProp(QStringLiteral("Older state: hash or head"))},
                        {QStringLiteral("to"), stringProp(QStringLiteral("Newer state: hash or head (default)"))}},
                       {QStringLiteral("from")}),
          true, false, true },
        { "set_overlap", "timeline", "Allow clips to overlap",
          "Project setting. Off (default): place/move push to the next gap. On: requested start is kept.",
          objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("Allow overlapping clips"))}},
                       {QStringLiteral("enabled")}) },

        { "set_transform", "canvas", "Position, size, rotate, fade a clip",
          "Set canvas transform. Anchor model: positionX/positionY is where the clip's anchor lands on the canvas "
          "(project px, 0,0 = top-left; default the canvas centre, which is the clip's centre while the anchor is unset); "
          "scaleX/scaleY (or `scale` for both) resize the clip about its anchor, 1 = its fit size (frameW x frameH, "
          "read-only in the reply), so scaling never moves positionX/Y; rotation turns about the anchor. "
          "The reply's `box` {x,y,w,h} is the derived, unrotated on-canvas rect and cannot be written. 3D follows After Effects: "
          "x right, y down, z AWAY from the viewer (right-handed), and rotations pivot on the anchor point. Omitted fields are "
          "left unchanged. IMPORTANT: if the property is already animated (2+ keys), or autoKey is "
          "on, the write creates/updates a keyframe at the CURRENT PLAYHEAD (or at `at`, timeline "
          "seconds) instead of setting a constant value; that time must be inside the clip, else "
          "bad_args and nothing is written. A property with 0 or 1 key just takes the value. Use set_property_keyframes_enabled(false) or "
          "remove the keys for an unconditional value. Fails bad_args on audio clips and when no "
          "transform field is supplied.",
          objectSchema(mergeProps({{QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds for the keyframe when the write keys (default: playhead); must be inside the clip"))},
                                   {QStringLiteral("positionX"), numberProp(QStringLiteral("Canvas x in pixels where the clip's anchor lands (default: canvas centre)"))},
                                   {QStringLiteral("positionY"), numberProp(QStringLiteral("Canvas y in pixels where the clip's anchor lands (default: canvas centre)"))},
                                   {QStringLiteral("scaleX"), numberProp(QStringLiteral("Horizontal scale factor, 1 = fit size (not source resolution); scales about the anchor"))},
                                   {QStringLiteral("scaleY"), numberProp(QStringLiteral("Vertical scale factor, 1 = fit size; scales about the anchor"))},
                                   {QStringLiteral("scale"), numberProp(QStringLiteral("Uniform scale: sets scaleX and scaleY to this value; an explicit scaleX/scaleY wins"))},
                                   {QStringLiteral("rotation"), numberProp(QStringLiteral("Degrees clockwise"))},
                                   {QStringLiteral("layer3d"), boolProp(QStringLiteral("Make the clip a 3D layer (true) or flat (false). Writing any of the 3D fields below turns it on; false resets them to 0 and the default perspective"))},
                                   {QStringLiteral("depth_occlude"), boolProp(QStringLiteral("Occlude by depth: this 3D layer hides and is hidden by other depth-occluding 3D layers (model and procedural clips) by z instead of track order. Needs a 3D layer with blend mode Normal; set it on every clip that should sort"))},
                                   {QStringLiteral("motion_blur"), boolProp(QStringLiteral("Turn transform motion blur on or off: blurs the clip's own keyframed and animated movement (position, scale, rotation, parent transforms). Movement inside the footage is not blurred: add the `motion.blur` effect (\"Video Motion Blur\") for that. Plain value, not keyframed; refused on audio, camera, transform-layer, model and procedural clips"))},
                                   {QStringLiteral("shutter_angle"), numberProp(QStringLiteral("Motion blur shutter angle in degrees, 0-360 (default 180); larger blurs more of the keyframed movement"))},
                                   {QStringLiteral("motion_blur_quality"), enumProp(QStringLiteral("Motion blur sample quality"), {QStringLiteral("auto"), QStringLiteral("low"), QStringLiteral("high")})},
                                   {QStringLiteral("rotationX"), numberProp(QStringLiteral("Rotation about X in degrees (right-handed; + tips the top edge toward the viewer)"))},
                                   {QStringLiteral("rotationY"), numberProp(QStringLiteral("Rotation about Y in degrees (right-handed; + swings the right edge toward the viewer)"))},
                                   {QStringLiteral("z"), numberProp(QStringLiteral("Position Z in pixels; + away from the viewer, - toward it (After Effects' convention)"))},
                                   {QStringLiteral("anchorX"), numberProp(QStringLiteral("Anchor X in frame pixels (unscaled, from the frame's left edge): the pivot for scale and rotation, and the point positionX/Y places. Unset = the frame centre"))},
                                   {QStringLiteral("anchorY"), numberProp(QStringLiteral("Anchor Y in frame pixels from the frame's top edge. Unset = the frame centre"))},
                                   {QStringLiteral("anchorZ"), numberProp(QStringLiteral("Anchor point Z in pixels out of the clip's plane (+ away from the viewer; default 0)"))},
                                   {QStringLiteral("perspective"), numberProp(QStringLiteral("Eye distance from the canvas centre in pixels; smaller = stronger perspective. The default follows the project height (a 50 mm lens on a 36 mm film back: 2250 for a 1080 px canvas)"))},
                                   {QStringLiteral("opacity"), numberProp(QStringLiteral("Opacity"), 0, 1)}},
                                  clipRefProps())) },
        { "reset_transform", "canvas", "Reset a clip's position, size and rotation",
          "Reset position (canvas centre), scale (1), rotation, 3D rotation/position Z/anchor/perspective (and the 3D layer switch), opacity, and flips to defaults. "
          "Video, image and vector clips return to their own shape fitted and centred on the canvas; other clips fill the canvas.",
          objectSchema(clipRefProps()) },

        { "seek", "playback", "Jump the playhead",
          "Move the playhead to `at` seconds and return the clamped position. Worth doing before ops "
          "that read the playhead: set_transform, capture, split_clip, freeze_frame, "
          "upsert_subtitle_cue, paste_at_playhead, and any add_* with `at` omitted.",
          objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Seconds; clamped to the project duration"))}},
                       {QStringLiteral("at")}) },
        { "play", "playback", "Let the timeline run (loops the work area if set)",
          "Start playback from the current playhead, looping over the work area when one is set. "
          "Playback moves the playhead, which changes where playhead-based ops land — pause before "
          "editing. Returns {playing}.",
          objectSchema({}) },
        { "pause", "playback", "Freeze the playhead before playhead-based edits",
          "Pause playback, leaving the playhead where it stopped. Returns {playing}. capture pauses "
          "on its own.",
          objectSchema({}) },
        { "set_work_area", "playback", "Set the In/Out range",
          "Set the In/Out work area, used for loop playback and for export_video's work_area option. "
          "out must be greater than in, else bad_args. Read it back from inspect as work_in/work_out, "
          "which are absent when no work area is set.",
          objectSchema({{QStringLiteral("in"), numberProp(QStringLiteral("In point seconds"))},
                        {QStringLiteral("out"), numberProp(QStringLiteral("Out point seconds; must be greater than in"))}},
                       {QStringLiteral("in"), QStringLiteral("out")}) },
        { "clear_work_area", "playback", "Clear the In/Out range",
          "Remove the In/Out work area. Afterwards export_video with work_area:true fails bad_args, "
          "and inspect stops reporting work_in/work_out.",
          objectSchema({}) },
        { "list_bakes", "playback", "See pre-rendered ranges and which went stale",
          "List the range bakes: stretches of the main timeline rendered once into the app's cache so "
          "the preview plays them smoothly (Video menu > Bakes in the app). Returns {bakes:[{id, start, "
          "end, state, bytes, quality, width, height, progress?}], n, stale, busy, progress?, queued, "
          "file_bytes, quality} by start. A bake is the whole picture, every track. state is fresh, "
          "stale (something drawn under it changed since: a clip, transition or track, the canvas, or "
          "a source file; undoing the edit makes it fresh again) or baking; the running bake is the "
          "row id \"pending\" until its first frames land. bytes counts the GOPs a bake is first to "
          "hold, so a split piece can read 0. Staleness is re-checked on every call. A "
          "stale bake still plays in the preview (unless the canvas size or fps changed); export_video renders its range live unless bakes:\"all\"; "
          "capture and frames always render live. quality is the preset new bakes get (compact, "
          "balanced, high; the user picks it in the Bakes dialog). Bakes aren't part of the project: "
          "not saved with it, not undoable, never dirty it.",
          objectSchema({}), true },
        { "bake_range", "playback", "Pre-render a heavy stretch so playback stays smooth",
          "Queue a bake of main-timeline seconds [from, to), widened to whole frames and cut at the "
          "timeline's end, at the user's bake quality. The work area is left alone. Async: returns "
          "{start, end, busy, queued} at once; wait_idle({kinds:[\"bake\"]}) or poll list_bakes. Bakes "
          "run one at a time, and starting one pauses playback; the same range twice is queued once. "
          "A new bake replaces what older bakes hold under it (they are trimmed, or split into a piece "
          "with a new id). bad_args when the range holds no frame, and while a composite is open "
          "(bakes are of the main timeline: open_composite({main:true}) first); io_error when the "
          "cache file can't be opened. Not undoable; the project is not changed.",
          objectSchema({{QStringLiteral("from"), numberProp(QStringLiteral("Start, main-timeline seconds (>= 0)"))},
                        {QStringLiteral("to"), numberProp(QStringLiteral("End seconds; must be greater than from"))}},
                       {QStringLiteral("from"), QStringLiteral("to")}) },
        { "rebake", "playback", "Re-render a stale bake, or every stale one",
          "Bake bake id's range again (any state), or every stale bake with stale:true, at the user's "
          "bake quality. Pass one of id or stale. The new bake gets a new id: read list_bakes once it's "
          "done. Async like bake_range: returns {start, end} for id or {n} (stale bakes queued, or already queued) for "
          "stale, plus {busy, queued}. conflict while a bake runs or waits (wait_idle or cancel_bake "
          "first). not_found for an unknown id, \"pending\" included; bad_args when the bake now lies "
          "past the timeline's end; io_error when the cache can't be opened. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Bake id from list_bakes"))},
                        {QStringLiteral("stale"), boolProp(QStringLiteral("Every stale bake instead of one id"))}}) },
        { "delete_bake", "playback", "Drop a bake, or all of them, to free cache space",
          "Delete bake id, or every bake with all:true; playback and export render that range live "
          "again. The project is not changed and only the bake cache is touched (its space is reused by "
          "later bakes). With id: conflict while a bake runs (cancel_bake or "
          "wait_idle({kinds:[\"bake\"]}) first). all:true also stops the running bake and empties the "
          "queue; then pending:true, and the bakes go once it has stopped. Returns {deleted:[ids as of the call], "
          "pending?, busy, queued}. Not undoable.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("Bake id from list_bakes"))},
                        {QStringLiteral("all"), boolProp(QStringLiteral("Every bake"))}}),
          false, true },
        { "cancel_bake", "playback", "Stop the running bake and empty the queue",
          "Stop the running bake and empty the queue. The frames it baked so far stay, as a shorter "
          "bake. Returns {cancelled, busy, queued}: cancelled is false when nothing ran or waited. The "
          "bake stops shortly after; wait_idle({kinds:[\"bake\"]}) to be sure.",
          objectSchema({}) },

        { "add_text", "text", "Put a title or caption on the timeline",
          "Add a text clip on a text track, creating one if needed, and return the new clip's id. "
          "Empty text becomes \"Text\".",
          objectSchema({{QStringLiteral("text"), stringProp(QStringLiteral("Caption"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("preset"), stringProp(QStringLiteral("Optional text style pack id from list_text_presets"))}}) },
        { "list_title_templates", "text", "Ready-made titles and lower thirds",
          "Returns {templates:[{id, label, category, duration, fields:[{key, label, text}]}]}. "
          "fields are the editable text; pass their keys as `texts` to insert_title_template.",
          objectSchema({}), true, false, true },
        { "insert_title_template", "text", "Drop a multi-element title or lower third on the timeline",
          "Place a template's text and shape clips at `at` (default: playhead) on free tracks above the "
          "video, loosely linked. They stay ordinary clips: edit with set_text, or pass `texts` "
          "{field key: text}. One undo step. Returns {clips, start, duration, text_clip}.",
          objectSchema({{QStringLiteral("template"), stringProp(QStringLiteral("Template id from list_title_templates"))},
                        {QStringLiteral("at"), numberProp(QStringLiteral("Start seconds (default: playhead)"))},
                        {QStringLiteral("texts"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                              {QStringLiteral("description"), QStringLiteral("Replacement copy {field key: text}; unnamed fields keep the placeholder")}}}},
                       {QStringLiteral("template")}) },
        { "save_title_template", "text", "Save clips as a title template",
          "Turn the given clips (default: the selection) into a template in the user folder, the reverse "
          "of insert_title_template: boxes, sizes, fonts, colours, timing relative to the earliest clip, "
          "and preset in/out/loop animations. Gradients, keyframes, rotation and inline animators are "
          "not kept. Each text clip becomes a field keyed by its name. Returns {id, label, elements}; "
          "the template appears in list_title_templates.",
          objectSchema({{QStringLiteral("name"), stringProp(QStringLiteral("Template name"))},
                        {QStringLiteral("clips"), arrayProp(stringProp(QStringLiteral("Clip id")), QStringLiteral("Clip ids; default: the selection"))},
                        {QStringLiteral("category"), stringProp(QStringLiteral("lower-third, title, chapter, call-to-action, quote, credits, callout or end-card (default: title)"))}},
                       {QStringLiteral("name")}) },
        { "set_text", "text", "Change caption copy or style",
          "Set text content and/or a partial style patch. Only supplied style keys change; omitted "
          "ones keep their current value. wordRoles gives single words of a text clip a role from the "
          "style's palette (style.roles: 0 base, 1 active, 2-4 emphasis), so one title can mix looks.",
          objectSchema(mergeProps({{QStringLiteral("text"), stringProp(QStringLiteral("New content"))},
                                   {QStringLiteral("wordRoles"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                             {QStringLiteral("description"), QStringLiteral("{word index: role}; role -1 returns the word to the accent rule (text clips)")}}},
                                   {QStringLiteral("style"), textStyleSchema()}},
                                  clipRefProps())) },

        { "list_effects", "effects", "See available video effects",
          "The installable catalog, not what is on a clip. Default reply is compact: "
          "{cats:{<cat>:[{id, label}…]}, n}. Pass id for one effect with its params "
          "[{key, type, default, min, max, bool}], cat for a whole category with params, or q for a "
          "substring match (params included when ≤5 hits). Use id with add_effect and param keys with "
          "set_effect_param. To see a clip's current stack use inspect({clips:true,detail:true}).",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("One effect id (aliases such as adjust_contrast resolve)"))},
                        {QStringLiteral("cat"), stringProp(QStringLiteral("Category name from the default reply"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max rows for q"), 1, 500), 50)}}),
          true, false, true },
        { "list_audio_effects", "effects", "See available audio effects",
          "The installable catalog, not what is on a clip. Same shape and modes as list_effects: "
          "compact {cats, n} by default; id, cat or q for params. Use id with add_audio_effect.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("One audio effect id"))},
                        {QStringLiteral("cat"), stringProp(QStringLiteral("Category name from the default reply"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max rows for q"), 1, 500), 50)}}),
          true, false, true },
        { "list_transitions", "effects", "See available transitions",
          "Same shape and modes as list_effects: compact {cats, n} by default; id, cat or q for "
          "params. Pass the id as `kind` to add_transition (default crossfade).",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("One transition id"))},
                        {QStringLiteral("cat"), stringProp(QStringLiteral("Category name from the default reply"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/cat"))},
                        {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max rows for q"), 1, 500), 50)}}),
          true, false, true },
        { "list_animations", "effects", "See shader-based in/out animation packages",
          "Lists installed animation packages (bundled, add-ons and your own): {animations:[{id, "
          "displayName, category, directions, defaultDurationMs}], n}. Pass the id as `kind` to "
          "set_animation; built-in kinds (slideUp, pop, …) are not listed here. Loop-only packages "
          "are for text slots and appear in list_text_animations instead.",
          objectSchema({{QStringLiteral("id"), stringProp(QStringLiteral("One animation id"))},
                        {QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/name/category"))}}),
          true, false, true },
        { "add_effect", "effects", "Put a video effect on a clip",
          "Append a video effect to the end of the clip's stack. Returns effectIndex — its stack "
          "position, which is what every other effect op takes as index (the reply's own index is "
          "the clip's position on its track). Ids are matched case-insensitively with '.' and "
          "'_' interchangeable; an unknown id fails not_found with the nearest ids. The stack is "
          "stored on an adjustment clip linked to the target (created on its own lane the first "
          "time, and reported as host:{track,index,clip}); keep addressing the original clip in "
          "every effect op, and expect that extra lane in inspect.",
          objectSchema(mergeProps({{QStringLiteral("effect"), stringProp(QStringLiteral("Effect catalog id from list_effects"))}},
                                  clipRefProps()),
                       {QStringLiteral("effect")}) },
        { "copy_effects", "effects", "Give other clips the same grade",
          "Copy a clip's whole effect stack (video and audio effects, with their keyframes rescaled "
          "to each target's length) onto other clips, appended after any effects they already have, "
          "in one undo step. Audio effects only land on clips with audio. Clears nothing: remove a "
          "target's effects first for a replacement. Repeated target ids count once. "
          "Fails before anything is changed: not_found when the source has no effects or a target "
          "id is unknown, bad_args for an adjustment target or an effect the target's track can't take. Returns to:[{id, effects, "
          "audioEffects}] with what each target actually received, and not_installed:[ids] for "
          "copied effects whose addon is missing.",
          objectSchema({{QStringLiteral("from"), stringProp(QStringLiteral("Source clip id"))},
                        {QStringLiteral("to"), arrayProp(stringProp(QStringLiteral("Target clip id")),
                                                         QStringLiteral("Target clip ids"))}},
                       {QStringLiteral("from"), QStringLiteral("to")}),
          false, false },
        { "remove_effect", "effects", "Remove a video effect",
          "Remove a video effect by stack index. Later effects shift down one position.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()}}),
                       {QStringLiteral("clip"), QStringLiteral("index")}),
          false, true },
        { "remove_all_effects", "effects", "Strip every effect from a clip",
          "Remove all of a clip's video and audio effects in one undo step: the adjustments pinned "
          "to it are deleted, and a nested lane left empty goes too. masks:true also removes its "
          "masks. The clip's effect host id (from add_effect) works too. Only this clip: a linked "
          "audio partner keeps its own effects, so call again with its id. Returns removed, the "
          "number of adjustment clips deleted (0: nothing to remove, no undo step).",
          objectSchema(mergeProps({{QStringLiteral("masks"),
                                    boolProp(QStringLiteral("Also remove the clip's masks. Default false"))}},
                                  clipRefProps())),
          false, true, true },
        { "set_effect_param", "effects", "Tweak a video effect",
          "Set one numeric/boolean video effect parameter, or a clip param (type \"clip\", e.g. "
          "depth.occlude's target) to a clip id string — \"\" leaves the choice to the effect. Fails "
          "not_found on a key the effect does not declare or a stack index that is not there. Take "
          "keys from list_effects({id}). Use set_effect_color_param for colors.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                   {QStringLiteral("key"), stringProp(QStringLiteral("Parameter key from the effect's params in list_effects"))},
                                   {QStringLiteral("value"),
                                    QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("number"), QStringLiteral("string")}},
                                                {QStringLiteral("description"), QStringLiteral("Value (booleans as 0/1; a clip id for clip params); range from list_effects({id})")}}}}),
                       {QStringLiteral("clip"), QStringLiteral("index"), QStringLiteral("key"), QStringLiteral("value")}) },
        { "add_audio_effect", "effects", "Put an audio effect on a clip",
          "Append an audio effect to the clip's audio stack. Returns effectIndex — its stack position. The "
          "audio stack is numbered separately from the video effect stack. Fails not_found on an "
          "unknown id. Like add_effect, the stack lives on a linked adjustment clip reported as "
          "host; keep addressing the original clip.",
          objectSchema(mergeProps({{QStringLiteral("effect"), stringProp(QStringLiteral("Audio effect catalog id from list_audio_effects"))}},
                                  clipRefProps()),
                       {QStringLiteral("effect")}) },
        { "remove_audio_effect", "effects", "Remove an audio effect",
          "Remove an audio effect by stack index. Later effects shift down one position.",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()}}),
                       {QStringLiteral("clip"), QStringLiteral("index")}),
          false, true },
        { "set_audio_effect_param", "effects", "Tweak an audio effect",
          "Set one audio effect parameter (booleans as 0/1). Fails not_found on a key the effect does "
          "not declare or a stack index that is not there. Take keys from list_audio_effects({id}).",
          objectSchema(effectOpProps({{QStringLiteral("index"), effectIndexProp()},
                                   {QStringLiteral("key"), stringProp(QStringLiteral("Parameter key from list_audio_effects"))},
                                   {QStringLiteral("value"), numberProp(QStringLiteral("Value (booleans as 0/1); range from list_audio_effects({id})"))}}),
                       {QStringLiteral("clip"), QStringLiteral("index"), QStringLiteral("key"), QStringLiteral("value")}) },
        { "add_transition", "effects", "Bridge two adjacent clips",
          "Add or replace a transition between this clip and the next eligible clip on the same track "
          "(the neighbour with the earliest start after it); fails bad_args when there is none. Video, "
          "shape, text and audio tracks take transitions; on an audio track only the sound matters, so "
          "only crossfade and dip kinds are accepted. Where clips only touch (a butt cut), the audio "
          "plays on into the media past the cut for a true crossfade, and dips through silence on a "
          "side with no media to spare. With linked_audio (default), a transition between two video "
          "clips whose separated audio sits back to back on one audio track gets the same crossfade "
          "there too, and later duration/kind/curve changes and removal carry across. Duration is "
          "forced to the physical overlap when the clips already overlap, and is floored at 0.1s "
          "otherwise. Replacing an existing transition clears its parameter overrides. Returns {id, "
          "kind, dur, track} — keep id for remove_transition and set_transition_*.",
          objectSchema(mergeProps(
              {{QStringLiteral("kind"),
                propWithDefault(stringProp(QStringLiteral("Transition id from list_transitions; an unknown id fails not_found with the nearest ids")),
                                QStringLiteral("crossfade"))},
               {QStringLiteral("duration"), numberProp(QStringLiteral("Seconds (ignored when clips already overlap)"))},
               {QStringLiteral("linked_audio"), propWithDefault(boolProp(QStringLiteral("Mirror onto the clips' linked audio")), true)}},
              clipRefProps())) },
        { "remove_transition", "effects", "Remove a transition",
          "Remove a transition by id from a track. Transition ids are unique within a track only, so "
          "track is required. Ids come from add_transition or inspect({clips:true,detail:true}).",
          objectSchema({{QStringLiteral("track"), integerProp(QStringLiteral("Track index"))},
                        {QStringLiteral("id"), transitionIdProp()}},
                       {QStringLiteral("track"), QStringLiteral("id")}),
          false, true },

        { "set_project_setup", "project", "Change canvas size or frame rate",
          "Set project width, height, and fps. Changing width/height rebases every clip's canvas "
          "transform onto the new size (same helper apply_canvas_crop uses) so existing clips stay "
          "visually in place rather than jumping; fps does not retime clips.",
          objectSchema({{QStringLiteral("width"), integerProp(QStringLiteral("Canvas width pixels"))},
                        {QStringLiteral("height"), integerProp(QStringLiteral("Canvas height pixels"))},
                        {QStringLiteral("fps"), integerProp(QStringLiteral("Frames per second"))}},
                       {QStringLiteral("width"), QStringLiteral("height"), QStringLiteral("fps")}) },
        { "set_background", "project", "Change canvas background",
          "Set background kind, color, blur strength, and/or blur scale. At least one field is required. "
          "blurStrength and blurScalePercent only have a visible effect when kind is blur. kind=transparent clears "
          "the canvas so alpha video and export with VP9 (alpha) / ProRes 4444 keep holes.",
          objectSchema({                        {QStringLiteral("kind"), enumProp(QStringLiteral("Background kind"),
                                                          {QStringLiteral("color"), QStringLiteral("blur"),
                                                           QStringLiteral("transparent")})},
                        {QStringLiteral("color"), stringProp(QStringLiteral("Background color #AARRGGBB"))},
                        {QStringLiteral("blurStrength"), numberProp(QStringLiteral("Blur amount"), 0, 200)},
                        {QStringLiteral("blurScalePercent"), integerProp(QStringLiteral("Blur scale in percent"),
                                                                        drift::Background::minBlurScalePercent,
                                                                        drift::Background::maxBlurScalePercent)}}) },
        { "set_metadata", "project", "Set project title and author",
          "Set project metadata. Omitted fields are left unchanged.",
          objectSchema({{QStringLiteral("title"), stringProp(QStringLiteral("Project title"))},
                        {QStringLiteral("author"), stringProp(QStringLiteral("Author name"))},
                        {QStringLiteral("description"), stringProp(QStringLiteral("Project description"))}}) },
        { "quit_instance", "project", "Quit an agent-launched instance",
          "Quit this Drift process. Only an instance started by launch_instance (an isolated "
          "session) accepts it; the user's own editor answers not_isolated. Refuses busy while a "
          "save or load is running, and unsaved_changes when inspect.dirty is true unless "
          "discard:true. Through the stdio bridge, use close_instance({id}) instead.",
          objectSchema({{QStringLiteral("discard"),
                         boolProp(QStringLiteral("Quit even with unsaved changes, losing them"))}}),
          false, true },
        { "get_performance", "project", "Read playback and cache settings",
          "The global settings that decide how much is decoded and kept (Settings › Performance and "
          "Settings › Preview). Returns {settings:{frame_cache_mib (0 = automatic), preview_quality, "
          "decode_mode, read_ahead_ms, continuous_read_ahead, stale_frame_lag_ms, target_pool_max, "
          "target_pool_mib, upload_cache_max, upload_cache_mib, reader_history_mib, "
          "prefer_hardware_export}, frame_cache_budget_mib (what the frame cache is actually capped "
          "at, automatic resolved), decode_modes:[ids decode_mode takes on this machine]}.",
          objectSchema({}), true, false, true },
        { "set_performance", "project", "Tune playback and cache settings",
          "Change the global settings get_performance reports; only supplied keys change. They are "
          "the user's own settings, kept across sessions: change them for a round, then pass the "
          "reply's previous back to restore them. frame_cache_mib caps the decoded frame cache (0 = "
          "automatic, an eighth of RAM (a sixteenth on Android), at least 128; else 128–8192); clear_cache frees what's cached now. "
          "preview_quality auto|full|half|quarter|eighth. read_ahead_ms (0–5000) is how much each "
          "clip decodes ahead during playback. reset:true first puts the Performance page back to its "
          "defaults (not preview_quality or decode_mode). Out-of-range values are refused, and "
          "nothing changes. Not undoable. Returns get_performance's reply plus previous:{key: old "
          "value} for each key that changed.",
          objectSchema({{QStringLiteral("frame_cache_mib"), integerProp(QStringLiteral("Decoded frame cache cap in MiB; 0 = automatic, else 128–8192"))},
                        {QStringLiteral("preview_quality"),
                         enumProp(QStringLiteral("Preview resolution"),
                                  {QStringLiteral("auto"), QStringLiteral("full"), QStringLiteral("half"),
                                   QStringLiteral("quarter"), QStringLiteral("eighth")})},
                        {QStringLiteral("decode_mode"), stringProp(QStringLiteral("auto, software, or a hw: id from get_performance's decode_modes"))},
                        {QStringLiteral("read_ahead_ms"), integerProp(QStringLiteral("Decode-ahead per clip during playback, 0–5000"))},
                        {QStringLiteral("continuous_read_ahead"), boolProp(QStringLiteral("Keep decoding until the read-ahead window is full; off decodes one frame ahead per frame shown"))},
                        {QStringLiteral("stale_frame_lag_ms"), integerProp(QStringLiteral("Drop preview frames this late, 0–1000 (0 never)"))},
                        {QStringLiteral("target_pool_max"), integerProp(QStringLiteral("Render targets kept, 4–64"))},
                        {QStringLiteral("target_pool_mib"), integerProp(QStringLiteral("Render target memory cap, 0–4096 (0 none)"))},
                        {QStringLiteral("upload_cache_max"), integerProp(QStringLiteral("GPU uploads kept, 8–96"))},
                        {QStringLiteral("upload_cache_mib"), integerProp(QStringLiteral("GPU upload memory cap, 0–4096 (0 none)"))},
                        {QStringLiteral("reader_history_mib"), integerProp(QStringLiteral("Decoded history per reader, 0–1024 (0 = frame count only)"))},
                        {QStringLiteral("prefer_hardware_export"), boolProp(QStringLiteral("Export with the GPU encoder when there is one"))},
                        {QStringLiteral("reset"), boolProp(QStringLiteral("Put the Performance page back to its defaults first"))}}),
          false, false, true },
        { "memory_stats", "project", "Where Drift's memory goes",
          "Returns {process:{rss_bytes, peak_rss_bytes} (-1 where the platform does not say), "
          "frame_cache:{bytes, frames, gpu_frames, budget_bytes, setting_mib} (decoded frames the "
          "readers cache; GPU surfaces are counted in frames, not bytes; setting_mib 0 = automatic, "
          "an eighth of RAM), decoders:{readers (files open for decoding, each with its own decoders), "
          "video_workers, audio_workers (decode threads; one can run several readers)}, "
          "undo_history:{steps, undoable} "
          "(each step holds full project snapshots)}.",
          objectSchema({}), true, false, true },
        { "clear_cache", "project", "Free decoded frames and decoders",
          "Close every decoder not in the middle of a read, and the frames it cached; the next frame "
          "reopens what it needs (a brief stutter). The project and undo history are untouched. "
          "Returns {before, after}, each {frame_cache, decoders} as in memory_stats. Not undoable.",
          objectSchema({}), false, false, true },
        { "save_project", "project", "Save the project file",
          "Save the open project. With path omitted, saves to the current project path (inspect.path); "
          "fails bad_args when the project has never been saved. With path given, writes a .drift "
          "bundle there, creating parent folders as needed. saveAs:true duplicates instead: the copy "
          "at path gets its own id and takes its title from the file name, the session continues in "
          "it, and the file it was opened from is left untouched — path is required and must differ "
          "from inspect.path. Waits for the write: a failed one returns save_failed with the reason. "
          "When the undo history is too large to save with the project, the project is saved "
          "without it and the result has history_dropped:true.",
          objectSchema({{QStringLiteral("path"),
                         stringProp(QStringLiteral("Absolute .drift path; omit to save to the current path"))},
                        {QStringLiteral("saveAs"),
                         boolProp(QStringLiteral("Save a duplicate at path and keep editing it"))}}) },
        { "list_export_options", "project", "See codecs, scales, and fps choices",
          "Returns {scales:[{id,w,h}], fps:[{id}], video:[{id,label}], audio:[{id,label}], gif, folder} "
          "— only codecs available on this machine are listed. Does not list rate or preset values; "
          "those live in the export_video schema.",
          objectSchema({}), true, false, true },
        { "export_video", "project", "Render the timeline to a file",
          "Start an async encode and return immediately with {started, path, busy}. Poll "
          "inspect().export.{active,progress} or export_status until active is false. Fails export_busy "
          "when an encode is already running — cancel_export first. The output path is normalised: a "
          "directory gets <project name>.<ext> appended and a suffix-less path gets the container "
          "extension added, so use the path echoed in the reply, not the one you sent. "
          "Range bakes (list_bakes) are reused where fresh; a stale one is rendered live unless bakes:\"all\". "
          "The reply adds bakes (the mode) and bakes_reused:{n, stale, stale_skipped} (bakes read, stale ones "
          "among them, stale ones rendered live); GIF and audio-only exports read no bakes and get no "
          "bakes_reused. bakes is never inherited from an earlier export. Omitted settings "
          "inherit from the last export in this app profile, then defaults — pass every setting you "
          "care about rather than relying on them.",
          objectSchema(mergeProps({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute output path, or a directory to auto-name inside"))}},
                                  exportSettingsProps()),
                       {QStringLiteral("path")}) },
        { "export_status", "project", "Check an in-flight encode",
          "Returns {busy, progress 0..1, message}. Same data as inspect().export.",
          objectSchema({}), true, false, true },
        { "export_chapters", "project", "Export timeline bookmarks as chapters",
          "Export timeline bookmarks as chapters in txt (YouTube timestamps, default), csv, or json. "
          "When path is omitted, returns {format, count, content} directly without writing to disk; "
          "when path is given, writes the file atomically and also returns path (and url when inside "
          "the workspace).",
          objectSchema({{QStringLiteral("format"), propWithDefault(enumProp(QStringLiteral("Output format: txt (YouTube timestamps), csv, or json"),
                                                                            {QStringLiteral("txt"), QStringLiteral("csv"), QStringLiteral("json")}),
                                                                   QStringLiteral("txt"))},
                        {QStringLiteral("path"), stringProp(QStringLiteral("Optional absolute output file path"))}}),
          false, false, true },
        { "queue_chapter_exports", "project", "Queue one render per chapter",
          "Add one render queue job per timeline bookmark chapter into output_dir, named "
          "'<01> - <Title>.<ext>'. Returns {queued, job_ids, output_dir}. Fails unsupported in a "
          "process without a render queue, or queue_failed when the timeline has no bookmarks.",
          objectSchema({{QStringLiteral("output_dir"), stringProp(QStringLiteral("Absolute output directory for per-chapter exports"))},
                        {QStringLiteral("target"), propWithDefault(enumProp(QStringLiteral("Queue target: local (default) or farm"),
                                                                            {QStringLiteral("local"), QStringLiteral("farm")}),
                                                                   QStringLiteral("local"))},
                        {QStringLiteral("hold"), propWithDefault(boolProp(QStringLiteral("Hold queued jobs until started manually")), false)},
                        {QStringLiteral("scale"), stringProp(QStringLiteral("Scale id from list_export_options"))},
                        {QStringLiteral("height"), integerProp(QStringLiteral("Target height in pixels; 0 = project height"))},
                        {QStringLiteral("fps"), QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("number"), QStringLiteral("string")}},
                                                            {QStringLiteral("description"), QStringLiteral("Output fps; 0 = project rate. An fps id from list_export_options is also accepted as a string.")}}},
                        {QStringLiteral("video"), stringProp(QStringLiteral("Video codec id from list_export_options.video (h264, h265, …)"))},
                        {QStringLiteral("audio"), stringProp(QStringLiteral("Audio codec id from list_export_options.audio (aac, opus, …)"))},
                        {QStringLiteral("rate"), enumProp(QStringLiteral("Rate control mode: crf or bitrate"),
                                                          {QStringLiteral("crf"), QStringLiteral("bitrate")})},
                        {QStringLiteral("crf"), integerProp(QStringLiteral("Quality when rate is crf (lower is better)"), 0, 51)},
                        {QStringLiteral("bitrate"), integerProp(QStringLiteral("Video kbps when rate is bitrate"))},
                        {QStringLiteral("preset"), stringProp(QStringLiteral("Encoder speed/quality preset"))},
                        {QStringLiteral("audio_bitrate"), integerProp(QStringLiteral("Audio kbps"))},
                        {QStringLiteral("audio_only"), boolProp(QStringLiteral("Encode audio only"))}},
                       {QStringLiteral("output_dir")}) },
        { "wait_idle", "project", "Wait for background work to finish",
          "Blocks until background work settles or `timeout` seconds pass (default 30, max 600), then "
          "returns {idle, waited, busy?, suspended?}: busy is what was still running, {kind: count} "
          "(jobs: by job kind); suspended lists filmstrips/waveforms paused by playback, which don't "
          "hold the wait. kinds limits the wait; default all: probe, thumbnails, proxy, filmstrips, "
          "waveforms, export, project (save, load, package, collect), subtitles, reverse, scenes, "
          "beats, stabilize, segmentation, denoise, faces, tracking, tts, align, bake, source_lab, "
          "loudness, bin_edit, downloads (add-ons, updates), jobs, and the job kinds transcribe, "
          "diarize, depth, restore, sfx, repair (Media Repair scans and exports). Other calls are served while it waits. Not inside apply.",
          objectSchema({{QStringLiteral("timeout"), numberProp(QStringLiteral("Seconds to wait at most"), 0, 600)},
                        {QStringLiteral("kinds"), arrayProp(stringProp(QStringLiteral("Kind of work")),
                                                            QStringLiteral("Only wait for these"))}}),
          true, false, true },

        { "validate_project", "project", "Check the project is sound",
          "Read-only health check, quick enough to run after every round. Returns {problems:[{kind, "
          "message, clip?, asset?, track?, sequence?}], n, counts?:{kind: n}, truncated?, "
          "open_sequence?}; rows without sequence are on the main timeline. Kinds: missing_media "
          "(file gone; clips: how many use the asset), missing_asset (a clip's asset isn't in the project), "
          "asset_mismatch (a clip plays another file than its asset), range_past_media (out point "
          "past the end of its media), overlap (overlap off; crossfades don't count), "
          "orphaned_effect (pinned to a clip that's gone), empty_lane, broken_link (A/V link with "
          "one side missing), dangling_transition. overlap and broken_link are advisory. Covers "
          "every composite's timeline too (sequence). Fixing is up to you.",
          objectSchema({{QStringLiteral("limit"), integerProp(QStringLiteral("Rows at most (default 200)"), 1, 1000)}}),
          true, false, true },

        { "project_lint", "project", "Check a project folder's files",
          "Lint a project folder (<name>.driftproj): types, unknown keys, duplicate and unknown ids, "
          "clips overlapping on a track, keyframes outside their clip, unknown effects and parameters, "
          "orphan sidecars, missing media and script errors. Returns {problems:[{file, line, column, "
          "severity: error|warning|info, message}], errors, warnings, text} with text as "
          "file:line:col: severity: message lines. folder defaults to the open project folder. Run it after "
          "every edit to the files; project_folder_guide has the format.",
          objectSchema({{QStringLiteral("folder"), stringProp(QStringLiteral("Project folder; default: the open one"))},
                        {QStringLiteral("info"), boolProp(QStringLiteral("Also list info rows (parameters left at their default)"))}}),
          true, false, true },
        { "project_folder_guide", "project", "How project folders work",
          "Read before editing a project folder with your file tools. Returns {guide} - the full text of "
          "docs/project-folder.md: the folder layout, units (microseconds), ids, a hand-written clip, what "
          "the editor does when a file changes, lint, Lua scripts and templates.",
          objectSchema({}), true, false, true },
        { "template_render", "project", "Render a template once per data row",
          "Render a template folder (one with template.json) in a headless Drift process, one output per "
          "data row, without touching the open project. data is a CSV or JSON file of rows (default: the "
          "template's own); row (1-based) or all picks the rows; output is a file pattern with {row} and "
          "{param}. Returns {outputs:[paths], log, pid} at once, or with wait:true the exit code and the "
          "tail of the log when it is done. target queue or farm adds one job per row to the editor's render "
          "queue (farm: run by the render farm) and returns {jobs:[{row,id,output}], failures}.",
          objectSchema({{QStringLiteral("folder"), stringProp(QStringLiteral("Template folder"))},
                        {QStringLiteral("data"), stringProp(QStringLiteral("Data file (CSV or JSON array); default: the template's"))},
                        {QStringLiteral("row"), integerProp(QStringLiteral("One row, counting from 1"), 1, 1000000)},
                        {QStringLiteral("all"), boolProp(QStringLiteral("Every row"))},
                        {QStringLiteral("output"), stringProp(QStringLiteral("Output pattern, e.g. /renders/{row}.mp4"))},
                        {QStringLiteral("wait"), boolProp(QStringLiteral("Block until the render ends (default false)"))},
                        {QStringLiteral("target"), enumProp(QStringLiteral("now (default), queue or farm"), {QStringLiteral("now"), QStringLiteral("queue"), QStringLiteral("farm")})}},
                       {QStringLiteral("folder")}) },

        { "list_animated_properties", "keyframes", "See what already has keys",
          "Returns {props:[…]} — only the properties that already carry keyframes on this clip. Empty "
          "on a fresh clip. Property spellings live in the `prop` schema of the other keyframes ops "
          "(positionX, positionY, scaleX, scaleY, rotation, opacity, volume, fx.<i>.<key>, afx.<i>.<key>, mask.<key>, text.<key>, shape.<key>, vector.svg.<key>, model3d.<key>, pdf.<key>, proc.<key>), not here.",
          objectSchema(clipRefProps()), true, false, true },
        { "list_keyframes", "keyframes", "Read keys for one property",
          "Returns {prop, enabled, keys:[{seconds, value, inDx, inDy, outDx, outDy, corner, hold, "
          "easing, custom}]}. Times are timeline seconds. enabled is false when the property was muted "
          "via set_property_keyframes_enabled.",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()}},
                                  clipRefProps()),
                       {QStringLiteral("prop")}),
          true, false, true },
        { "set_keyframe", "keyframes", "Add or update a key",
          "Add a keyframe, or overwrite the value of an existing one at that time. Creates the "
          "animation if the property had no keys yet. A prop the clip does not have (a text.* key "
          "on a video clip, a misspelt layer id) fails bad_args.",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds"))},
                                   {QStringLiteral("value"), numberProp(QStringLiteral("Property value, in the property's own units (pixels, degrees, 0..1)"))}},
                                  clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("at"), QStringLiteral("value")}) },
        { "set_keyframes", "keyframes", "Write many keys at once (bulk path, smooth)",
          "Write many keys on one or more properties in ONE call and one undo step; use it instead of a "
          "set_keyframe per key for camera paths and other dense animation. `keys` maps each prop to an "
          "array of [seconds, value] pairs ({at, value} objects work too); times are timeline seconds, "
          "clamped to the clip like set_keyframe. A key at an existing time overwrites its value. "
          "`replace:true` first clears each listed prop's existing keys. `interpolation` is applied to "
          "every key of each listed prop afterwards: linear, hold, ease, or smooth (Catmull-Rom auto "
          "tangents from neighbouring keys, written as bezier handles, so velocity is continuous "
          "across keys; dense linear keys look jerky, ease stops at every key). Omit it to leave the "
          "tangents alone. Props are validated like set_keyframe; one bad prop fails bad_args and "
          "nothing is written. Never writes the other axis of positionX/positionY. Returns {written:{prop:count}}.",
          objectSchema(mergeProps(
              {{QStringLiteral("keys"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                    {QStringLiteral("description"), QStringLiteral("{prop: [[seconds, value], ...]} e.g. {\"positionX\": [[0, 100], [2, 400]], \"z\": [[0, -800], [2, -500]]}")}}},
               {QStringLiteral("replace"), boolProp(QStringLiteral("Clear each listed prop's existing keys first (default false)"))},
               {QStringLiteral("interpolation"), enumProp(QStringLiteral("Applied to every key of each listed prop after writing"),
                                                          {QStringLiteral("linear"), QStringLiteral("hold"),
                                                           QStringLiteral("ease"), QStringLiteral("smooth")})}},
              clipRefProps()),
                       {QStringLiteral("keys")}) },
        { "remove_keyframe", "keyframes", "Delete a key",
          "Remove the keyframe NEAREST to `at` — there is no distance limit, so a time that misses "
          "every key still deletes the closest one. Confirm the exact key time with list_keyframes "
          "first. A prop with no keys fails not_found (so do the other per-key ops).",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds of the key to delete"))}},
                                  clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("at")}),
          false, true },
        { "set_keyframe_interpolation", "keyframes", "Set linear/hold/ease/smooth on a key",
          "Set the easing preset on the key nearest `at`; the playhead does not move. Mode smooth writes "
          "Catmull-Rom auto tangents from the neighbouring keys onto that key (velocity continuous "
          "through it; for a whole property use set_keyframe_easing smooth+all, or set_keyframes). For "
          "custom beziers, elastic or bounce curves, or saved presets, use set_keyframe_easing.",
          objectSchema(mergeProps(
              {{QStringLiteral("prop"), animPropProp()},
               {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds of the key"))},
               {QStringLiteral("mode"), enumProp(QStringLiteral("Interpolation"),
                                                {QStringLiteral("linear"), QStringLiteral("hold"),
                                                 QStringLiteral("ease"), QStringLiteral("smooth")})}},
              clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("at"), QStringLiteral("mode")}) },
        { "list_easing_presets", "keyframes", "See the easing presets",
          "List built-in and saved easing presets for keyframe segments.",
          objectSchema({}), true, false, true },
        { "set_keyframe_easing", "keyframes", "Ease a segment with a preset or custom curve",
          "Shape the segment that leaves the key at `at` (on the last key, the segment that arrives "
          "there). Give exactly one of `preset` (an id from list_easing_presets; linear and hold are "
          "presets too), `bezier` [x1, y1, x2, y2] with x in 0..1, or `fn` (elastic or bounce, with "
          "optional amplitude and period). Or `smooth:true` instead of those: Catmull-Rom auto "
          "tangents from the neighbouring keys (slope = chord between neighbours, handles a third of "
          "each segment), so velocity is continuous across keys; it shapes the key at `at`, and with "
          "`all:true` every key of the property. `all:true` applies the curve to every segment of the "
          "property and `at` is then not needed. Does NOT move the playhead.",
          objectSchema(mergeProps(
              {{QStringLiteral("prop"), animPropProp()},
               {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds of the key whose outgoing segment is shaped"))},
               {QStringLiteral("preset"), stringProp(QStringLiteral("Easing preset id from list_easing_presets, e.g. cubicOut"))},
               {QStringLiteral("bezier"), arrayProp({{QStringLiteral("type"), QStringLiteral("number")}},
                                                    QStringLiteral("Four numbers x1, y1, x2, y2; x in 0..1, y may overshoot"))},
               {QStringLiteral("fn"), enumProp(QStringLiteral("Penner curve"),
                                               {QStringLiteral("elasticIn"), QStringLiteral("elasticOut"),
                                                QStringLiteral("elasticInOut"), QStringLiteral("bounceIn"),
                                                QStringLiteral("bounceOut"), QStringLiteral("bounceInOut")})},
               {QStringLiteral("amplitude"), numberProp(QStringLiteral("Elastic amplitude (defaults to 1)"))},
               {QStringLiteral("period"), numberProp(QStringLiteral("Elastic period, above 0 (defaults to 0.3)"))},
               {QStringLiteral("smooth"), boolProp(QStringLiteral("Auto Catmull-Rom tangents instead of preset/bezier/fn (use with all:true for the whole property)"))},
               {QStringLiteral("all"), boolProp(QStringLiteral("Apply to every segment of the property; at is ignored"))}},
              clipRefProps()),
                       {QStringLiteral("prop")}) },
        { "set_keyframe_tangents", "keyframes", "Shape bezier handles",
          "Set tangent handles on the key at `at`, relative to it. Omitted handle fields are sent as 0, "
          "not left alone — pass all four to avoid flattening the ones you skip. Writes only this "
          "property: the editor's X/Y link (which copies x's handles onto y) is OFF over MCP unless "
          "you pass linked:true.",
          objectSchema(mergeProps(
              {{QStringLiteral("prop"), animPropProp()},
               {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds"))},
               {QStringLiteral("inDx"), numberProp(QStringLiteral("Incoming handle dx in seconds (defaults to 0)"))},
               {QStringLiteral("inDy"), numberProp(QStringLiteral("Incoming handle dy in property units (defaults to 0)"))},
               {QStringLiteral("outDx"), numberProp(QStringLiteral("Outgoing handle dx in seconds (defaults to 0)"))},
               {QStringLiteral("outDy"), numberProp(QStringLiteral("Outgoing handle dy in property units (defaults to 0)"))},
               {QStringLiteral("corner"), boolProp(QStringLiteral("Break tangent collinearity"))},
               {QStringLiteral("linked"), boolProp(QStringLiteral("positionX/positionY only: also copy the shape onto the other axis, scaled by segment delta, like the editor's link toggle (default false)"))}},
              clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("at")}) },
        { "set_keyframe_hold", "keyframes", "Step-hold a key",
          "When hold is true the property steps: it keeps this key's value until the next key instead "
          "of interpolating.",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()},
                                   {QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds"))},
                                   {QStringLiteral("hold"), boolProp(QStringLiteral("Hold until next key"))}},
                                  clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("at"), QStringLiteral("hold")}) },
        { "set_property_keyframes_enabled", "keyframes", "Mute animation without deleting keys",
          "When false the keys are kept but the property holds its first key's value. Use this before "
          "set_transform when you want a constant value on an already-animated property.",
          objectSchema(mergeProps({{QStringLiteral("prop"), animPropProp()},
                                   {QStringLiteral("enabled"), boolProp(QStringLiteral("Keyframes drive the property"))}},
                                  clipRefProps()),
                       {QStringLiteral("prop"), QStringLiteral("enabled")}) },

        { "list_speed_curve", "speed", "Read a clip's speed ramp",
          "Returns {hasCurve, points:[{pos,speed,…}], retimedDuration}. Despite being a read, this "
          "opens and closes a transient curve session and will CLOSE any speed-curve session already "
          "open. Video, audio and composite clips carry curves. Fails bad_args on clips that cannot "
          "(no continuous source: text, shape, still image).",
          objectSchema(clipRefProps()), false, false, true },
        { "set_speed_curve", "speed", "Apply a custom speed ramp",
          "Replace the clip with a retimed copy carrying the curve. Needs at least two points. Returns "
          "{id, track, index, retimedDuration} with a NEW id — the old clip UUID is dead. An ops array "
          "cannot reference an id produced earlier in the same batch, so END THE BATCH after this op "
          "and use the returned id in the next apply. Works on video, audio and composite clips "
          "(composite ramps are MCP-only; the Custom speed window does not open on them). Fails "
          "bad_args on clips that cannot carry a curve.",
          objectSchema(mergeProps(
              {{QStringLiteral("points"),
                arrayProp(speedPointSchema(), QStringLiteral("Speed curve control points, at least two, ordered by pos"))}},
              clipRefProps()),
                       {QStringLiteral("points")}) },
        { "clear_speed_curve", "speed", "Remove a speed ramp",
          "Clear the curve and restore the scalar-speed timeline duration.",
          objectSchema(clipRefProps()), false, true },

        { "get_ui_preferences", "ui", "Read editor UI settings",
          "Returns {theme:{overridden, dark}, autoKey, mediaGrid, reopenLastProject, proxySuggestion, "
          "useProxies, proxySize, proxyLocation, proxyFolder, agentNotifications}. autoKey matters "
          "for set_transform: when true, transform writes become keyframes at the playhead (or its `at`), which must be inside the clip.",
          objectSchema({}), true, false, true },
        { "set_theme", "ui", "Set dark or light theme",
          "Set an explicit dark-mode preference. This overrides the OS theme; clear it with "
          "set_ui_preferences({followSystem:true}). Not undoable.",
          objectSchema({{QStringLiteral("dark"), boolProp(QStringLiteral("true = dark, false = light"))}},
                       {QStringLiteral("dark")}) },
        { "list_themes", "ui", "List installed UI themes",
          "Returns {themes:[{id, name, variant, builtIn, hasVariants, hasOverrides}], selection, current, "
          "schemaVersion (theme format this build writes), themesFolder, warning?}. selection is system, dark, light, graphite, frost or a user theme id; "
          "current is the theme on screen. To make a theme: export_theme a copy, edit the JSON file "
          "yourself, then import_theme it. There is no tool that edits theme tokens directly.",
          objectSchema({}), true, false, true },
        { "export_theme", "ui", "Write a theme JSON to edit outside Drift",
          "Write theme `theme` (default: the one on screen) to `path` renamed to `name`. mode copy "
          "(default) writes every resolved token (palette, semantic, components, metrics, typography, "
          "motion, window), about 3800 lines — edit any value and drop the rest unchanged. mode "
          "starter writes {name, schemaVersion, extends: theme, variant, palette, metrics, typography, "
          "motion, window}, palette trimmed to ~40 core surface/text/accent/status keys — the small "
          "option when restyling; add more palette, semantic or components keys to override them, "
          "missing keys fall through to the base. window: translucent (bool, needs the user's "
          "translucent-windows setting and a restart), backdrop (none, blur; mica or acrylic on "
          "Windows), backgroundOpacity (0..1); surfaces that should show it need alpha "
          "appBackground, panelBackground and accent. Values: colors #RGB/#RRGGBB/#AARRGGBB (alpha "
          "first), numbers, or "
          "references like \"$palette.primary\". A dual-variant theme exports the side on screen. "
          "Then call import_theme. To fix a theme you already imported, export it with theme and name "
          "both set to its id (mode copy), or re-edit your file, and import_theme with replace:true. "
          "Returns {path, name, from, mode}.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute .json output path"))},
                        {QStringLiteral("name"), stringProp(QStringLiteral("Name of the new theme; becomes its id on import. Not a built-in id (dark, light, graphite, frost) or system"))},
                        {QStringLiteral("theme"), stringProp(QStringLiteral("Theme id from list_themes to start from (default: current)"))},
                        {QStringLiteral("mode"), enumProp(QStringLiteral("copy = all tokens, starter = extends + core palette, metrics, typography, motion, window"),
                                                          {QStringLiteral("copy"), QStringLiteral("starter")})}},
                       {QStringLiteral("path"), QStringLiteral("name")}),
          false, false, true },
        { "import_theme", "ui", "Install a theme file",
          "Validate and install a theme .json, a theme folder (theme.json, optional theme.dark.json / "
          "theme.light.json) or a .zip into the user themes folder. The theme's name is its id. Fails "
          "exists when that name is installed unless replace:true; replace also re-applies it if it "
          "is on screen. select:true switches to it. On bad JSON or wrong value types the error says "
          "where; fix the file and import again. Returns {id, selected?, warning?}. Not undoable.",
          objectSchema({{QStringLiteral("path"), stringProp(QStringLiteral("Absolute path to the .json, folder or .zip"))},
                        {QStringLiteral("replace"), boolProp(QStringLiteral("Overwrite an installed theme with the same name"))},
                        {QStringLiteral("select"), boolProp(QStringLiteral("Switch to the theme after installing"))}},
                       {QStringLiteral("path")}) },
        { "select_theme", "ui", "Switch the UI theme",
          "Put a theme on screen and remember it. theme is system (follow light/dark preference), dark, "
          "light, graphite, frost, or a user theme id from list_themes. Returns {selection, current, warning?}. Not undoable.",
          objectSchema({{QStringLiteral("theme"), stringProp(QStringLiteral("system, dark, light, graphite, frost or a theme id"))}},
                       {QStringLiteral("theme")}),
          false, false, true },
        { "list_shortcuts", "ui", "List action bindings",
          "Returns {actions:[{id, label, shortcut, shortcuts, category, scope}], n} for every editor action. "
          "shortcuts lists every binding (shortcut is the first); scope is global or a panel. Also returns preset "
          "(the active preset id) and presets:[{id, name}].",
          objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Case-insensitive substring over id/label/shortcut"))}}),
          true, false, true },
        { "set_shortcut", "ui", "Rebind a shortcut",
          "Bind keys to an action id from list_shortcuts. keys is one chord or an array of chords and "
          "replaces every binding of the action; an empty string or array clears them. On "
          "a clash (same chord, same scope) the call FAILS with error \"conflict\" and the conflicting action's label in detail; "
          "nothing is rebound. Not undoable.",
          objectSchema({{QStringLiteral("action"), stringProp(QStringLiteral("Action id from list_shortcuts"))},
                        {QStringLiteral("keys"),
                         QJsonObject{{QStringLiteral("type"), QJsonArray{QStringLiteral("string"), QStringLiteral("array")}},
                                     {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                                     {QStringLiteral("description"),
                                      QStringLiteral("Qt key sequence, e.g. Ctrl+S, or an array of them; empty string or array clears")}}}},
                       {QStringLiteral("action"), QStringLiteral("keys")}) },
        { "reset_shortcuts", "ui", "Restore default shortcuts",
          "Drop every custom binding and return to the active preset. With preset (an id from list_shortcuts) "
          "it switches to that preset first; keep_overrides true keeps the custom bindings through the switch. "
          "Not undoable.",
          objectSchema({{QStringLiteral("preset"), stringProp(QStringLiteral("Preset id from list_shortcuts, e.g. premiere"))},
                        {QStringLiteral("keep_overrides"), boolProp(QStringLiteral("Keep custom bindings when switching preset (default false)"))}}),
          false, true }
#include "app/mcp/tools/McpCatalogExtendedOps.inl"
    };
    return k;
}

const QList<Op> &ops()
{
    static const QList<Op> k = [] {
        const auto fromRegistry = [](const RegisteredOp &op) {
            return Op{op.spec.name, op.spec.toolbox, op.spec.when, op.spec.description, op.schema,
                      op.spec.readOnly, op.spec.destructive, op.spec.idempotent};
        };
        QList<Op> all;
        QSet<QString> listed;
        for (const Op &legacy : legacyOps()) {
            const QString name = QString::fromUtf8(legacy.name);
            const RegisteredOp *op = registeredOp(name);
            all.append(op ? fromRegistry(*op) : legacy);
            listed.insert(name);
        }
        for (const RegisteredOp &op : registeredOps())
            if (!listed.contains(QString::fromUtf8(op.spec.name)))
                all.append(fromRegistry(op));
        return all;
    }();
    return k;
}

QJsonObject opTool(const Op &op)
{
    return toolDef(QString::fromUtf8(op.name),
                   QStringLiteral("When: %1. %2").arg(QString::fromUtf8(op.when),
                                                      QString::fromUtf8(op.description)),
                   op.schema,
                   toolAnnotations(op.readOnly, op.destructive, op.idempotent));
}

QJsonArray endpointList()
{
    QJsonArray endpoints;
    endpoints.append(QStringLiteral("/mcp"));
    for (const QString &name : toolboxNames()) {
        if (name != QStringLiteral("mcp"))
            endpoints.append(QStringLiteral("/mcp/") + name);
    }
    return endpoints;
}

// market_download was renamed market_install; the old name still works but is not listed.
QString canonicalOp(const QString &name)
{
    return name == QLatin1String("market_download") ? QStringLiteral("market_install") : name;
}

const QHash<QString, int> &opIndex()
{
    static const QHash<QString, int> k = [] {
        QHash<QString, int> h;
        const QList<Op> &all = ops();
        for (int i = 0; i < all.size(); ++i)
            h.insert(QString::fromUtf8(all.at(i).name), i);
        return h;
    }();
    return k;
}

bool g_headlessOps = false;

// Workspace file ops for an agent that has no filesystem of its own, only MCP: a container's
// files are reachable through nothing else. The editor has native file dialogs and the agent
// beside it has its own file tools, so in a window these stay out of the catalog — an approved
// exception to GUI and MCP parity.
bool headlessOnly(const Op &op)
{
    return qstrcmp(op.name, "list_files") == 0 || qstrcmp(op.name, "import_url") == 0;
}

bool opVisible(const Op &op)
{
    return g_headlessOps || !headlessOnly(op);
}

const Op *findOp(const QString &name)
{
    const int i = opIndex().value(canonicalOp(name), -1);
    if (i < 0 || !opVisible(ops().at(i)))
        return nullptr;
    return &ops().at(i);
}

QString matchKey(const QString &s)
{
    QString k = s.trimmed().toLower();
    k.replace(QLatin1Char('-'), QLatin1Char('_'));
    k.replace(QLatin1Char(' '), QLatin1Char('_'));
    k.replace(QLatin1Char('.'), QLatin1Char('_'));
    return k;
}

int levenshtein(const QString &a, const QString &b)
{
    QList<int> prev(b.size() + 1);
    QList<int> cur(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j)
        prev[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            cur[j] = qMin(qMin(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + cost);
        }
        prev.swap(cur);
    }
    return prev[b.size()];
}

} // namespace

QStringList toolboxNames()
{
    return {QStringLiteral("media"),     QStringLiteral("timeline"), QStringLiteral("canvas"),
            QStringLiteral("playback"),  QStringLiteral("text"),     QStringLiteral("effects"),
            QStringLiteral("project"),   QStringLiteral("keyframes"), QStringLiteral("speed"),
            QStringLiteral("ui"),        QStringLiteral("shapes"),   QStringLiteral("motion"),
            QStringLiteral("model3d"),   QStringLiteral("subtitles"), QStringLiteral("segmentation"), QStringLiteral("ai"),
            QStringLiteral("audio"),     QStringLiteral("scene"),    QStringLiteral("multicam"),
            QStringLiteral("market"),    QStringLiteral("transcript"), QStringLiteral("voice"),
            QStringLiteral("procedural"), QStringLiteral("generators")};
}

QStringList undoExemptOps()
{
    static const QStringList k = {
        QStringLiteral("import_media"),        QStringLiteral("import_media_bytes"),
        QStringLiteral("import_url"),
        QStringLiteral("market_install"),      QStringLiteral("market_download"),
        QStringLiteral("market_cancel_download"), QStringLiteral("market_retry_download"),
        QStringLiteral("market_open"),
        QStringLiteral("seek"),                QStringLiteral("play"),
        QStringLiteral("open_composite"),      QStringLiteral("close_timeline"),
        QStringLiteral("flatten_composite"),
        QStringLiteral("pause"),               QStringLiteral("undo"),
        QStringLiteral("redo"),                QStringLiteral("undo_to"),
        QStringLiteral("take_snapshot"),       QStringLiteral("restore_snapshot"),
        QStringLiteral("clear_history"),       QStringLiteral("set_history_limit"),
        QStringLiteral("set_overlap"),         QStringLiteral("set_ripple"),
        QStringLiteral("set_snap"),            QStringLiteral("set_loop_work_area"),
        QStringLiteral("export_video"),
        QStringLiteral("export_chapters"),     QStringLiteral("queue_chapter_exports"),
        QStringLiteral("save_project"),        QStringLiteral("quit_instance"),
        QStringLiteral("clear_cache"),         QStringLiteral("set_performance"),
        QStringLiteral("create_proxies"),      QStringLiteral("remove_proxies"),
        QStringLiteral("cancel_proxies"),
        // Range bakes: a cache outside the project.
        QStringLiteral("bake_range"), QStringLiteral("rebake"), QStringLiteral("delete_bake"), QStringLiteral("cancel_bake"),
        QStringLiteral("set_theme"),        QStringLiteral("set_preview_view"),
        QStringLiteral("set_shortcut"),        QStringLiteral("reset_shortcuts"),
        QStringLiteral("export_theme"),        QStringLiteral("import_theme"),
        QStringLiteral("select_theme"),
        QStringLiteral("set_beat_layers"),     QStringLiteral("detect_beats"),
        QStringLiteral("list_speed_curve"),    QStringLiteral("list_fade_curve"),
        QStringLiteral("install_addon"),       QStringLiteral("cancel_addon_install"),
        QStringLiteral("install_addons"),     QStringLiteral("save_title_template"),
        QStringLiteral("create_effect"),       QStringLiteral("update_effect"),
        QStringLiteral("delete_effect"),       QStringLiteral("export_effect"),
        QStringLiteral("create_procedural"),   QStringLiteral("update_procedural"),
        QStringLiteral("delete_procedural"),
        QStringLiteral("set_acceleration"),    QStringLiteral("switch_angle"),
        QStringLiteral("end_multicam"),
        // Background work and stored analysis: nothing on the timeline changes.
        QStringLiteral("transcribe"),          QStringLiteral("diarize"),
        QStringLiteral("cancel_job"),          QStringLiteral("tts_generate"),
        QStringLiteral("sfx_generate"),        QStringLiteral("local_tts_status"),
        QStringLiteral("add_voice"),           QStringLiteral("rename_voice"),
        QStringLiteral("remove_voice"),        QStringLiteral("voiceover_from_subtitles"),
        // Media Repair: a session-only file list and files written outside the project.
        QStringLiteral("repair_add_file"),     QStringLiteral("repair_remove_file"),
        QStringLiteral("repair_set_reference"), QStringLiteral("repair_scan"),
        QStringLiteral("repair_export_frames"), QStringLiteral("repair_rebuild"),
        QStringLiteral("repair_trim"),
        // Saved with the project but kept out of undo, as the panel keeps it.
        QStringLiteral("set_teleprompter"),
        // Preset stores live on disk, outside the project and its history.
        QStringLiteral("rename_user_text_preset"),      QStringLiteral("delete_user_text_preset"),
        QStringLiteral("export_user_text_preset"),      QStringLiteral("import_user_text_preset"),
        QStringLiteral("rename_text_animation_preset"), QStringLiteral("delete_text_animation_preset"),
        QStringLiteral("export_text_animation_preset"),
        QStringLiteral("import_effect"),                QStringLiteral("rename_effect_preset"),
        QStringLiteral("delete_effect_preset"),         QStringLiteral("export_effect_preset"),
        QStringLiteral("import_effect_preset"),
    };
    return k;
}

QStringList selectionBasedOps()
{
    static const QStringList k = {
        QStringLiteral("separate_audio"), QStringLiteral("unlink_audio"), QStringLiteral("link_clips"),
        QStringLiteral("merge_clips"),    QStringLiteral("align_clip_left"),
        QStringLiteral("align_clip_right"), QStringLiteral("copy_selection"),
        QStringLiteral("cut_selection"),  QStringLiteral("make_composite"), QStringLiteral("dissolve_composite"),
    };
    return k;
}

QString agentGuideText()
{
    return QStringLiteral(
        "Drift MCP agent guide\n"
        "\n"
        "Workflow:\n"
        "1. Call catalog on POST /mcp (homepage), or search({q}) to find an op by keyword.\n"
        "2. Call toolbox({name}) or toolbox({ops:[…]}) for JSON schemas.\n"
        "3. Call apply({ops:[{tool, args}, …]}) to run one or many mutations in one undo step.\n"
        "4. Call inspect({clips:true, detail:true}) for clip UUIDs, effect stacks, mask/fade/speed, "
        "subtitle cues, face-track/stabilize fields, and job state. inspect always reports "
        "selection:{track,index,clip} (omitted when nothing is selected) and "
        "undo:{can,canRedo,depth,index,hash}. inspect({clips:true,cues:true}) adds subtitleCues without "
        "the rest of detail.\n"
        "5. To see the footage: activity() finds where things happen, frames() renders a contact\n"
        "   sheet of distinct moments, capture() gives one full-size still.\n"
        "\n"
        "Pinned endpoints (/mcp/media, /mcp/timeline, …) list toolbox ops directly. "
        "catalog, toolbox, search, and apply are only on /mcp; inspect, capture, frames, and activity work on both. "
        "Toolbox ops may also be called by name directly on /mcp instead of through apply, but only "
        "apply gives you one undo step for a batch.\n"
        "\n"
        "Batches: a big batch in one apply call is fine (and is one undo step); do not split it up to be\n"
        "careful. For animation paths use set_keyframes (many keys, many props, one op; interpolation\n"
        "\"smooth\" gives continuous velocity) rather than one set_keyframe per key.\n"
        "\n"        "Conventions:\n"
        "- Times are seconds. Track index 0 is the top lane.\n"
        "- Identify clips by UUID from inspect({clips:true}); track+index are positional and shift as\n"
        "  tracks and clips move. Clip-ref ops need one or the other — they never fall back to the\n"
        "  selection.\n"
        "- Clip overlap is off by default (place/move snap to the next gap; the reply reports\n"
        "  requested vs placed).\n"
        "- An op that changes the timeline adds geometry:[{id,track,start,dur,in,out}], the final\n"
        "  place of every clip it moved, trimmed or created (ripple followers and split pieces too),\n"
        "  and removed_clips:[ids], so no inspect is needed after it. A batch lists them once, on the\n"
        "  apply reply. Over 100 rows: geometry_truncated, geometry_total.\n"
        "- Every op returns {ok:true, …} or {ok:false, error:<code>, detail:<text>}. Codes: bad_args,\n"
        "  not_found, type_mismatch (also: wrong clip kind for the op), unknown_op, unknown_toolbox,\n"
        "  wrong_endpoint, wrong_toolbox, apply_failed, dry_run_failed, import_failed, import_timeout, export_busy,\n"
        "  export_failed, export_timeout, capture_failed, conflict, unsupported (no vector renderer\n"
        "  in this build), market_unavailable, market_error, rate_limited, app_too_old, quota_exceeded,\n"
        "  install_timeout, download_failed,\n"
        "  exists, in_use, not_user_effect, bad_manifest, shader_compile_failed, io_error.\n"
        "- apply is not atomic: on failure the ops before it stay applied; done lists only those.\n"
        "  apply({ops, atomic:true}) puts the project back instead (rolled_back:true); it refuses ops\n"
        "  that reach outside the project. apply({ops, dry_run:true}) runs nothing and lists problems.\n"
        "- Toolbox op args are validated against the schema: bad_args (missing/enum/range),\n"
        "  type_mismatch; unknown keys come back as ignored:[…]. The homepage tools (catalog,\n"
        "  toolbox, search, inspect, apply, capture, frames, activity) are checked too and reject\n"
        "  their own unknown keys with bad_args.\n"
        "  Numbers are rounded to 3 dp except fps/pos.\n"
        "\n"
        "Selection-based ops take no clip argument and act on the current selection — call\n"
        "select_clip or select_clips first: separate_audio, unlink_audio, link_clips, merge_clips,\n"
        "align_clip_left, align_clip_right, copy_selection, cut_selection.\n"
        "merge_clips joins two abutting cuts of the same media, or any 2+ subtitle clips on one\n"
        "track (gaps allowed); merge_clips({track}) merges every subtitle clip on that track.\n"
        "freeze_frame and paste_at_playhead are playhead-based, not selection-based — seek first.\n"
        "\n"
        "History is linear, like git without branches. list_history returns every version (index 0 =\n"
        "Origin) with a SHA-256 hash of that version's compact project JSON. undo_to({hash}) or\n"
        "undo_to({index}) jumps; the next edit discards redo. take_snapshot writes <hash>.json whose\n"
        "bytes hash to the same value; restore_snapshot loads a disk copy only if it has fallen off\n"
        "the stack (and resets Origin).\n"
        "\n"
        "Timelines: the main one plus one per composite (list_composites). new_timeline({name}) starts\n"
        "an empty one and opens it; every op, inspect included, then edits it until\n"
        "open_composite({main:true}) or close_timeline({sequence}). export_video renders the main one\n"
        "unless given {sequence}, whichever is open.\n"
        "\n"
        "wait_idle({timeout, kinds?}) waits for all background work (probes, thumbnails, proxies,\n"
        "filmstrips, waveforms and every job below) and returns {idle, waited, busy?, suspended?}.\n"
        "Call it directly, not inside apply.\n"
        "Async jobs return {started:true} immediately. Poll these fields, all of which need\n"
        "inspect({detail:true}) except export:\n"
        "- export_video      -> export.{active,progress}      (or export_status)\n"
        "- package_project   -> jobs.package.{active,progress}\n"
        "- generate_subtitles-> jobs.subtitleGen.{active,progress,status}\n"
        "- detect_scenes     -> jobs.sceneDetect.{active,progress,status}\n"
        "- set_clip_reverse  -> jobs.reverseRender.{active,progress,status}\n"
        "- create_proxies    -> proxy_status (queue and per-asset state; not under jobs)\n"
        "- bake_range, rebake -> list_bakes (busy, queued; progress on the baking row) or wait_idle({kinds:[\"bake\"]})\n"
        "- market_install    -> jobs.downloads.{active,byKind} (every download, addons and updates included),\n"
        "  or market_downloads for per-job status\n"
        "- transcribe, diarize, tts_generate, sfx_generate, add_voice, voiceover_from_subtitles return {job_id}: poll get_job({id});\n"
        "  inspect({detail:true}).jobs.list shows recent ones, finished included.\n"
        "jobs.* keys exist only while a job runs. Segmentation, denoise, and face detection report\n"
        "through the app's status only; re-read inspect({clips:true,detail:true}) and compare.\n"
        "\n"
        "Editing speech (transcript toolbox):\n"
        "1. transcribe({clip}) once per source; it survives every edit and undo.\n"
        "2. get_transcript({asset}) for a whole take in source seconds (compact lines), or\n"
        "   ({clip}) for what that clip plays on the timeline; view:\"words\" gives word indices.\n"
        "3. Cut with cut_words (fillers, retakes, slips), keep_ranges (one clip's EDL) or\n"
        "   assemble (best takes across sources). Cuts land between words with a de-click.\n"
        "4. Check each cut with get_waveform({image:true}) — it draws the words — and frames.\n"
        "\n"
        "Voice-overs the user records: set_teleprompter({script}) puts your script in the Teleprompter\n"
        "panel (saved with the project, not undoable). get_teleprompter first: replacing the user's own\n"
        "script needs replace:true, so ask before you do.\n"
        "\n"
        "Working to the music (audio toolbox):\n"
        "1. detect_beats({start, duration}) blocks and returns bpm plus exact beat and onset times.\n"
        "2. set_beat_layers({grid:true}) turns those beats into snap targets, so place_clip,\n"
        "   move_clip and move_to_track magnet to the nearest beat within 150 ms from then on.\n"
        "3. split_on_beats and snap_clips_to_beats cut and quantise against the same grid;\n"
        "   bookmark_beats writes it into the project as markers that survive re-analysis.\n"
        "4. add_beat_markers({clip, every}) marks one music clip's beats without detect_beats;\n"
        "   auto_cut_to_beat({music, clips, beats_per_cut}) lays picture clips out so cuts land on beats.\n"
        "The analysis is transient: any edit that changes the mix drops it, and\n"
        "inspect({detail:true}).beats.stale says whether what you have still describes the audio.\n"
        "\n"
        "Listening to the mix (audio toolbox):\n"
        "1. audio_sheet({start, duration}) draws frames, hits, spectrogram, waveform, loudness and sync on one image.\n"
        "2. audio_measure gives LUFS, LRA, true peak, clipping and gaps; audio_events lists the hits and swells.\n"
        "3. audio_sync checks whether a sound lands on each cut and says by how many ms it misses; read its chance\n"
        "   figures before trusting a hit rate on dense music.\n"
        "4. With the audio.clap / audio.ast addons: audio_tag names the sections and the hits (z >= 2.5 is\n"
        "   believable, music mixes are guesses), audio_find locates a sound from the fixed vocabulary (an\n"
        "   unknown term lists the closest), audio_rank orders bin assets by it, audio_presence marks speech and\n"
        "   music. audio_sheet draws their sections and sound names when the addons are there.\n"
        "\n"
        "Custom effects (effects toolbox):\n"
        "1. effect_authoring_guide({kind}) for the manifest grammar, parameter types and time effects\n"
        "   (history, previousOutput: trails, echoes, temporal smoothing).\n"
        "2. get_effect_source on a bundled effect to fork it, or write one from scratch.\n"
        "3. create_effect({kind, slug, manifest, files}) — shaders are compiled first; fix and retry\n"
        "   on shader_compile_failed. The id (user.<slug>) lands in My Effects and works with\n"
        "   add_effect / add_transition / add_audio_effect straight away.\n"
        "4. update_effect to iterate, delete_effect to drop it, export_effect for a .driftfx.\n"
        "\n"
        "Procedural 3D (procedural toolbox):\n"
        "1. procedural_authoring_guide for the Lua API, the manifest and the shader contract.\n"
        "   Leave the script in world mode and move the view with add_camera + set_keyframes\n"
        "   (interpolation \"smooth\"); scene:camera is only for self-contained shots.\n"
        "2. create_procedural({slug, manifest, files:{\"main.lua\", \"<n>.vert\", \"<n>.frag\"}}) - the Lua is run and\n"
        "   the shaders compiled first; fix and retry on lua_error / shader_compile_failed.\n"
        "3. evaluate_procedural({id, t}) for counts, bounds, lights and print output; update_procedural to iterate\n"
        "   (edits:[{file, old, new}] patches a file without resending it).\n"
        "4. add_procedural({id}) places it; set_keyframe on proc.<key> animates a manifest param.\n"
        "\n"
        "Understanding the footage (scene toolbox):\n"
        "0. activity → frames → capture shows you the pictures before any scan: activity for\n"
        "   where content changes, frames for a labelled contact sheet, capture for one moment.\n"
        "1. detect_scenes({clip, with_objects:true}) starts a scan; poll\n"
        "   inspect({detail:true}).sceneDetect until active is false. A clip already scanned at\n"
        "   the same settings comes back {cached:true} straight away.\n"
        "2. describe_clip gives the one-call impression — shot count, pacing, what is in it.\n"
        "   list_scenes gives every shot, with timeline_start/timeline_end already mapped through\n"
        "   trim, speed and reverse so you can act on them directly.\n"
        "3. find_scenes({label}) searches EVERY scanned clip on the timeline, which is how you\n"
        "   gather material rather than inspect one clip at a time.\n"
        "4. split_on_scenes cuts a clip at its boundaries; bookmark_scenes marks them instead.\n"
        "Unlike beats this analysis is NOT transient: it describes the source file and is cached\n"
        "against that file's timestamp, so it survives edits, undo and reload. with_objects needs\n"
        "the object-model addon — ai_capabilities reports what is installed; list_addons /\n"
        "install_addon can install a missing model from the addon store.\n"
        "\n"
        "Finding media: import_media takes absolute paths only. Drift will not list folders. When\n"
        "the user gives a partial name, glob or search the host with YOUR own tools (find, ls,\n"
        "whatever the client exposes), then pass those absolute paths to import_media and confirm\n"
        "missing:[] is empty. Stock footage, Drift assets (3D models, Lottie, face props), sound effects and\n"
        "community add-ons (effects, looks, themes, templates) come from the market toolbox: market_status\n"
        "lists the sources, market_search finds items, market_preview shows one, and market_install({wait,\n"
        "place}) installs it and can drop it on the timeline in one call. market_downloads lists every\n"
        "transfer including add-on and update downloads.\n"
        "\n"
        "Titles and captions (text toolbox):\n"
        "1. list_text_presets, then add_text({text, preset}) or apply_text_preset on an existing\n"
        "   clip — a pack sets font, shading layers AND in/out/loop animation in one go.\n"
        "2. Refine: set_text({style}) for font/size/align/box/accent; apply_text_look for a one-click\n"
        "   look (neon, gradient, chrome…); add/set/remove/move/duplicate_text_layer to edit the\n"
        "   shading stack (fill/stroke/shadow/glow/extrude, each solid/gradient/texture/effect —\n"
        "   list_gradient_presets and list_text_effects give the ready-made paints).\n"
        "   For a finished multi-element look use list_title_templates, then insert_title_template.\n"
        "   set_text({style:{scroll:\"rollUp\"}}) rolls a text clip like credits over its duration.\n"
        "3. Motion: list_text_animations, then set_text_animation({which:in|out|loop, preset, …}).\n"
        "4. Keyframe text.<key> and text.layer.<id>.<field> with set_keyframe; capture to check.\n"
        "\n"
        "Shapes (shapes + canvas toolboxes):\n"
        "list_shapes → add_shape({shape}) → set_shape_style({style:{kind, layers|layer, cornerRadius,\n"
        "points, …}}); the same *_shape_layer ops as text edit its stack; keyframe shape.<key> and\n"
        "shape.layer.<id>.<field>. A fresh shape has layers \"fill\" and \"stroke\".\n"
        "Custom outlines: set_shape_style({style:{path:\"M 0 1 L 0.5 0 L 1 1 Z\"}}) draws any SVG path in the\n"
        "shape's 0..1 box (open sub-paths are lines; give them a stroke), and {kind:\"path\"} alone turns a\n"
        "preset into an editable path. Saved \"My shapes\" appear in list_shapes as user:<name> ids.\n"
        "\n"
        "Masks (canvas toolbox): set_mask replaces a clip's whole mask (lockAspect is kept when left out).\n"
        "use_as_mask({clips}) turns titles, shapes or footage into a live mask over the video track\n"
        "below, in one step: it returns {sequence, asset, mask_clip}, and open_composite({sequence}) edits what\n"
        "the mask shows. convert_clip_to_mask({clip}) turns one video or image clip into a luma matte.\n"
        "\n"
        "Long sessions and scripted rounds:\n"
        "- Every undo step holds full project snapshots, so a long round of batches fills memory and,\n"
        "  when history is saved with the project (set_history_limit({persist:true}); the default is the\n"
        "  session only), the saved file. Run batches that don't need their\n"
        "  own step as apply({ops, history:false}): it joins the newest step, whose hash changes, and\n"
        "  with no step to join it can't be undone. Cap history with set_history_limit({steps}) or free\n"
        "  it with clear_history({keep_last}) between rounds; history_stats and memory_stats show the cost.\n"
        "- With a step limit set, each new step can renumber list_history: keep hashes, not indices.\n"
        "- Decoded frames: clear_cache frees them; the frame cache cap is in Settings › Performance.\n"
        "- A stale bake still plays in the preview. export_video renders it live (bakes:\"fresh\", the default);\n"
        "  rebake({stale:true}) first if you want the speed. capture and frames always render live.\n"
        "- Replaced media stays in the bin. list_assets({usage:true}) counts each asset's clips;\n"
        "  remove_unused_assets({dry_run:true}) lists the unused ones; without dry_run it removes them\n"
        "  in one undo step.\n"
        "- delete_clip leaves the clip's effects (adjustments pinned to it) on the timeline, still\n"
        "  applying to whatever is under them; pass with_effects:true to delete them with it.\n"
        "\n"
        "Toolboxes: media, timeline, canvas, playback, text, effects, project, keyframes, speed, ui, "
        "shapes, motion, model3d, subtitles, segmentation, ai, audio, scene, multicam, market, procedural.\n");
}

QJsonObject catalogPayload(const QJsonObject &args)
{
    struct Box {
        const char *name;
        const char *when;
    };
    static const Box boxes[] = {
        {"media", "Import (absolute paths only — resolve fuzzy names with your own filesystem tools), "
                   "read the media bin before placing clips, fix a sideways asset."},
        {"timeline", "Tracks, place/move/trim/split/delete clips, ripple/gap, overlap, selection, undo, timelines."},
        {"canvas", "Transform, flip, blend, mask, fade, constant speed, reverse, animation, stabilisation, orientation, shape styling (layers, geometry)."},
        {"playback", "Seek, play, pause, In/Out work area, range bakes for smooth playback."},
        {"text", "Title/caption clips: style packs, shading layers, looks, gradients/effects, in/out/loop animation presets, fonts."},
        {"effects", "Video/audio effects and transitions."},
        {"project", "Canvas size, background, metadata, save, and export."},
        {"keyframes", "Animate clip and effect properties over time."},
        {"speed", "Speed ramps (retimed clips) and reading custom fade curves."},
        {"ui", "Editor theme and keyboard shortcuts."},
        {"shapes", "Builtin shapes, stickers, emoji."},
        {"motion", "Lottie animations and SVG drawings as vector clips: add, inspect, re-theme through slots."},
        {"model3d", "3D models (.glb) and Gaussian splats (.sog, .ply, .zip, meta.json) as model clips: add, inspect, pick the animation, pose and light them."},
        {"subtitles", "Subtitle clips, import/export, Whisper generation."},
        {"segmentation", "SAM-style cutout and mask output."},
        {"ai", "Denoise, face detection, auto-reframe, model add-ons (list/install), acceleration."},
        {"audio", "Waveforms, silence, loudness (LUFS, LRA, true peak, gaps), sound events and cut sync, the audio sheet image, sound tags, sound search and speech/music detection (audio.clap / audio.ast addons), ducking, beat detection, beat-synced cuts, clip volume."},
        {"scene", "Detect shots, read what is in them, and cut or assemble against them."},
        {"multicam", "Multi-camera session: set up angles, switch at the playhead, save separate or combined."},
        {"market", "The Cutwire marketplace: stock media, Drift assets, sound effects and community add-ons. Browse sources, preview, install (optionally onto the timeline), and manage Downloads. Stock installs spend a per-machine quota."},
        {"transcript", "Transcript-first editing: transcribe once, read phrases/words with times, cut by words or by source ranges, assemble takes, label speakers."},
        {"procedural", "Procedural 3D clips: Lua-built scenes with your own GLSL shaders. Read the guide, write packages into My Procedurals, try them with evaluate_procedural, place them as clips and animate their params with proc.<key> keyframes."},
        {"generators", "Built-in generator clips: solid colour, gradient, noise, colour bars, grid, checkerboard, countdown leader and the particle emitter (confetti, fireworks, sparks, snow, rain, smoke, magic dust, bubbles). Place with add_generator, animate params with proc.<key> keyframes."},
        {"voice", "Voices: ElevenLabs / Fish Audio text-to-speech and ElevenLabs sound effects (billable, need the user's API key), plus local Chatterbox TTS with a cloneable voice library and subtitle voiceovers (free, needs the tts-model addon). Teleprompter script for a self-recorded voice-over."},
    };

    const bool brief = args.value(QStringLiteral("brief")).toBool();
    QJsonArray toolboxes;
    for (const Box &box : boxes) {
        QJsonArray opEntries;
        for (const Op &op : ops()) {
            if (qstrcmp(op.toolbox, box.name) != 0 || !opVisible(op))
                continue;
            if (brief)
                opEntries.append(QString::fromUtf8(op.name));
            else
                opEntries.append(QStringLiteral("%1 — %2").arg(QString::fromUtf8(op.name), QString::fromUtf8(op.when)));
        }
        toolboxes.append(QJsonObject{
            {QStringLiteral("name"), QString::fromUtf8(box.name)},
            {QStringLiteral("when"), QString::fromUtf8(box.when)},
            {QStringLiteral("ops"), opEntries},
        });
    }

    QJsonObject out = ok({
        {QStringLiteral("toolboxes"), toolboxes},
        {QStringLiteral("limitations"),
         QJsonArray{
             QStringLiteral("apply is not atomic: on failure the ops before it stay applied; done lists only those, failed carries the error."),
             QStringLiteral("apply cannot run catalog, toolbox, search, inspect, capture, frames, activity, or apply; call those directly."),
             QStringLiteral("Clip-ref ops need clip (uuid) or track+index; they never fall back to the selection (read it from inspect.selection)."),
             QStringLiteral("Effect and transition parameter writes fail not_found on an unknown key or a stack index that is not there."),
             QStringLiteral("set_transform keys at the playhead (or at, inside the clip) when the property is animated or autoKey is on."),
             QStringLiteral("set_mask and set_subtitle_cues replace the whole mask / cue list; read the current one from inspect first."),
             QStringLiteral("Segmentation, denoise and face detection expose no progress field; diff inspect to detect completion."),
             QStringLiteral("Outside the undo stack (as are all read-only ops): %1. set_beat_layers changes the user's own snapping and cannot be undone.")
                 .arg(undoExemptOps().join(QStringLiteral(", "))),
             QStringLiteral("set_speed_curve returns a new clip id and the old UUID stops resolving; end the apply batch after it."),
             QStringLiteral("generate_subtitles makes a caption clip with fixed times: run it after cutting. From a transcribed asset it is instant and word-exact."),
             QStringLiteral("import_media takes absolute paths only; there is no directory listing, so find files with your own filesystem tools and check missing:[]."),
         }},
    });
    if (args.value(QStringLiteral("endpoints")).toBool())
        out.insert(QStringLiteral("endpoints"), endpointList());
    if (args.value(QStringLiteral("guide")).toBool())
        out.insert(QStringLiteral("guide"), agentGuideText());
    return out;
}

QJsonObject toolboxPayload(const QString &name, const QStringList &only)
{
    const QString key = name.trimmed().toLower();
    if (!key.isEmpty() && !toolboxNames().contains(key))
        return err("unknown_toolbox", QStringLiteral("Known: %1").arg(toolboxNames().join(QLatin1Char(' '))));
    if (key.isEmpty() && only.isEmpty())
        return err("bad_args", QStringLiteral("name (toolbox) or ops (op names) required"));

    QJsonArray tools;
    QJsonArray unknown;
    if (only.isEmpty()) {
        for (const Op &op : ops()) {
            if (key == QLatin1String(op.toolbox) && opVisible(op))
                tools.append(opTool(op));
        }
    } else {
        for (const QString &raw : only) {
            const Op *op = findOp(raw.trimmed());
            if (!op || (!key.isEmpty() && key != QLatin1String(op->toolbox))) {
                unknown.append(raw);
                continue;
            }
            tools.append(opTool(*op));
        }
    }
    QJsonObject out = ok({{QStringLiteral("tools"), tools}, {QStringLiteral("n"), tools.size()}});
    if (!key.isEmpty())
        out.insert(QStringLiteral("name"), key);
    if (!unknown.isEmpty())
        out.insert(QStringLiteral("unknown"), unknown);
    return out;
}

QJsonObject homepageToolSchema(const QString &name)
{
    // Built once: the schemas are fixed for the life of the process, and this runs on every call.
    static const QHash<QString, QJsonObject> schemas = [] {
        QHash<QString, QJsonObject> map;
        for (const QJsonValue &tool : homepageTools())
            map.insert(tool.toObject().value(QStringLiteral("name")).toString(),
                       tool.toObject().value(QStringLiteral("inputSchema")).toObject());
        return map;
    }();
    return schemas.value(name);
}

QJsonObject checkHomepageArgs(const QString &name, QJsonObject &args)
{
    const QJsonObject schema = homepageToolSchema(name);
    if (schema.isEmpty())
        return {};
    QStringList ignored;
    const QJsonObject invalid = validateArgs(name, schema, args, &ignored);
    if (!invalid.isEmpty())
        return invalid;
    // Only the tool's own top-level keys are refused. Extra keys nested in its structures (a note
    // on an apply op item) stay ignored, as they always were.
    ignored.erase(std::remove_if(ignored.begin(), ignored.end(),
                                 [](const QString &key) {
                                     return key.contains(QLatin1Char('.')) || key.contains(QLatin1Char('['));
                                 }),
                  ignored.end());
    if (ignored.isEmpty())
        return {};
    QStringList valid = schema.value(QStringLiteral("properties")).toObject().keys();
    valid.sort();
    return err("bad_args", QStringLiteral("%1 does not take %2; valid: %3")
                               .arg(name, ignored.join(QStringLiteral(", ")), valid.join(QStringLiteral(", "))));
}

QJsonArray homepageTools()
{
    const QStringList toolboxEnum = toolboxNames();
    QJsonArray tools;
    tools.append(toolDef(
        QStringLiteral("catalog"),
        QStringLiteral("When: Start here. Returns every toolbox with its ops as \"name — when\" one-liners plus "
                       "limitations (~3k tokens). brief:true = op names only; guide:true adds the agent guide; "
                       "endpoints:true adds the pinned HTTP endpoints. Next: toolbox({name}) or toolbox({ops}) "
                       "for schemas, or search({q}) to jump straight to an op."),
        objectSchema({{QStringLiteral("brief"), boolProp(QStringLiteral("Op names only, no when hints"))},
                      {QStringLiteral("guide"), boolProp(QStringLiteral("Include the agent guide prose"))},
                      {QStringLiteral("endpoints"), boolProp(QStringLiteral("Include the pinned HTTP endpoints"))}}),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("toolbox"),
        QStringLiteral("When: Load schemas. Returns full JSON schemas for one toolbox's ops (name), or for just "
                       "the named ops from any toolbox (ops). Then call those ops via apply."),
        objectSchema({{QStringLiteral("name"), enumProp(QStringLiteral("Toolbox name"), toolboxEnum)},
                      {QStringLiteral("ops"),
                       arrayProp(stringProp(QStringLiteral("Op name")),
                                 QStringLiteral("Only these ops, from any toolbox; name is then optional"))}}),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("inspect"),
        QStringLiteral("When: Read state. Summary: revision, name, w, h, fps, dur, playhead, playing, overlap, "
                       "clips (count), tracks, assets, path, dirty, background, export {active, progress}, "
                       "selection (absent when none), open_sequence (the composite timeline being edited; absent on the main timeline), "
                       "undo {can, canRedo, depth, index, hash (12-char)}, "
                       "work_in/work_out when set. clips=true adds compact rows under tracks[].items; "
                       "cues=true adds subtitleCues to them. detail=true expands rows to the full clip map "
                       "(effects, mask, fade, speed, keyframes, stabilize*, ...) minus what the kind cannot "
                       "use or still sits at its default: an absent boolean is false; transform "
                       "{positionX,positionY,scaleX,scaleY,frameW,frameH,box:{x,y,w,h derived},rotation,opacity} is always present (values at the playhead) and "
                       "animated lists the keyframed properties. verbose=true returns every field. "
                       "clip=<uuid> returns just that clip (detail on); track=<n> just that track, tracks=[n,...] just those; "
                       "fields=[...] trims clip rows to those keys plus id. "
                       "Async jobs appear under jobs {package|subtitleGen|reverseRender|sceneDetect|downloads} only while "
                       "active, and jobs.list holds get_job's records; beats only once analysed. since=<revision> returns {unchanged:true, revision}."),
        objectSchema({{QStringLiteral("clips"), boolProp(QStringLiteral("Include per-clip rows under tracks[].items"))},
                      {QStringLiteral("detail"),
                       boolProp(QStringLiteral("Expand rows to the full clip map with kind-irrelevant and default-valued "
                                               "fields omitted. Combine with clips=true."))},
                      {QStringLiteral("verbose"),
                       boolProp(QStringLiteral("With detail=true, return every field of the clip map, defaults included"))},
                      {QStringLiteral("cues"),
                       boolProp(QStringLiteral("Include subtitleCues on clip rows without requiring detail. Use this for an hour-long transcript index."))},
                      {QStringLiteral("clip"),
                       stringProp(QStringLiteral("Clip uuid: return only that clip's detail row (implies clips and detail)"))},
                      {QStringLiteral("track"),
                       integerProp(QStringLiteral("Track index: return only that track"))},
                      {QStringLiteral("since"),
                       integerProp(QStringLiteral("Revision from a prior inspect; returns {unchanged:true} when current (not with dirty_detail)"))},
                      {QStringLiteral("tracks"),
                       arrayProp(integerProp(QStringLiteral("Track index")),
                                 QStringLiteral("Return only these tracks (other tracks are left out of tracks[]; empty = all)"))},
                      {QStringLiteral("fields"),
                       arrayProp(stringProp(QStringLiteral("Clip row key, e.g. start")),
                                 QStringLiteral("Clip rows keep only these keys (id always stays; empty = all), e.g. [\"start\",\"duration\",\"name\"]: "
                                                "a smaller reply for a big timeline"))},
                      {QStringLiteral("dirty_detail"),
                       boolProp(QStringLiteral("Add dirty_detail: what the unsaved changes are, vs the saved file. timeline:true "
                                               "with the clips/tracks/assets that differ, or only other (track_view, work_area, "
                                               "bookmarks, sequence_tabs, project_info); unknown:true if unsaved with no named difference."))}}),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("apply"),
        QStringLiteral("When: Mutate. Runs ops in order and stops at the first failure. Not atomic unless atomic:true — ops before the failure stay applied; the reply is {ok:false, error:\"apply_failed\", stopped:<index>, tool, failed:<that op's error>, done:[results of the ops before it]}. On success: {ok:true, n, done}. Successful mutations collapse into a single undo step labelled from the op names (with history:false, into the newest existing step instead), except the ops listed in catalog.limitations (import, save, playback, export, view-state toggles including set_beat_layers), which undo cannot revert. Only toolbox ops go here — catalog, toolbox, search, inspect, capture, frames, activity, and apply itself return unknown_op, so call those directly. Args are validated against the op schema (required, type, enum, min/max); unknown keys are reported back as ignored:[…]. An ops array cannot reference an id produced earlier in the same batch — end the batch after set_speed_curve or any op that mints a clip id you need next."),
        objectSchema({{QStringLiteral("ops"),
                       arrayProp(objectSchema({{QStringLiteral("tool"), stringProp(QStringLiteral("Toolbox op name, e.g. place_clip"))},
                                               {QStringLiteral("args"),
                                                QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                            {QStringLiteral("description"), QStringLiteral("That op's arguments, per its inputSchema from toolbox")}}}},
                                              {QStringLiteral("tool")}),
                                 QStringLiteral("Sequential operations"))},
                      {QStringLiteral("history"),
                       propWithDefault(boolProp(QStringLiteral(
                           "false: no undo step of its own, for scripted batches. The changes join the newest "
                           "undo step (undone and redone with it), and undone steps are dropped")), true)},
                      {QStringLiteral("atomic"),
                       propWithDefault(boolProp(QStringLiteral(
                           "true: all or nothing. If an op fails, the project is put back as it was (no undo step, "
                           "rolled_back:true; selection and playhead too). Only project edits are allowed: ops whose "
                           "effects reach outside it (imports, saves, exports, files, clipboards, presets, settings, "
                           "history, playback, background work, another project) are refused up front")), false)},
                      {QStringLiteral("dry_run"),
                       propWithDefault(boolProp(QStringLiteral(
                           "true: run nothing; check each op's args and the clips, assets and tracks it names "
                           "(not each op's own rules, such as move_clip needing one of at/before/after, or slip_clip one of by/in). "
                           "{ok:true, dry_run, n}, or {ok:false, error:\"dry_run_failed\", problems:[{i, tool, error, detail}]}. "
                           "An id an earlier op would create reads as not_found")), false)}},
                     {QStringLiteral("ops")})));
    tools.append(toolDef(
        QStringLiteral("capture"),
        QStringLiteral("When: Verify visually. Still of the composition at `at`, defaulting to the playhead. Pauses playback first. By default returns an inline JPEG scaled to a 1280px long edge plus {at, w, h, full}; full=true instead writes a full-resolution PNG to this session's agent-image cache folder (not the project; deleted when Drift quits, or swept after a day if it crashed; import_media copies such a file into the project) and returns its path in the reply; path:\"/abs/file.png\" writes it there instead, refusing an existing file unless overwrite:true. beyond_end:true and dur are added when `at` is past the end of the timeline. view:\"editor3d\" instead renders the preview's free 3D viewpoint (the one set_preview_view moves; the overview if never placed) with the scene camera and stage drawn in it, and adds view to the reply. Cannot be used inside apply."),
        objectSchema({{QStringLiteral("at"), numberProp(QStringLiteral("Timeline seconds (default: playhead)"))},
                      {QStringLiteral("full"), boolProp(QStringLiteral("Full-res PNG on disk instead of inline JPEG"))},
                      {QStringLiteral("path"), stringProp(QStringLiteral("Absolute .png path to write to (its folder must exist; not a symlink); a file instead of inline JPEG, full-res only with full:true (else 1280px long edge)"))},
                      {QStringLiteral("overwrite"), boolProp(QStringLiteral("Replace an existing file at path (default false: fails with exists)"))},
                      {QStringLiteral("view"), propWithDefault(enumProp(QStringLiteral("program is the composition; editor3d is the preview's free 3D viewpoint"),
                                                                   {QStringLiteral("program"), QStringLiteral("editor3d")}),
                                                          QStringLiteral("program"))}}),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("frames"),
        QStringLiteral("When: See many moments at once. One contact-sheet image of the timeline (or of one clip) "
                       "instead of repeated capture calls — about the cost of a single capture. sample:changes "
                       "(default) hashes candidate frames and keeps only the ones that look different; uniform "
                       "spaces n evenly; scenes uses detect_scenes thumbnails; at:[…] renders exact times. Every "
                       "tile has its time burned in AND listed in frames[].t, with diff = how different it is from "
                       "the previous kept tile (in-shot motion ~5-10, a cut 30+). Times are timeline seconds, or source "
                       "seconds when clip/track+index is given (tl is then the timeline time). On the timeline "
                       "(at, uniform, changes), each row also names what shows there: clip (the topmost footage: "
                       "video or composite, or an image with no video under it; on a track, the clip that started "
                       "first), its track, src (the source time, for video), over:[ids] (titles, shapes, logos above "
                       "it) and, inside a transition, with:{clip, side, transition, progress} (the other side, incoming "
                       "or outgoing; progress 0 all outgoing, 1 all incoming); with no footage there, clip is the topmost clip. With scenes, clip is the clip the "
                       "shot was scanned from. Tiles past the "
                       "end of the material render black and carry beyond_end:true. Cannot run inside "
                       "apply. Follow up with capture({at}) for a full-size look."),
        objectSchema(mergeProps(
            {{QStringLiteral("start"), numberProp(QStringLiteral("Range start seconds (default: work area or 0)"))},
             {QStringLiteral("end"), numberProp(QStringLiteral("Range end seconds (default: work area or timeline end)"))},
             {QStringLiteral("at"), arrayProp(numberProp(QStringLiteral("Seconds")), QStringLiteral("Exact times to render, max 20; overrides sample"))},
             {QStringLiteral("n"), propWithDefault(integerProp(QStringLiteral("Tiles to keep"), 1, 20), 12)},
             {QStringLiteral("sample"),
              propWithDefault(enumProp(QStringLiteral("changes keeps visually distinct frames; uniform spaces them evenly; scenes uses detect_scenes thumbnails"),
                                       {QStringLiteral("changes"), QStringLiteral("uniform"), QStringLiteral("scenes")}),
                              QStringLiteral("changes"))},
             {QStringLiteral("min_change"), propWithDefault(integerProp(QStringLiteral("changes only: dHash bits (0..64) a frame must differ from the last kept frames by; in-shot motion scores ~5-10, a cut 30+"), 0, 64), 12)},
             {QStringLiteral("cols"), integerProp(QStringLiteral("Grid columns; 0 = auto (3 when n ≤ 6, else 4)"), 0, 8)},
             {QStringLiteral("tile"), integerProp(QStringLiteral("Tile width in pixels; 0 = auto so the sheet fits one vision image"), 0, 720)},
             {QStringLiteral("label"), propWithDefault(boolProp(QStringLiteral("Burn the time into each tile")), true)},
             {QStringLiteral("return"),
              propWithDefault(enumProp(QStringLiteral("inline JPEG in the reply, or path to a JPEG in this session's agent-image cache folder (deleted when Drift quits, or swept after a day if it crashed)"),
                                       {QStringLiteral("inline"), QStringLiteral("path")}),
                              QStringLiteral("inline"))}},
            clipRefProps())),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("activity"),
        QStringLiteral("When: Find where something happens before looking at it. A cheap text profile over a "
                       "range: per-sample content change (0..255, the same scale as detect_scenes.threshold 27), "
                       "motion fraction and audio level (0..1), plus the strongest peaks. At coarse steps a fast "
                       "pan scores like a cut, so these are peaks, not cuts — confirm with frames({at:[…]}). "
                       "Timeline space by default, source space with clip/track+index. Cannot run inside apply."),
        objectSchema(mergeProps(
            {{QStringLiteral("start"), numberProp(QStringLiteral("Range start seconds (default: work area or 0)"))},
             {QStringLiteral("end"), numberProp(QStringLiteral("Range end seconds (default: work area or timeline end)"))},
             {QStringLiteral("samples"), propWithDefault(integerProp(QStringLiteral("Frames to score across the range"), 8, 600), 200)},
             {QStringLiteral("peaks"), propWithDefault(integerProp(QStringLiteral("How many of the strongest content peaks to list"), 0, 30), 8)},
             {QStringLiteral("audio"), propWithDefault(boolProp(QStringLiteral("Include the audio lane")), true)}},
            clipRefProps())),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("search"),
        QStringLiteral("When: You know what you want but not the op name. Find an op by keyword: effects, "
                       "transitions, keyframes, animation, subtitles, captions, transcribe, beats, tempo, scenes, "
                       "shots, silence, loudness, mask, fade, speed, reverse, crop, resize, export, render, "
                       "import, undo, history, bookmark, stabilize, denoise, faces, emoji, fonts, shapes, lottie, glb, model3d, "
                       "stickers, multicam, gradient, glow, neon, style pack, look, rotation, stock, marketplace. Scores op names, toolbox, when hints, descriptions and argument names; "
                       "returns hits:[{name, toolbox, when, args, required}]. schema:true inlines inputSchema when "
                       "there are ≤3 hits, so you can go straight to apply."),
        objectSchema({{QStringLiteral("q"), stringProp(QStringLiteral("Keywords, space separated"))},
                      {QStringLiteral("limit"), propWithDefault(integerProp(QStringLiteral("Max hits"), 1, 50), 8)},
                      {QStringLiteral("schema"), boolProp(QStringLiteral("Inline inputSchema when ≤3 hits"))}},
                     {QStringLiteral("q")}),
        toolAnnotations(true, false, true)));
    return tools;
}

QJsonArray toolboxDirectTools(const QString &name)
{
    const QString key = name.trimmed().toLower();
    QJsonArray tools;
    for (const Op &op : ops()) {
        if (key == QLatin1String(op.toolbox) && opVisible(op))
            tools.append(opTool(op));
    }
    return tools;
}

bool isHomepageTool(const QString &name)
{
    static const QStringList k = {QStringLiteral("catalog"), QStringLiteral("toolbox"),
                                  QStringLiteral("inspect"), QStringLiteral("apply"),
                                  QStringLiteral("capture"), QStringLiteral("frames"),
                                  QStringLiteral("activity"), QStringLiteral("search")};
    return k.contains(name);
}

bool isKnownOp(const QString &name)
{
    return findOp(name) != nullptr;
}

void setHeadlessOps(bool enabled)
{
    g_headlessOps = enabled;
}

bool headlessOps()
{
    return g_headlessOps;
}

bool isReadOnlyOp(const QString &name)
{
    const Op *op = findOp(name);
    return op && op->readOnly;
}

QString toolboxForOp(const QString &name)
{
    const Op *op = findOp(name);
    return op ? QString::fromUtf8(op->toolbox) : QString();
}

QJsonObject opInputSchema(const QString &name)
{
    const Op *op = findOp(name);
    return op ? op->schema : QJsonObject();
}

QStringList opNames()
{
    static const QStringList all = [] {
        QStringList names;
        for (const Op &op : ops())
            names.append(QString::fromUtf8(op.name));
        return names;
    }();
    static const QStringList windowed = [] {
        QStringList names;
        for (const Op &op : ops()) {
            if (!headlessOnly(op))
                names.append(QString::fromUtf8(op.name));
        }
        return names;
    }();
    return g_headlessOps ? all : windowed;
}

QStringList nearestStrings(const QString &needle, const QStringList &pool, int max)
{
    const QString n = matchKey(needle);
    if (n.isEmpty())
        return {};
    QList<QPair<int, QString>> scored;
    for (const QString &candidate : pool) {
        const QString k = matchKey(candidate);
        const int d = levenshtein(n, k);
        const bool related = d <= 3 || (n.size() >= 4 && (k.contains(n) || n.contains(k)));
        if (related)
            scored.append({d, candidate});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const QPair<int, QString> &a, const QPair<int, QString> &b) { return a.first < b.first; });
    QStringList out;
    for (const auto &entry : scored) {
        if (out.size() >= max)
            break;
        out.append(entry.second);
    }
    return out;
}

QStringList nearestOps(const QString &name, int max)
{
    return nearestStrings(name, opNames(), max);
}

QJsonObject unknownOpError(const QString &name)
{
    if (name.trimmed().isEmpty())
        return err("unknown_op", QStringLiteral("tool name required"));
    if (isHomepageTool(name))
        return err("unknown_op", QStringLiteral("%1 is a homepage tool; call it directly, not inside apply").arg(name));
    QStringList suggestions;
    for (const QString &op : nearestOps(name))
        suggestions.append(QStringLiteral("%1 (%2)").arg(op, toolboxForOp(op)));
    if (suggestions.isEmpty())
        return err("unknown_op", QStringLiteral("unknown op %1; try search({q:\"…\"}) or catalog").arg(name));
    return err("unknown_op", QStringLiteral("unknown op %1; did you mean %2?").arg(name, suggestions.join(QStringLiteral(", "))));
}

QJsonObject searchOps(const QString &q, int limit, bool schema)
{
    const QStringList tokens = q.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.isEmpty())
        return err("bad_args", QStringLiteral("q required"));
    limit = qBound(1, limit, 50);

    QList<QPair<int, const Op *>> scored;
    for (const Op &op : ops()) {
        if (!opVisible(op))
            continue;
        const QString name = QString::fromUtf8(op.name);
        const QString toolbox = QString::fromUtf8(op.toolbox);
        const QString when = QString::fromUtf8(op.when).toLower();
        const QString description = QString::fromUtf8(op.description).toLower();
        const QJsonObject props = op.schema.value(QStringLiteral("properties")).toObject();
        int score = 0;
        for (const QString &token : tokens) {
            if (name == token)
                score += 100;
            else if (name.startsWith(token))
                score += 50;
            else if (name.contains(token))
                score += 30;
            if (toolbox == token)
                score += 20;
            if (when.contains(token))
                score += 20;
            if (description.contains(token))
                score += 10;
            bool inKeys = false;
            bool inDescriptions = false;
            for (auto it = props.begin(); it != props.end(); ++it) {
                if (it.key().toLower().contains(token))
                    inKeys = true;
                if (it.value().toObject().value(QStringLiteral("description")).toString().toLower().contains(token))
                    inDescriptions = true;
            }
            score += (inKeys ? 5 : 0) + (inDescriptions ? 5 : 0);
        }
        if (score > 0)
            scored.append({score, &op});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const QPair<int, const Op *> &a, const QPair<int, const Op *> &b) {
                         if (a.first != b.first)
                             return a.first > b.first;
                         return qstrcmp(a.second->name, b.second->name) < 0;
                     });

    QJsonArray hits;
    const bool inline_ = schema && scored.size() <= 3;
    for (const auto &entry : scored) {
        if (hits.size() >= limit)
            break;
        const Op &op = *entry.second;
        QJsonArray args;
        const QJsonObject props = op.schema.value(QStringLiteral("properties")).toObject();
        for (auto it = props.begin(); it != props.end(); ++it)
            args.append(it.key());
        QJsonObject row{
            {QStringLiteral("name"), QString::fromUtf8(op.name)},
            {QStringLiteral("toolbox"), QString::fromUtf8(op.toolbox)},
            {QStringLiteral("when"), QString::fromUtf8(op.when)},
            {QStringLiteral("args"), args},
            {QStringLiteral("required"), op.schema.value(QStringLiteral("required")).toArray()},
        };
        if (inline_)
            row.insert(QStringLiteral("inputSchema"), op.schema);
        hits.append(row);
    }
    return ok({{QStringLiteral("q"), q}, {QStringLiteral("hits"), hits}, {QStringLiteral("n"), hits.size()}});
}

QString homepageHtml()
{
    const QJsonObject cat = catalogPayload({{QStringLiteral("brief"), true}, {QStringLiteral("endpoints"), true}});
    QString body = QStringLiteral(
        "<!doctype html><meta charset=utf-8><title>Drift MCP</title>"
        "<body style='font:14px/1.45 system-ui;max-width:42rem;margin:2rem auto;padding:0 1rem'>"
        "<h1>Drift agent access</h1>"
        "<p>This editor is exposing an MCP server on localhost. Any local process with the "
        "session token can edit the open project and capture frames.</p>"
        "<p><strong>Workflow:</strong> catalog or search({q}) → toolbox({name}) → "
        "apply({ops:[{tool,args}…]}); activity → frames → capture to see the footage.</p>"
        "<p>Agents: POST JSON-RPC to <code>/mcp</code> with "
        "<code>Authorization: Bearer …</code>.</p>"
        "<h2>Toolboxes</h2><ul>");
    const QJsonArray boxes = cat.value(QStringLiteral("toolboxes")).toArray();
    for (const QJsonValue &v : boxes) {
        const QJsonObject b = v.toObject();
        QStringList names;
        for (const QJsonValue &op : b.value(QStringLiteral("ops")).toArray())
            names.append(op.toString());
        body += QStringLiteral("<li><strong>%1</strong> — %2<br><code>%3</code></li>")
                    .arg(b.value(QStringLiteral("name")).toString(),
                         b.value(QStringLiteral("when")).toString(),
                         names.join(QStringLiteral(", ")));
    }
    QStringList endpointStrings;
    for (const QJsonValue &ep : cat.value(QStringLiteral("endpoints")).toArray())
        endpointStrings.append(QStringLiteral("<code>%1</code>").arg(ep.toString()));
    body += QStringLiteral("</ul><p>Pinned endpoints: %1.</p></body>").arg(endpointStrings.join(QStringLiteral(", ")));
    return body;
}

} // namespace drift::mcp
