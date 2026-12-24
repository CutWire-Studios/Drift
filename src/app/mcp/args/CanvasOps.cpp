#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/CanvasArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

#include <QJsonDocument>

#define DRIFT_ENUM_META(Type, ...)                                                                              \
    template <>                                                                                                 \
    struct glz::meta<drift::mcp::Type>                                                                          \
    {                                                                                                           \
        using enum drift::mcp::Type;                                                                            \
        static constexpr auto value = glz::enumerate(__VA_ARGS__);                                              \
    }

DRIFT_ENUM_META(CanvasBlendMode, "normal", normal, "multiply", multiply, "screen", screen, "overlay", overlay,
                "add", add, "darken", darken, "lighten", lighten, "colorBurn", colorBurn, "linearBurn", linearBurn,
                "darkerColor", darkerColor, "colorDodge", colorDodge, "lighterColor", lighterColor, "softLight",
                softLight, "hardLight", hardLight, "vividLight", vividLight, "linearLight", linearLight, "pinLight",
                pinLight, "hardMix", hardMix, "difference", difference, "exclusion", exclusion, "subtract", subtract,
                "divide", divide, "hue", hue, "saturation", saturation, "color", color, "luminosity", luminosity);
DRIFT_ENUM_META(CanvasFadeCurve, "linear", linear, "smooth", smooth, "equalPower", equalPower, "custom", custom);
DRIFT_ENUM_META(CanvasFadeEdge, "in", in, "out", out, "both", both);
DRIFT_ENUM_META(CanvasAnimWhich, "animIn", animIn, "animOut", animOut);
DRIFT_ENUM_META(CanvasAnimEase, "linear", linear, "easeInOut", easeInOut, "easeOut", easeOut, "back", back);
DRIFT_ENUM_META(CanvasCropUnits, "normalized", normalized, "pixels", pixels);
DRIFT_ENUM_META(CanvasStyleLayerKind, "fill", fill, "stroke", stroke, "shadow", shadow, "glow", glow, "extrude",
                extrude);
DRIFT_ENUM_META(CanvasStabilizeMode, "bake", bake, "keyframes", keyframes);
DRIFT_ENUM_META(CanvasReframeMode, "face", face, "center", center, "motion", motion);
DRIFT_ENUM_META(FitFrameMode, "fit", fit, "fill", fill);
DRIFT_ENUM_META(MotionBlurQualityArg, "auto", automatic, "low", low, "high", high);
DRIFT_ENUM_META(SceneLightingArg, "off", off, "add", add, "replace", replace);
DRIFT_ENUM_META(SceneToneMapArg, "none", none, "aces", aces, "agx", agx);
DRIFT_ENUM_META(CanvasMaskShape, "none", none, "rectangle", rectangle, "ellipse", ellipse, "star", star, "heart",
                heart, "bars", bars, "split", split, "freeform", freeform, "media", media, "matte", matte,
                "sequence", sequence);
DRIFT_ENUM_META(CanvasMaskCombine, "add", add, "subtract", subtract, "intersect", intersect);
DRIFT_ENUM_META(CanvasMaskFit, "stretch", stretch, "fit", fit, "fill", fill);
DRIFT_ENUM_META(CanvasMaskChannel, "luma", luma, "alpha", alpha);
DRIFT_ENUM_META(CanvasMaskTimeBase, "host", host, "adjustment", adjustment);
DRIFT_ENUM_META(CanvasPaintKind, "solid", solid, "gradient", gradient, "texture", texture, "effect", effect);
DRIFT_ENUM_META(CanvasGradientKind, "linear", linear, "radial", radial, "sweep", sweep);
DRIFT_ENUM_META(CanvasGradientSpace, "block", block, "line", line, "word", word, "glyph", glyph, "accentRun",
                accentRun);
DRIFT_ENUM_META(CanvasTextureSource, "image", image, "video", video);
DRIFT_ENUM_META(CanvasEffectId, "shine", shine, "shimmer", shimmer, "neon-pulse", neonPulse, "glitch", glitch,
                "chrome", chrome, "dissolve", dissolve);
DRIFT_ENUM_META(CanvasStrokeAlign, "center", center, "outside", outside, "inside", inside);
DRIFT_ENUM_META(CanvasStrokeDash, "solid", solid, "dash", dash, "dot", dot, "dashdot", dashdot);
DRIFT_ENUM_META(CanvasStrokeJoin, "miter", miter, "round", round, "bevel", bevel);
DRIFT_ENUM_META(CanvasStrokeCap, "butt", butt, "round", round, "square", square);
DRIFT_ENUM_META(CanvasExtrudeMode, "extrude", extrude, "long", longShadow);
DRIFT_ENUM_META(CanvasLayerScope, "all", all, "base", base, "accent", accent, "role", role);
DRIFT_ENUM_META(CanvasFillKind, "none", none, "solid", solid, "linear", linear, "radial", radial);
DRIFT_ENUM_META(CanvasStrokeStyle, "none", none, "solid", solid, "dash", dash, "dot", dot, "dashdot", dashdot);
DRIFT_ENUM_META(CanvasFillRule, "nonzero", nonzero, "evenodd", evenodd);

#undef DRIFT_ENUM_META


