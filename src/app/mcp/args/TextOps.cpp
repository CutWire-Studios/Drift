#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/TextArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::TextLayerKind>
{
    using enum drift::mcp::TextLayerKind;
    static constexpr auto value = glz::enumerate(fill, stroke, shadow, glow, extrude);
};

template <>
struct glz::meta<drift::mcp::TextAnimSlot>
{
    using enum drift::mcp::TextAnimSlot;
    static constexpr auto value = glz::enumerate(in, out, loop);
};

template <>
struct glz::meta<drift::mcp::TextAnimUnit>
{
    using enum drift::mcp::TextAnimUnit;
    static constexpr auto value = glz::enumerate(block, character, word, line);
};

template <>
struct glz::meta<drift::mcp::TextAnimOrder>
{
    using enum drift::mcp::TextAnimOrder;
    static constexpr auto value = glz::enumerate(forward, backward, centerOut, random);
};

template <>
struct glz::meta<drift::mcp::TextAnimEase>
{
    using enum drift::mcp::TextAnimEase;
    static constexpr auto value = glz::enumerate(linear, easeIn, easeOut, easeInOut, back, bounce, smooth);
};

template <>
struct glz::meta<drift::mcp::TextStyleScope>
{
    using enum drift::mcp::TextStyleScope;
    static constexpr auto value = glz::enumerate(track, project);
};

template <>
struct glz::meta<drift::mcp::InsertTitleTemplateArgs>
{
    using T = drift::mcp::InsertTitleTemplateArgs;
    static constexpr auto modify = glz::object("template", &T::template_);
};

template <>
struct glz::json_schema<drift::mcp::AddTextArgs>
{
    schema text{.description = "Caption"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema preset{.description = "Optional text style pack id from list_text_presets"};
};

template <>
struct glz::json_schema<drift::mcp::InsertTitleTemplateArgs>
{
    schema template_{.description = "Template id from list_title_templates"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema texts{.description = "Replacement copy {field key: text}; unnamed fields keep the placeholder"};
};

template <>
struct glz::json_schema<drift::mcp::SaveTitleTemplateArgs>
{
    schema name{.description = "Template name"};
    schema clips{.description = "Clip ids; default: the selection"};
    schema category{.description = "lower-third, title, chapter, call-to-action, quote, credits, callout or end-card (default: title)"};
};

template <>
struct glz::json_schema<drift::mcp::SetTextArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema text{.description = "New content"};
    schema layoutMode{.description = "Text box sizing: autoSize (the box hugs the text, which never wraps), autoHeight (wraps at the box width) or fixedBox"};
    schema wordRoles{.description = "{word index: role}; role -1 returns the word to the accent rule (text clips)"};
    schema style{.description = "Partial TextStyle patch, free-form: only the keys given change. Keys as in inspect clip.textStyle: "
                              "fontFamily, fontWeight (1-1000), pixelSize (8-800), layers (the whole shading stack, replaced as "
                              "given; layers[0] is back-most), layer (patch one layer, addressed by id or index; paint kinds "
                              "solid, gradient, texture, effect), color (#RRGGBB or #AARRGGBB, edits the front-most fill), "
                              "italic, align (left|center|right), valign (top|center|bottom), lineHeight (0.5-4), letterSpacing, "
                              "textCase (none|upper|lower|title|sentence), wordWrap, pathBend (-100..100), scroll "
                              "(none|rollUp|crawlLeft|crawlRight), scrollEnterOffscreen, scrollExitOffscreen, boxEnabled, "
                              "boxColor, boxPadding, boxPaddingLeft/Top/Right/Bottom, boxBorder (stroke fields), boxRadius, boxFrame, underline*/strikethroughEnabled, wordHighlight, "
                              "accent {rule, n, phase, colorEnabled, color, sizeScale, outline*, highlight}, roles (palette for "
                              "wordRoles), lookId (\"\" clears the look bookkeeping and packId; use apply_text_look to apply "
                              "one), and the legacy fillKind, colorSecondary, gradientAngle, outline*, shadow*, glow*."};
};

template <>
struct glz::json_schema<drift::mcp::ListTextPresetsArgs>
{
    schema q{.description = "Case-insensitive substring over id/label"};
};

template <>
struct glz::json_schema<drift::mcp::ListFontsArgs>
{
    schema q{.description = "Case-insensitive substring over id/label/cat"};
    schema limit{.description = "Max rows", .defaultValue = 100, .minimum = 1.0, .maximum = 2000.0};
};

template <>
struct glz::json_schema<drift::mcp::AddTextLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema kind{.description = "Layer kind"};
    schema at{.description = "Insert index (0 = back-most); omitted = natural position"};
};