template <>
struct glz::json_schema<drift::mcp::SetTransformArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline seconds for the keyframe when the write keys (default: playhead); must be inside the clip"};
    schema positionX{.description = "Canvas x in pixels where the clip's anchor lands (default: canvas centre)"};
    schema positionY{.description = "Canvas y in pixels where the clip's anchor lands (default: canvas centre)"};
    schema scaleX{.description = "Horizontal scale factor, 1 = fit size (not source resolution); scales about the anchor"};
    schema scaleY{.description = "Vertical scale factor, 1 = fit size; scales about the anchor"};
    schema scale{.description = "Uniform scale: sets scaleX and scaleY to this value; an explicit scaleX/scaleY wins"};
    schema rotation{.description = "Degrees clockwise, unbounded: beyond +-180 counts whole turns (keys 0 then 1080 spin three times)"};
    schema layer3d{.description = "Make the clip a 3D layer (true) or flat (false). Writing any of the 3D fields below turns it on; false resets them to 0 and the default perspective. Flat layers are still moved by the scene camera unless ignore_camera is set. Model and procedural clips are always 3D: true is a no-op and false is an error"};
    schema depth_occlude{.description = "Occlude by depth: this 3D layer hides and is hidden by other depth-occluding 3D layers (model and procedural clips) by z instead of track order. Needs a 3D layer with blend mode Normal; set it on every clip that should sort. A clip with ignore_camera is left out of depth occlusion by the renderer, though both flags can be stored. A flat clip with it gets no camera depth of field or fog (get_camera_state lens_skipped)"};
    schema ignore_camera{.description = "The scene camera does not move this clip (flat or 3D); transform layers above it still do. Refused on audio and adjustment clips. Not drawn in depth occlusion while on"};
    schema scene_lighting{.description = "How the timeline's lights (add_light) light this clip: off = it ignores them; add = on top of its own lights; replace = instead of its own lights. Only for model, 3D text and procedural clips"};
    schema cast_shadow{.description = "Whether this clip should throw a shadow onto others. Only for model, 3D text and procedural clips; a splat throws none and a clip below half opacity casts none. A script's meshes with castShadow off stay out whatever this says"};
    schema scene_tone_map{.description = "Tone map of the scene-lit result, so bright light rolls off instead of clipping: none, aces (new clips), agx. Only for model, 3D text and splat clips (a 3D scene sets its own in scene:output), and only acts while scene lights reach the clip"};
    schema scene_exposure{.description = "Multiplier on the scene-lit light before the tone map (default 1). Same clips and condition as scene_tone_map", .minimum = 0.0, .maximum = 8.0};
    schema motion_blur{.description = "Turn transform motion blur on or off: blurs the clip's own keyframed and animated movement (position, scale, rotation, parent transforms). Movement inside the footage is not blurred: add the `motion.blur` effect (\"Video Motion Blur\") for that. On a procedural clip it blurs everything that moves in the scene, script time (`time`, u_time) included; `frame` stays the frame's own. Exports and the paused preview show it, live playback does not. Plain value, not keyframed; refused on audio, camera, transform-layer and model clips"};
    schema shutter_angle{.description = "Motion blur shutter angle in degrees, 0-360 (default 180); larger blurs more of the keyframed movement", .minimum = 0.0, .maximum = 360.0};
    schema motion_blur_quality{.description = "Motion blur sample quality"};
    schema rotationX{.description = "Rotation about X in degrees (right-handed; + tips the top edge toward the viewer); unbounded, beyond +-180 counts whole turns"};
    schema rotationY{.description = "Rotation about Y in degrees (right-handed; + swings the right edge toward the viewer); unbounded, beyond +-180 counts whole turns"};
    schema z{.description = "Position Z in pixels; + away from the viewer, - toward it (After Effects' convention)"};
    schema anchorX{.description = "Anchor X in frame pixels (unscaled, from the frame's left edge): the pivot for scale and rotation, and the point positionX/Y places. Unset = the frame centre"};
    schema anchorY{.description = "Anchor Y in frame pixels from the frame's top edge. Unset = the frame centre"};
    schema anchorZ{.description = "Anchor point Z in pixels out of the clip's plane (+ away from the viewer; default 0)"};
    schema perspective{.description = "Eye distance from the canvas centre in pixels; smaller = stronger perspective. The default follows the project height (a 50 mm lens on a 36 mm film back: 2250 for a 1080 px canvas)"};
    schema opacity{.description = "Opacity", .minimum = 0.0, .maximum = 1.0};
};

template <>
struct glz::json_schema<drift::mcp::ResetTransformArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::FitClipToFrameArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema mode{.description = "fit = whole frame inside the canvas (letterbox); fill = covers the canvas (crops)"};
};

template <>
struct glz::json_schema<drift::mcp::GetClipCropArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ConvertClipToMaskArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::CancelStabilizeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::RemoveStabilizeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::SetFlipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema flipH{.description = "Flip horizontally"};
    schema flipV{.description = "Flip vertically"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipCropArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema x{.description = "Left edge"};
    schema y{.description = "Top edge"};
    schema w{.description = "Width, > 0"};
    schema h{.description = "Height, > 0"};
    schema angle{.description = "Straighten, degrees clockwise", .minimum = -180.0, .maximum = 180.0};
    schema units{.description = "Units of x/y/w/h", .defaultValue = std::string_view("normalized")};
    schema fit{.description = "Refit the window inside the turned picture; default true when only angle is given"};
    schema reset{.description = "Restore the full frame; ignores x/y/w/h/angle/fit"};
};

template <>
struct glz::json_schema<drift::mcp::SetBlendModeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema mode{.description = "Blend mode"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasMaskArgs>
{
    schema shape{.description = "Mask shape. Omitted = none, i.e. mask off."};
    schema x{.description = "Center x, fraction of the clip frame (default 0.5)", .minimum = 0.0, .maximum = 1.0};
    schema y{.description = "Center y, fraction of the clip frame (default 0.5)", .minimum = 0.0, .maximum = 1.0};
    // No upper bound, to match the mask.w/mask.h keyframes: a window that is not centred needs
    // more than the frame's width to still cover it.
    schema w{.description = "Width, fraction of the clip frame (default 0.6); over 1 is allowed", .minimum = 0.0};
    schema h{.description = "Height, fraction of the clip frame (default 0.6); over 1 is allowed", .minimum = 0.0};
    schema rotation{.description = "Degrees clockwise (default 0)"};
    schema feather{.description = "Alpha edge blur in pixels (default 0)"};
    schema roundness{.description = "rectangle only: corner rounding, 0 sharp to 1 pill (default 0)", .minimum = 0.0, .maximum = 1.0};
    schema invert{.description = "Invert coverage (default false)"};
    schema lockAspect{.description = "Editing only: the corner handles and the inspector keep w:h; rendering ignores it. Omitted: the clip's current lock is kept"};
    schema points{.description = "freeform only: closed bezier path as vertices [{x,y,inX?,inY?,outX?,outY?,mode?}, ...] as inspect emits them. x,y is the vertex; inX,inY / outX,outY are the handle offsets from it (omitted or 0 = straight corner); mode is corner|mirrored|aligned|free and records how the handles are kept while editing. Plain [{x,y}, ...] and [[x,y], ...] still work and give a corner polygon. Normalised 0..1 across the clip frame"};
    schema op{.description = "How the mask combines (default add)"};
    schema enabled{.description = "Mask on/off without losing it (default true)"};
    schema name{.description = "Display name"};
    schema mediaPath{.description = "matte/media only: absolute path of the matte video or image"};
    schema sequenceId{.description = "sequence only: id of the nested sequence whose render is the matte; mediaChannel and mediaFit apply"};
    schema mediaFgrPath{.description = "matte/media only: foreground pass of a cutout, when one exists"};
    schema mediaSrcOffsetUs{.description = "matte/media only: source offset in microseconds"};
    schema mediaFit{.description = "matte/media only: how the matte fills the clip"};
    schema mediaChannel{.description = "matte/media only: which channel is the coverage"};
    schema mediaLoop{.description = "matte/media only: loop a matte shorter than the clip"};
    schema mediaTimeBase{.description = "matte/media only: index frames by the masked clip's source time (host) or from the mask's own start (adjustment)"};
};

template <>
struct glz::json_schema<drift::mcp::SetMaskArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema mask{.description = "The whole mask; every omitted key reverts to its default (lockAspect excepted: it is kept) and omitting shape turns the mask off"};
};

template <>
struct glz::json_schema<drift::mcp::UseAsMaskArgs>
{
    schema clips{.description = "The clips that become the mask, on the main timeline (Clip UUIDs)"};
};

template <>
struct glz::json_schema<drift::mcp::SetFadeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema in{.description = "Fade in seconds"};
    schema out{.description = "Fade out seconds"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasFadePointArgs>
{
    schema t{.description = "Time 0..1 across the fade"};
    schema g{.description = "Gain 0..1"};
};

template <>
struct glz::json_schema<drift::mcp::SetFadeCurveArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema curve{.description = "Fade curve preset"};
    schema points{.description = "Custom curve points, at least two. Selects the custom curve."};
    schema edge{.description = "Which fade to shape (default both)", .defaultValue = std::string_view("both")};
};