template <>
struct glz::json_schema<drift::mcp::SetTextLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index{.description = "Layer index, when no id; also the clip index when the clip is addressed by track"};
    schema id{.description = "Layer id"};
    schema layer{.description = "Fields to change"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveTextLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
};

template <>
struct glz::json_schema<drift::mcp::MoveTextLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
    schema to{.description = "Destination index"};
};

template <>
struct glz::json_schema<drift::mcp::DuplicateTextLayerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema id{.description = "Layer id"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyTextLookArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema look{.description = "Look id from list_text_looks"};
    schema params{.description = "Param overrides {id: value}"};
};

template <>
struct glz::json_schema<drift::mcp::ListTextAnimationsArgs>
{
    schema which{.description = "Slot to list for (default all)"};
    schema q{.description = "Filter by id/label substring"};
};

template <>
struct glz::json_schema<drift::mcp::SetTextAnimationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema which{.description = "Slot"};
    schema preset{.description = "Preset id, or none"};
    schema params{.description = "Preset params {id: value}"};
    schema duration{.description = "Seconds per unit", .minimum = 0.0, .maximum = 10.0};
    schema stagger{.description = "Seconds between units", .minimum = 0.0, .maximum = 2.0};
    schema unit{.description = "Unit"};
    schema order{.description = "Order"};
    schema ease{.description = "Ease"};
    schema period{.description = "Loop period seconds", .minimum = 0.0, .maximum = 60.0};
    schema amount{.description = "Loop strength shortcut, for presets with an amount param"};
    schema delay{.description = "Seconds", .minimum = 0.0, .maximum = 10.0};
    schema durationOverride{.description = "Seconds: total motion length overriding the preset's timing; 0 = preset default", .minimum = 0.0, .maximum = 60.0};
    schema keepControls{.description = "When switching preset, keep duration/stagger/unit/order/ease/period/amount"};
    schema enabled{.description = "On/off"};
    schema animators{.description = "Inline animator tree (expert)"};
};

template <>
struct glz::json_schema<drift::mcp::ClearTextAnimationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema which{.description = "Slot"};
};

template <>
struct glz::json_schema<drift::mcp::ImportTextAnimationArgs>
{
    schema path{.description = "Absolute path to a .json / .lottie / .drifttextanim file"};
    schema which{.description = "Slot to file it under (default: guessed from the motion)"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyTextStyleToAllArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema scope{.description = "track (default) or project", .defaultValue = std::string_view("track")};
};

template <>
struct glz::json_schema<drift::mcp::SetTextScriptArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema script{.description = "Lua source returning a string, a number or a list of strings"};
    schema preset{.description = "Preset id from list_text_scripts (used instead of script)"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyTextPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema preset{.description = "Preset id from list_text_presets"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyUserTextPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema preset{.description = "Preset id from list_user_text_presets"};
};

template <>
struct glz::json_schema<drift::mcp::UpdateTextPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema scope{.description = "matching (default), preset, or all"};
};

template <>
struct glz::json_schema<drift::mcp::ApplySavedTextPresetArgs>
{
    schema preset{.description = "Saved preset id from list_user_text_presets"};
    schema skipLocalChanges{.description = "Skip elements with local style edits (default true)"};
};

template <>
struct glz::json_schema<drift::mcp::RefreshTextStyleArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema resetLocalChanges{.description = "Discard local style edits and apply the latest saved style (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::SaveTextPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema label{.description = "Preset name"};
};

template <>
struct glz::json_schema<drift::mcp::RenameUserTextPresetArgs>
{
    schema preset{.description = "user: id from list_user_text_presets"};
    schema label{.description = "New name"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteUserTextPresetArgs>
{
    schema preset{.description = "user: id from list_user_text_presets"};
};

template <>
struct glz::json_schema<drift::mcp::ExportUserTextPresetArgs>
{
    schema preset{.description = "user: id from list_user_text_presets"};
    schema path{.description = "Absolute destination path"};
};

template <>
struct glz::json_schema<drift::mcp::ImportUserTextPresetArgs>
{
    schema path{.description = "Absolute path to the file"};
};

template <>
struct glz::json_schema<drift::mcp::RenameTextAnimationPresetArgs>
{
    schema preset{.description = "user: id from list_text_animations"};
    schema label{.description = "New name"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteTextAnimationPresetArgs>
{
    schema preset{.description = "user: id from list_text_animations"};
};

template <>
struct glz::json_schema<drift::mcp::ExportTextAnimationPresetArgs>
{
    schema preset{.description = "user: id from list_text_animations"};
    schema path{.description = "Absolute destination path"};
};

template <>
struct glz::json_schema<drift::mcp::ListGradientPresetsArgs>
{
    schema q{.description = "Case-insensitive substring over id/label"};
};

namespace drift::mcp {

void addTextOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opAddText>({
        .name = "add_text",
        .toolbox = "text",
        .when = "Put a title or caption on the timeline",
        .description = "Add a text clip and return the new clip's id. It takes a text lane that is free at `at`, "
                       "making one when every lane is busy there, so repeated calls at the same time stack up "
                       "instead of being pushed along one lane. The reply carries requested and placed, plus "
                       "reason:\"occupied\" if they differ. Empty text becomes \"Text\".",
    }));
    ops.append(makeOp<&McpDispatcher::opListTitleTemplates>({
        .name = "list_title_templates",
        .toolbox = "text",
        .when = "Ready-made titles and lower thirds",
        .description = "Returns {templates:[{id, label, category, duration, fields:[{key, label, text}]}]}. "
                       "fields are the editable text; pass their keys as `texts` to insert_title_template.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opInsertTitleTemplate>({
        .name = "insert_title_template",
        .toolbox = "text",
        .when = "Drop a multi-element title or lower third on the timeline",
        .description = "Place a template's text and shape clips at `at` (default: playhead) on free tracks above the "
                       "video, loosely linked. They stay ordinary clips: edit with set_text, or pass `texts` "
                       "{field key: text}. One undo step. Returns {clips, start, duration, text_clip}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveTitleTemplate>({
        .name = "save_title_template",
        .toolbox = "text",
        .when = "Save clips as a title template",
        .description = "Turn the given clips (default: the selection) into a template in the user folder, the reverse "
                       "of insert_title_template: boxes, sizes, fonts, colours, timing relative to the earliest clip, "
                       "and preset in/out/loop animations. Gradients, keyframes, rotation and inline animators are "
                       "not kept. Each text clip becomes a field keyed by its name. Returns {id, label, elements}; "
                       "the template appears in list_title_templates.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetText>({
        .name = "set_text",
        .toolbox = "text",
        .when = "Change caption copy or style",
        .description = "Set text content and/or a partial style patch. Only supplied style keys change; omitted "
                       "ones keep their current value. wordRoles gives single words of a text clip a role from the "
                       "style's palette (style.roles: 0 base, 1 active, 2-4 emphasis), so one title can mix looks. "
                       "A subtitle clip takes the style keys but not text: its words live in cues, so text on one "
                       "fails type_mismatch — use upsert_subtitle_cue or set_subtitle_cues. "
                       "style.animation follows set_text_animation: changing a control the preset locks fails bad_args.",
    }));
    ops.append(makeOp<&McpDispatcher::opListTextPresets>({
        .name = "list_text_presets",
        .toolbox = "text",
        .when = "Text style packs",
        .description = "Returns {presets:[{id, label, sampleText, font, accent?, anim:{in?, out?, loop?}, effects?}], n} "
                       "— accent is the word-accent rule of caption packs, anim the pack's animation preset ids, effects the clip effect ids it adds. "
                       "Use id as the preset argument to add_text or apply_text_preset. q also matches font and "
                       "accent.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListFonts>({
        .name = "list_fonts",
        .toolbox = "text",
        .when = "Find a font family for set_text style.fontFamily",
        .description = "Returns {fonts:[{id, label, cat}], n} for fonts available on this machine. label is the "
                       "family name — use it as style.fontFamily in set_text.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddTextLayer>({
        .name = "add_text_layer",
        .toolbox = "text",
        .when = "Add a fill / stroke / shadow / glow / extrude layer to a caption",
        .description = "Append a shading layer to the clip's text look, at its natural place in the stack "
                       "(shadows behind, strokes under the fills, fills on top) unless `at` is given. Returns "
                       "{layerId}. Adjust it with set_text_layer; inspect the stack via clip.textStyle.layers. Also "
                       "accepts a shape clip (its stack is clip.shapeStyle.layers); add_shape_layer is the same tool.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTextLayer>({
        .name = "set_text_layer",
        .toolbox = "text",
        .when = "Change one shading layer of a caption or shape",
        .description = "Partial patch of one layer by id (or index). Nested objects (paint, paint.gradient, "
                       "paint.effect) merge key by key. Paint kinds: solid, gradient (multi-stop, animatable "
                       "offset, offsetSpeed for a moving gradient, space block|line|word|glyph|accentRun), "
                       "texture (image path), effect (shine, shimmer, neon-pulse, glitch, chrome, dissolve). "
                       "Strokes take strokeAlign center|outside|inside, a dash pattern with dashOffset, trimStart/"
                       "trimEnd for a write-on, and sketchLength/sketchDeviation for a hand-drawn wobble. "
                       "set_shape_layer is the same tool.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveTextLayer>({
        .name = "remove_text_layer",
        .toolbox = "text",
        .when = "Delete a shading layer",
        .description = "Remove the layer and any keyframes on it. Works on text and shape clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveTextLayer>({
        .name = "move_text_layer",
        .toolbox = "text",
        .when = "Reorder shading layers",
        .description = "Move the layer to index `to` (0 = back-most, drawn first). Works on text and shape clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opListTextLooks>({
        .name = "list_text_looks",
        .toolbox = "text",
        .when = "One-click text looks",
        .description = "Returns {looks:[{id, label, params:[{id,type,label,default,min,max}]}]}: Plain, Shadow, "
                       "Lift, Hollow, Splice, Outline, Echo, Glitch, Neon, Background, Curve, Gradient, Shine, "
                       "Chrome, Holographic. apply_text_look rewrites the layer stack from one.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opApplyTextLook>({
        .name = "apply_text_look",
        .toolbox = "text",
        .when = "Give a caption a look (Neon, Shadow, Gradient…)",
        .description = "Rewrite the clip's shading stack from the look's recipe and its params. The style keeps "
                       "the look id: re-applying the SAME look with params adjusts just those params (the rest "
                       "stay as they are), a different look starts from its defaults. Editing a layer by hand "
                       "detaches the look. Clears packId. Fails type_mismatch on a non-text clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opListTextAnimations>({
        .name = "list_text_animations",
        .toolbox = "text",
        .when = "In / Out / Loop text animation presets",
        .description = "Returns {presets:[{id, label, category, slots:[in|out|loop], sampleText, params:[…], "
                       "flags:{unitLocked, orderLocked, easeLocked, durationLocked, mirrorForOut, mode}, builtIn, "
                       "order}]}. `which` filters to one slot. Every In/Out preset takes duration, stagger, unit "
                       "(block|character|word|line), order and ease plus its own params, except the controls its "
                       "flags lock; Loop presets take period and amount. Categories: basic, character, word, "
                       "kinetic, light, colour, hold, imported (user: ids from import_text_animation), shader. A shader "
                       "entry (id \"anim:<packageId>\", flag shader:true, glyphAware:true when it reads the glyph "
                       "index) is a GLSL animation package, the same kind list_animations shows plus loop-direction "
                       "ones: it takes duration + ease (In/Out) or period (Loop) and its own params, and ignores "
                       "unit, stagger and order.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetTextAnimation>({
        .name = "set_text_animation",
        .toolbox = "text",
        .when = "Animate a caption in, out, or while on screen",
        .description = "Set one of the three animation slots. `preset` picks a preset (a different id resets the "
                       "params to its defaults unless keepControls is true; \"none\" clears). `duration`, "
                       "`stagger`, `unit`, `order`, `ease` and `params` then fine-tune it — check the preset's "
                       "flags from list_text_animations first: changing a control the preset locks (unitLocked, "
                       "orderLocked, easeLocked, staggerLocked, durationLocked) fails bad_args. `animators` installs an inline AE-style animator tree "
                       "instead of a preset (expert). Loop slots take `period` (0 = one pass over the whole clip: "
                       "hold motion like tracking-drift) and `amount`. `preset` may be an \"anim:<packageId>\" GLSL "
                       "package from list_text_animations. Fails type_mismatch on a non-text clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearTextAnimation>({
        .name = "clear_text_animation",
        .toolbox = "text",
        .when = "Remove a caption's in/out/loop animation",
        .description = "Empties the slot.",
    }));
    ops.append(makeOp<&McpDispatcher::opImportTextAnimation>({
        .name = "import_text_animation",
        .toolbox = "text",
        .when = "Import an After Effects / Lottie text animation as a preset",
        .description = "Reads a Lottie JSON (or .lottie) whose text layer carries animators, or a Drift preset "
                       "file, and saves it as a user preset in the given slot's Imported category. Returns {id, "
                       "unsupported:[…]} — the list says what the importer had to drop (expressions, 3D rotation…).",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyTextStyleToAll>({
        .name = "apply_text_style_to_all",
        .toolbox = "text",
        .when = "Copy a caption's style to every other subtitle clip",
        .description = "Copies this clip's style (layers, look, animation; not its keyframes) to every other "
                       "SUBTITLE clip on its track, or in the project with scope project — title (text) clips "
                       "are left alone. Returns {changed}.",
    }));
    ops.append(makeOp<&McpDispatcher::opListTextScripts>({
        .name = "list_text_scripts",
        .toolbox = "text",
        .when = "See the built-in text script presets",
        .description = "Returns {presets:[{id, name, script}]}: timecode burn-in (timeline or source), frame counter, number "
                       "ticker, stopwatch, date and clock, percentage loader. A script is Lua that returns the text for the "
                       "frame: it reads ctx (time, timeline, duration, progress, frame, timelineFrame, fps, width, height, "
                       "project, clip, source (seconds of the video under it, nil when none), now {year, month, day, hour, "
                       "min, sec, wday}) and the helpers timecode(seconds, fps), lerp, clamp, ease(name, t), pad(n, width), "
                       "commas(n). It runs in the procedural sandbox: no files, os, clock or random, and a 60 ms limit.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetTextScript>({
        .name = "set_text_script",
        .toolbox = "text",
        .when = "Make a text clip's content a Lua script",
        .description = "Replace a text clip's words with the result of a script evaluated for every frame (timecode, "
                       "counters, tickers, clocks), styled like any text. Pass script, or preset from list_text_scripts; an "
                       "empty script switches scripting off. Returns {ok, text, error?}: text is what the script says at the "
                       "playhead (or the clip start), error the Lua message when it fails (the clip then draws nothing).",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyTextPreset>({
        .name = "apply_text_preset",
        .toolbox = "text",
        .when = "Restyle an existing title",
        .description = "Apply a text style pack (builtin from list_text_presets, or a user: id from "
                       "list_user_text_presets) to a text or subtitle clip. Replaces the whole style — font, "
                       "layers AND the in/out/loop animation slots — and records it as packId. A pack with an effects "
                       "list also adds those clip effects (marked as from the style); applying another pack swaps "
                       "only those and keeps effects you added. An effect that is not installed is kept, and "
                       "and shows once it is installed. Unknown id fails "
                       "not_found; a non-text clip fails type_mismatch.",
    }));
    ops.append(makeOp<&McpDispatcher::opListUserTextPresets>({
        .name = "list_user_text_presets",
        .toolbox = "text",
        .when = "User-saved text styles",
        .description = "Returns {presets:[{id, label}]}. Apply with apply_user_text_preset.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opApplyUserTextPreset>({
        .name = "apply_user_text_preset",
        .toolbox = "text",
        .when = "Apply a saved text style",
        .description = "Apply a user-saved text style from list_user_text_presets.",
    }));
    ops.append(makeOp<&McpDispatcher::opUpdateTextPreset>({
        .name = "update_text_preset",
        .toolbox = "text",
        .when = "Update an existing saved text style",
        .description = "Update the source user preset from this clip. Matching skips local edits on other references; preset updates only the library; all also updates locally modified references.",
    }));
    ops.append(makeOp<&McpDispatcher::opApplySavedTextPreset>({
        .name = "apply_saved_text_preset",
        .toolbox = "text",
        .when = "Refresh text elements referencing a saved style",
        .description = "Apply the latest saved style to text elements that reference it in the current project. Local style edits are skipped by default.",
    }));

    ops.append(makeOp<&McpDispatcher::opRefreshTextStyle>({
        .name = "refresh_text_style",
        .toolbox = "text",
        .when = "Update or reset one text element to its saved style",
        .description = "Update one text element to the latest version of its referenced style, with an explicit option to reset local edits.",
    }));

    ops.append(makeOp<&McpDispatcher::opSaveTextPreset>({
        .name = "save_text_preset",
        .toolbox = "text",
        .when = "Save this clip's text style",
        .description = "Save the clip's current text style as a user preset. Returns {id, label}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameUserTextPreset>({
        .name = "rename_user_text_preset",
        .toolbox = "text",
        .when = "Rename a saved text style",
        .description = "Rename a user text preset. Not a project edit, so not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteUserTextPreset>({
        .name = "delete_user_text_preset",
        .toolbox = "text",
        .when = "Delete a saved text style",
        .description = "Delete a user text preset from disk. Clips that used it keep their style. Not undoable.",
        .destructive = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportUserTextPreset>({
        .name = "export_user_text_preset",
        .toolbox = "text",
        .when = "Write a saved text style to a file",
        .description = "Export a user text preset as a .drifttext JSON file. Returns {path}.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opImportUserTextPreset>({
        .name = "import_user_text_preset",
        .toolbox = "text",
        .when = "Load a text style file as a user preset",
        .description = "Import a .drifttext file exported by export_user_text_preset. Returns {id, label}. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameTextAnimationPreset>({
        .name = "rename_text_animation_preset",
        .toolbox = "text",
        .when = "Rename an imported animation preset",
        .description = "Rename a user: animation preset from import_text_animation. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteTextAnimationPreset>({
        .name = "delete_text_animation_preset",
        .toolbox = "text",
        .when = "Delete an imported animation preset",
        .description = "Delete a user: animation preset from disk. Slots that use it fall back to no motion. Not undoable.",
        .destructive = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportTextAnimationPreset>({
        .name = "export_text_animation_preset",
        .toolbox = "text",
        .when = "Write an imported animation preset to a file",
        .description = "Export a user: animation preset as a .drifttextanim JSON file. Returns {path}.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListGradientPresets>({
        .name = "list_gradient_presets",
        .toolbox = "text",
        .when = "Ready-made gradient stop sets",
        .description = "Returns {presets:[{id, label, kind, angle, stops:[{pos, color}]}], n}: sunset, ocean, "
                       "candy, gold, chrome, rainbow, fire, ice, mono, holo, mint, berry. Copy stops/kind/angle "
                       "into a layer's paint.gradient (set_text_layer / set_shape_layer), or pass the id as the "
                       "gradient look's preset param.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListTextEffects>({
        .name = "list_text_effects",
        .toolbox = "text",
        .when = "Shader effects a fill can be painted with",
        .description = "Returns {effects:[{id, label, params:[{id, type, label, default, min, max, options?}]}], "
                       "n}: shine, shimmer, neon-pulse, glitch, chrome, dissolve. Use as paint:{kind:\"effect\", "
                       "effect:{id, params:{<id>:{type, value}}}} on a text or shape layer; scalar params keyframe "
                       "as layer.<layerId>.effect.<param>.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDuplicateTextLayer>({
        .name = "duplicate_text_layer",
        .toolbox = "text",
        .when = "Copy a shading layer in place",
        .description = "Insert a copy of the layer right above it. Returns {layerId}. Works on text and shape "
                       "clips; duplicate_shape_layer is the same tool.",
    }));
}

} // namespace drift::mcp