template <>
struct glz::json_schema<drift::mcp::SetClipSpeedArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema speed{.description = "Playback rate, e.g. 0.5 half speed, 2.0 double"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipPreservePitchArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema preservePitch{.description = "Keep the original pitch"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipReverseArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema reverse{.description = "Reversed"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipLoopArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema loop{.description = "Loop on or off"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipEnabledArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema enabled{.description = "Enabled (true) or disabled (false)"};
};

template <>
struct glz::json_schema<drift::mcp::CancelReverseRenderArgs>
{
};

template <>
struct glz::json_schema<drift::mcp::SetAnimationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema which{.description = "Which end of the clip to animate"};
    schema kind{.description = "Animation kind: none, fade (turns on the edge fade instead), slideUp, slideDown, slideLeft, slideRight, zoomIn, zoomOut, pop, spinCW, spinCCW, bounce, or an animation package id from list_animations"};
    schema duration{.description = "Seconds"};
    schema ease{.description = "Easing"};
    schema curve{.description = "Fade curve used when kind is fade"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasGradientStopArgs>
{
    schema pos{.description = "Position along the axis", .minimum = 0.0, .maximum = 1.0};
    schema color{.description = "#RRGGBB or #AARRGGBB"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasGradientArgs>
{
    schema kind{.description = "Gradient shape"};
    schema stops{.description = "Colour stops in order; list_gradient_presets has ready-made sets"};
    schema angle{.description = "Degrees: 0 = left->right, 90 = top->bottom"};
    schema center{.description = "[x, y] radial/sweep centre as box fractions (default [0.5, 0.5]; keyframable as gradient.center.x/y)"};
    schema offset{.description = "Shift along the axis in box widths (keyframable)"};
    schema offsetSpeed{.description = "Box widths per second: a moving gradient"};
    schema scale{.description = "Axis length multiplier"};
    schema repeat{.description = "Tile instead of clamp"};
    schema oklab{.description = "Interpolate in OKLab"};
    schema space{.description = "Box the gradient maps onto (text only; a shape always uses its own box)"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasTextureArgs>
{
    schema path{.description = "Absolute image path; for source video prefer asset"};
    schema asset{.description = "Video: id of a video or image in the bin (list_assets). Proxies, relink and missing-media reports then work through the bin; a path-based fill keeps working"};
    schema source{.description = "image (default) or video: the text is a window onto the playing video (fill and stroke layers only)"};
    schema videoOffset{.description = "Video: seconds into the file at the text clip's start"};
    schema videoSpeed{.description = "Video: playback speed (default 1)"};
    schema videoLoop{.description = "Video: wrap at the end (default true), else hold the last frame"};
    schema scale{.description = "Scale"};
    schema angle{.description = "Degrees"};
    schema offset{.description = "[x, y] shift as box fractions"};
    schema tile{.description = "Tile (else cover the block)"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasEffectArgs>
{
    schema id{.description = "Shader effect; list_text_effects has each one's params"};
    schema params{.description = "{id: {type, value}} typed params - the type (scalar|color|text) and ids come from list_text_effects; a bare number is NOT accepted here. Scalar params keyframe as layer.<id>.effect.<param>"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasPaintArgs>
{
    schema kind{.description = "Paint source"};
    schema color{.description = "Solid colour, or the tint for texture/effect"};
    schema gradient{.description = "Gradient paint"};
    schema texture{.description = "Texture paint"};
    schema effect{.description = "Shader effect paint"};
};

template <>
struct glz::json_schema<drift::mcp::CanvasStyleLayerArgs>
{
    schema id{.description = "Stable layer id (lowercase); minted when omitted"};
    schema index{.description = "Layer index, when no id (patching one existing layer)"};
    schema kind{.description = "Layer kind"};
    schema enabled{.description = "On/off"};
    schema paint{.description = "What the layer paints"};
    schema opacity{.description = "0..1", .minimum = 0.0, .maximum = 1.0};
    schema blend{.description = "Blend mode"};
    schema offsetX{.description = "px at pixelSize"};
    schema offsetY{.description = "px at pixelSize"};
    schema blur{.description = "Shadow blur / glow radius in px"};
    schema width{.description = "Stroke width / extrude depth / long shadow length, px"};
    schema spread{.description = "Shadow/glow dilation in px"};
    schema strokeAlign{.description = "Where a stroke sits on the outline (default outside on text, inside on shapes)"};
    schema dash{.description = "Stroke dash pattern"};
    schema join{.description = "Stroke corner join (default round)"};
    schema cap{.description = "Stroke end cap, visible on open paths and dashes (default round)"};
    schema miterLimit{.description = "Miter join limit, 1-100 (default 4); lower it to cut off spikes on sharp corners"};
    schema dashOffset{.description = "Dash phase in stroke widths (keyframe for marching ants)"};
    schema sketchLength{.description = "Hand-drawn jitter segment length in px; 0 = off"};
    schema sketchDeviation{.description = "Hand-drawn jitter amount in px"};
    schema sketchSeed{.description = "Jitter seed"};
    schema sketchBoilFrames{.description = "Reseed the jitter every N frames (1-24) for a boiling hand-drawn look; 0 = off"};
    schema knockout{.description = "A fill that punches through the layers beneath (hollow)"};
    schema trimStart{.description = "Stroke write-on start 0..1", .minimum = 0.0, .maximum = 1.0};
    schema trimEnd{.description = "Stroke write-on end 0..1", .minimum = 0.0, .maximum = 1.0};
    schema extrudeSteps{.description = "Extrude copies"};
    schema extrudeAngle{.description = "Extrude direction in degrees"};
    schema extrudeDarken{.description = "How much the far end darkens 0..1", .minimum = 0.0, .maximum = 1.0};
    schema extrudeMode{.description = "long = one swept shadow (width = length)"};
    schema extrudeFade{.description = "Long shadow tail fade 0..1", .minimum = 0.0, .maximum = 1.0};
    schema extrudeColorEnd{.description = "Long shadow tail colour #AARRGGBB"};
    schema scope{.description = "Which words the layer paints (text only)"};
    schema scopeRole{.description = "Word role a role scope paints: 0 base, 1 active, 2-4 emphasis", .minimum = 0.0, .maximum = 4.0};
};

template <>
struct glz::json_schema<drift::mcp::CanvasShapeStyleArgs>
{
    schema kind{.description = "Shape catalog id (circle is an ellipse with a square box); changes the geometry, keeps the layers. \"path\" is a custom outline: on a preset shape it converts it to an editable path, on a path clip it keeps the path; supply `path` to draw one"};
    schema layers{.description = "The whole shading stack, replaced as given; layers[0] is drawn first (back-most). A fresh shape has a fill (id \"fill\") under a stroke (id \"stroke\"). Use `layer` to patch one."};
    schema layer{.description = "Partial patch of one existing layer, addressed by id or index"};
    schema fillKind{.description = "Legacy: none hides the fill layer; solid / linear / radial set its paint"};
    schema fill{.description = "Legacy: fill layer colour #RRGGBB or #AARRGGBB (also the first gradient stop)"};
    schema fillSecondary{.description = "Legacy: gradient end stop colour"};
    schema gradientAngle{.description = "Legacy: degrees; 0 = left to right"};
    schema stroke{.description = "Legacy: stroke layer colour"};
    schema strokeWidth{.description = "Legacy: stroke width px; 0 hides the stroke", .minimum = 0.0, .maximum = 200.0};
    schema strokeStyle{.description = "Legacy: stroke dash pattern; none hides the stroke"};
    schema cornerRadius{.description = "Corner px: native on the rect family, rounds the corners of any other kind", .minimum = 0.0, .maximum = 2000.0};
    schema points{.description = "Point count: star, burst", .minimum = 3.0, .maximum = 60.0};
    schema innerRatio{.description = "Inner radius: star, burst", .minimum = 0.05, .maximum = 0.95};
    schema headSize{.description = "Head size: arrow, double-arrow, block-arrow, chevron; banner notch", .minimum = 0.05, .maximum = 0.9};
    schema thickness{.description = "Shaft thickness: arrow, double-arrow, chevron, curved-arrow, cross", .minimum = 0.05, .maximum = 1.0};
    schema tailX{.description = "Tail x: speech-bubble, speech-bubble-rect, thought-bubble, callout", .minimum = 0.08, .maximum = 0.92};
    schema tailSize{.description = "Tail size: the same four bubbles", .minimum = 0.05, .maximum = 0.5};
    schema sweep{.description = "Angle covered in degrees: pie, arc", .minimum = 1.0, .maximum = 359.0};
    schema path{.description = "A custom outline as an SVG path `d` string (M L C Q A Z, absolute or relative) in the shape's box, 0..1 on both axes with y down, e.g. \"M 0 1 L 0.5 0 L 1 1 Z\". Sets the kind to path, replaces the outline and clears its keys. A sub-path without Z is an open line (give it a stroke; the fill still closes it); the box is refitted to the drawn extent without moving the shape. inspect returns it for path clips"};
    schema fillRule{.description = "Which regions of a path count as inside: nonzero (default) or evenodd (overlaps become holes)"};
};

template <>
struct glz::json_schema<drift::mcp::SetShapeStyleArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema style{.description = "Partial style patch; only supplied keys change. Each geometry knob is read by a subset of shape kinds"};
};

template <>
struct glz::json_schema<drift::mcp::AddShapeLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema kind{.description = "Layer kind"};
    schema at{.description = "Insert index (0 = back-most); omitted = natural position"};
};

template <>
struct glz::json_schema<drift::mcp::SetShapeLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index{.description = "Layer index, when no id. With track and without clip it is also the clip index"};
    schema id{.description = "Layer id"};
    schema layer{.description = "Fields to change"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveShapeLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
};

template <>
struct glz::json_schema<drift::mcp::MoveShapeLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
    schema to{.description = "Destination index"};
};

template <>
struct glz::json_schema<drift::mcp::DuplicateShapeLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipOrientationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema degrees{.description = "Absolute orientation in degrees", .minimum = 0.0, .maximum = 359.0};
};

template <>
struct glz::json_schema<drift::mcp::StabilizeClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema smoothing{.description = "Smoothing window, typical 10-30"};
    schema tripod{.description = "Lock camera translation"};
    schema mode{.description = "bake renders a stabilized bin asset; keyframes write transform keys"};
};

template <>
struct glz::json_schema<drift::mcp::AutoReframeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema aspect{.description = "Target width/height, e.g. 0.5625 for 9:16"};
    schema width{.description = "Target width pixels - only used to derive aspect when aspect is omitted"};
    schema height{.description = "Target height pixels - only used to derive aspect when aspect is omitted"};
    schema mode{.description = "How to pick the crop", .defaultValue = std::string_view("face")};
};


namespace drift::mcp {

namespace {

template <class T>
QString wireName(T value)
{
    const QByteArray json = drift::json::write(value);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

template <class T>
QJsonObject toObject(const T &value)
{
    return QJsonDocument::fromJson(drift::json::write(value)).object();
}

} // namespace

QString toName(CanvasBlendMode value) { return wireName(value); }
QString toName(CanvasFadeCurve value) { return wireName(value); }
QString toName(CanvasFadeEdge value) { return wireName(value); }
QString toName(CanvasAnimWhich value) { return wireName(value); }
QString toName(CanvasAnimEase value) { return wireName(value); }
QString toName(CanvasStyleLayerKind value) { return wireName(value); }
QString toName(CanvasStabilizeMode value) { return wireName(value); }
QString toName(CanvasReframeMode value) { return wireName(value); }
QString toName(CanvasMaskShape value) { return wireName(value); }
QString toName(CanvasMaskCombine value) { return wireName(value); }
QString toName(CanvasMaskFit value) { return wireName(value); }
QString toName(CanvasMaskChannel value) { return wireName(value); }

QVariantMap styleLayerPatch(const CanvasStyleLayerArgs &layer)
{
    return toObject(layer).toVariantMap();
}

QVariantMap shapeStylePatch(const CanvasShapeStyleArgs &style)
{
    return toObject(style).toVariantMap();
}

void addCanvasOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSetTransform>({
        .name = "set_transform",
        .toolbox = "canvas",
        .when = "Position, size, rotate, fade a clip; motion blur",
        .description = "Set canvas transform. Anchor model: positionX/positionY is where the clip's anchor lands on the canvas "
                       "(project px, 0,0 = top-left; default the canvas centre, which is the clip's centre while the anchor is unset); "
                       "scaleX/scaleY (or `scale` for both) resize the clip about its anchor, 1 = its fit size (frameW x frameH, "
                       "read-only in the reply), so scaling never moves positionX/Y; rotation turns about the anchor. "
                       "The reply's `box` {x,y,w,h} is the derived, unrotated on-canvas rect and cannot be written. 3D follows After Effects: "
                       "x right, y down, z AWAY from the viewer (right-handed), and rotations pivot on the anchor point. Omitted fields are "
                       "left unchanged. IMPORTANT: if the property is already animated (1+ keys), or autoKey (record "
                       "keyframes) is on, the write updates the keyframe at the CURRENT PLAYHEAD (or at `at`, timeline "
                       "seconds), or adds one there, instead of setting a constant value; that time must be inside the "
                       "clip, else bad_args and nothing is written. A property with no keys just takes the value. Only "
                       "fields whose value changes are written. Use set_property_keyframes_enabled(false) or remove the "
                       "keys for an unconditional value. Fails bad_args on audio clips and when no "
                       "transform field is supplied.",
    }));
    ops.append(makeOp<&McpDispatcher::opResetTransform>({
        .name = "reset_transform",
        .toolbox = "canvas",
        .when = "Reset a clip's position, size and rotation",
        .description = "Reset position (canvas centre), scale (1), rotation, 3D rotation/position Z/anchor/perspective (and the 3D layer switch), opacity, and flips to defaults. "
                       "Video, image and vector clips return to their own shape fitted and centred on the canvas; other clips fill the canvas.",
    }));
    ops.append(makeOp<&McpDispatcher::opFitClipToFrame>({
        .name = "fit_clip_to_frame",
        .toolbox = "canvas",
        .when = "Scale a clip to fit or fill the canvas",
        .description = "Scale a clip uniformly so its whole frame fits inside the canvas (mode fit, letterbox) or covers it "
                       "(mode fill, crops the overflow), and centre it. Rotation, opacity and flips are untouched. "
                       "If scale or position is already animated (1+ keys), or autoKey (record keyframes) is on, the "
                       "write keys at the playhead; otherwise it sets plain values. Fails bad_args on audio clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetFlip>({
        .name = "set_flip",
        .toolbox = "canvas",
        .when = "Mirror a clip",
        .description = "Set horizontal and/or vertical flip. Omitted axes keep their current value. At least one of "
                       "flipH/flipV is required.",
    }));
    ops.append(makeOp<&McpDispatcher::opGetClipCrop>({
        .name = "get_clip_crop",
        .toolbox = "canvas",
        .when = "Read which part of the source a clip shows",
        .description = "Read a video or image clip's crop. Returns crop: {x, y, w, h} as fractions 0..1 of the "
                       "displayed (rotation-corrected) source, angle (straighten, degrees clockwise), cropped "
                       "false for the full, unturned frame, and, when the "
                       "source size is known, sourceWidth/sourceHeight, the same window in source pixels, and "
                       "covered (true when every point of the window shows picture, false when a straighten "
                       "leaves transparent corners in it). The "
                       "top-level positionX/positionY/scaleX/scaleY/frameW/frameH/box are the clip's canvas placement, not the crop.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipCrop>({
        .name = "set_clip_crop",
        .toolbox = "canvas",
        .when = "Crop a clip to part of its source",
        .description = "Crop a video or image clip to a window of its source, undoable like the inspector's crop. "
                       "units normalized (default) takes fractions 0..1; pixels takes source pixels and needs the "
                       "source size (see get_clip_crop). Omitted fields keep their current value; reset: true "
                       "restores the full, unturned frame. angle straightens: the picture turns clockwise by that "
                       "many degrees about its centre (negative = anticlockwise) and the window is cut from the "
                       "turned picture, so a tilted horizon can be levelled. When angle is given without x/y/w/h, "
                       "the window is refit to stay inside the turned picture: it keeps its centre and aspect and "
                       "shrinks only as much as it must (fit, default true then; false keeps the window as is and "
                       "leaves transparent corners). With an explicit window, fit defaults to false; fit: true "
                       "fits that window. Turning back to 0 does not regrow the window: pass the window or reset. "
                       "Omit angle to keep the current one. "
                       "The window is clamped inside the source. The clip's frame "
                       "(its fit size) follows the new crop's aspect, the way the inspector does it. Does not crop "
                       "the project canvas (apply_canvas_crop). Returns crop as get_clip_crop does.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetBlendMode>({
        .name = "set_blend_mode",
        .toolbox = "canvas",
        .when = "Blend a clip onto the layers below",
        .description = "Set how the clip composites over the layers below it. Unrecognised values silently fall back "
                       "to normal.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetMask>({
        .name = "set_mask",
        .toolbox = "canvas",
        .when = "Show only part of a clip: rectangle, ellipse, freeform, matte",
        .description = "Set the clip's mask. This REPLACES the whole mask — it is not a patch. Every omitted key "
                       "reverts to its default, and omitting `shape` turns the mask off entirely, so read the "
                       "current mask from inspect({clips:true,detail:true}) and send it back with your changes "
                       "merged in. lockAspect is the exception: omitted, the clip's current aspect lock is kept. "
                       "To turn clips themselves into a mask, see use_as_mask and convert_clip_to_mask.",
    }));
    ops.append(makeOp<&McpDispatcher::opUseAsMask>({
        .name = "use_as_mask",
        .toolbox = "canvas",
        .when = "Make clips a live mask over the track below",
        .description = "Use clips as a live mask, as the timeline's Use as mask (nested timeline) does: the clips move "
                       "(with their linked partners) into a new composite timeline, and a mask clip over the same span "
                       "on the first video track below the lowest of them renders that timeline live (its alpha), so "
                       "it masks that track: a title or shape becomes a window onto the footage below. Main timeline "
                       "only. Video, image, text, shape, vector and PDF clips; composites, audio, subtitles, adjustments, 3D "
                       "and procedural clips are refused (type_mismatch), and so are clips with no video track below "
                       "(bad_args). One undo step. Returns {sequence, asset, mask_clip}. open_composite({sequence}) "
                       "edits what the mask shows. To change the mask (mediaChannel alpha|luma, fit, invert), read the "
                       "whole mask from inspect, change the field and send it all back to set_mask: a partial mask "
                       "turns it off. inspect shows sequence on the mask clip's row as sequenceId.",
    }));
    ops.append(makeOp<&McpDispatcher::opConvertClipToMask>({
        .name = "convert_clip_to_mask",
        .toolbox = "canvas",
        .when = "Turn a video or image clip into a matte below",
        .description = "Replace a video or image clip (and its linked audio) with a luma matte over the same span on "
                       "the first video track below it, as the timeline's Convert to mask does: bright areas of the "
                       "picture let the track below show. Refused for a retimed or reversed clip and with no video "
                       "track below (bad_args with the reason), and for other clip kinds (type_mismatch; use_as_mask "
                       "takes titles and shapes). One undo step. Returns {mask_clip}.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetFade>({
        .name = "set_fade",
        .toolbox = "canvas",
        .when = "Fade a clip's audio/video in or out over N seconds",
        .description = "Set fade-in and fade-out lengths in seconds. Omitted ends keep their current value. A fade "
                       "reveals the canvas background (the project background colour or blur), not black. Use "
                       "set_fade_curve to change the fade's shape.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetFadeCurve>({
        .name = "set_fade_curve",
        .toolbox = "canvas",
        .when = "Make a fade linear, smooth, equal-power or custom",
        .description = "Set the shape of this clip's fades, either by preset (`curve`) or by explicit control "
                       "points (`points`, which selects the custom curve). Exactly one of the two is required; when "
                       "both are sent, points wins. Passing points opens and closes a transient curve session and "
                       "closes any fade-curve session already open. `edge` picks the fade-in, the fade-out or both "
                       "(default both); each edge keeps its own curve.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipSpeed>({
        .name = "set_clip_speed",
        .toolbox = "canvas",
        .when = "Play a whole clip faster or slower (ramps: set_speed_curve)",
        .description = "Set a single playback rate for the whole clip (1.0 = normal, 2.0 = double speed), 0.25..100. "
                       "Keeps the timeline duration and scales the source span (srcOut = srcIn + duration × speed); "
                       "the duration only changes when that span would run past the end of the source, where it "
                       "becomes (source end − srcIn) / speed. So an untrimmed clip shrinks to fit when sped up, and "
                       "a trimmed one plays further into its media. Works on video, audio and composite clips (a "
                       "composite plays its nested timeline at that rate); other clips fail bad_args. Clears any "
                       "speed curve — use set_speed_curve for a ramp.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipPreservePitch>({
        .name = "set_clip_preserve_pitch",
        .toolbox = "canvas",
        .when = "Keep a sped-up or slowed clip's audio at its pitch",
        .description = "When on (the default), a video or audio clip played faster or slower is time-stretched so its "
                       "audio keeps its original pitch. Off lets the pitch follow the speed, like a tape played "
                       "faster. Other clips fail bad_args.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipReverse>({
        .name = "set_clip_reverse",
        .toolbox = "canvas",
        .when = "Play a clip backwards",
        .description = "Play the clip backwards. For video this kicks off an async proxy render — poll "
                       "inspect({detail:true}).jobs.reverseRender.{active,progress,status} until active is false before "
                       "exporting, and cancel it with cancel_reverse_render.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipLoop>({
        .name = "set_clip_loop",
        .toolbox = "canvas",
        .when = "Repeat a clip's trimmed range",
        .description = "Loop a video or audio clip: its In/Out range (srcIn..srcOut) repeats for as long as the clip "
                       "runs, so its duration is no longer limited by the source; compact clips then show loop:true. "
                       "Lengthen or shorten it with set_duration; set_trim changes the repeated range and "
                       "keeps the duration. Turning loop off cuts the clip back to one pass of the range from its head. Fails bad_args on "
                       "other clip kinds and on clips with a speed curve.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipEnabled>({
        .name = "set_clip_enabled",
        .toolbox = "canvas",
        .when = "Enable or disable a clip",
        .description = "A disabled clip stays on the timeline (shown striped) but is skipped by preview and export, "
                       "picture and sound; compact clips then show enabled:false. Its linked audio/video partners "
                       "follow, and the change is one undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelReverseRender>({
        .name = "cancel_reverse_render",
        .toolbox = "canvas",
        .when = "Stop reverse proxy",
        .description = "Cancel the in-flight reverse proxy render. Returns ok even when nothing was running; "
                       "confirm with inspect({detail:true}).jobs.reverseRender.active.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetAnimation>({
        .name = "set_animation",
        .toolbox = "canvas",
        .when = "Slide/zoom/pop a clip on entrance or exit",
        .description = "Set the clip's entrance (animIn) or exit (animOut) animation. Only the supplied fields "
                       "change. Animations only move the clip; opacity is the fade (set_fade). Setting kind to fade "
                       "clears the animation and turns on that edge's fade instead.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetShapeStyle>({
        .name = "set_shape_style",
        .toolbox = "canvas",
        .when = "Restyle a shape clip's shading layers or geometry",
        .description = "Patch a shape clip. A shape's look is a shading stack like a caption's (fill / stroke / "
                       "shadow / glow / extrude layers, each solid, gradient, texture or effect painted): replace it "
                       "with `layers`, patch one with `layer`, or use the legacy flat fill/stroke keys, which land on "
                       "the \"fill\" and \"stroke\" layers. Only supplied keys change. Applies to shape clips only — "
                       "silently does nothing on any other clip type. Numeric fields are validated against the ranges "
                       "in the schema, and each geometry knob is read by a subset of shape kinds only. Every layer "
                       "field and geometry knob is keyframable as shape.<key> (see set_keyframe).",
    }));
    ops.append(makeOp<&McpDispatcher::opAddShapeLayer>({
        .name = "add_shape_layer",
        .toolbox = "canvas",
        .when = "Add a fill / stroke / shadow / glow / extrude layer to a shape",
        .description = "Same as add_text_layer, on a shape clip: returns {layerId}; a fresh shape already has layers "
                       "\"fill\" and \"stroke\". Inspect the stack via clip.shapeStyle.layers.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetShapeLayer>({
        .name = "set_shape_layer",
        .toolbox = "canvas",
        .when = "Change one shading layer of a shape",
        .description = "Same as set_text_layer, on a shape clip: partial patch of one layer by id (or index).",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveShapeLayer>({
        .name = "remove_shape_layer",
        .toolbox = "canvas",
        .when = "Delete a shape's shading layer",
        .description = "Remove the layer and any keyframes on it.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveShapeLayer>({
        .name = "move_shape_layer",
        .toolbox = "canvas",
        .when = "Reorder a shape's shading layers",
        .description = "Move the layer to index `to` (0 = back-most, drawn first).",
    }));
    ops.append(makeOp<&McpDispatcher::opDuplicateShapeLayer>({
        .name = "duplicate_shape_layer",
        .toolbox = "canvas",
        .when = "Copy a shape's shading layer in place",
        .description = "Same as duplicate_text_layer, on a shape clip: returns {layerId}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipOrientation>({
        .name = "set_clip_orientation",
        .toolbox = "canvas",
        .when = "Fix a sideways video clip",
        .description = "Set a video clip's absolute orientation (0/90/180/270, snapped to the nearest quarter "
                       "turn) as a lossless decode-time correction; the clip box is re-fitted when the aspect "
                       "flips. inspect detail rows show it as orientation (absolute) and rotationCorrection "
                       "(stored delta). Video clips only — fails type_mismatch otherwise.",
    }));
    ops.append(makeOp<&McpDispatcher::opStabilizeClip>({
        .name = "stabilize_clip",
        .toolbox = "canvas",
        .when = "Stabilise shaky footage",
        .description = "Start a two-pass stabilise on a video clip's source range. bake renders a '<name> (stabilized)' "
                       "bin asset with the clip's audio, points the clip at it and deletes its linked audio clip. "
                       "Re-running always starts from the original video. Async: poll "
                       "inspect({clips:true,detail:true}) for that clip's stabilizing/stabilizeProgress/stabilizeStatus.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelStabilize>({
        .name = "cancel_stabilize",
        .toolbox = "canvas",
        .when = "Stop stabilise job",
        .description = "Cancel an in-flight stabilize_clip. Returns ok even when nothing was running.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveStabilize>({
        .name = "remove_stabilize",
        .toolbox = "canvas",
        .when = "Undo stabilize_clip's keyframes",
        .description = "Restore the rest pose of a clip stabilized in keyframes mode. Errors on a bake: that is a "
                       "bin asset of its own, so point the clip back at the original instead.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAutoReframe>({
        .name = "auto_reframe",
        .toolbox = "canvas",
        .when = "Keep a face in frame",
        .description = "Write positionX/positionY/scaleX/scaleY transform keyframes so the subject stays in frame at the requested aspect. "
                       "Does not crop the project canvas, so a 16:9 timeline can still export a 9:16 deliverable. "
                       "mode face follows list_face_track (run detect_faces first); center is a static centre crop; "
                       "motion is face with heavier smoothing. Returns scale — how much of the source ends up "
                       "across the canvas at the tightest point — plus upscaled:true when that is above 1, which "
                       "means the crop is being blown up past the source's own resolution and will look soft.",
    }));
}

} // namespace drift::mcp
