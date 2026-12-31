#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/EffectsArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::EffectPackageKind>
{
    using enum drift::mcp::EffectPackageKind;
    static constexpr auto value = glz::enumerate("effect", effect, "transition", transition, "animation", animation,
                                                 "audio_effect", audio_effect);
};

template <>
struct glz::meta<drift::mcp::ApplyEffectTemplateArgs>
{
    using T = drift::mcp::ApplyEffectTemplateArgs;
    static constexpr auto modify = glz::object("template", &T::template_);
};

namespace {

constexpr std::string_view kEffectClipDesc =
    "Clip UUID from inspect({clips:true}) — required: on effect ops `index` is the effect's stack position, "
    "not the clip's";
constexpr std::string_view kEffectIndexDesc =
    "0-based position in this clip's effect stack — NOT a catalog id. Read the stack from "
    "inspect({clips:true,detail:true}), or use the effectIndex returned by add_effect/add_audio_effect.";
constexpr std::string_view kTransitionIdDesc =
    "Transition id returned by add_transition, or from inspect({clips:true,detail:true}) under "
    "tracks[].transitions. Unique within a track only.";
constexpr std::string_view kCatalogCatDesc = "Category name from the default reply";
constexpr std::string_view kCatalogQDesc = "Case-insensitive substring over id/label/cat";
constexpr std::string_view kPresetDesc = "Preset id from list_user_effect_presets";
constexpr std::string_view kKindDesc = "Which catalog the package belongs to";

} // namespace

template <>
struct glz::json_schema<drift::mcp::ListEffectsArgs>
{
    schema id{.description = "One effect id (aliases such as adjust_contrast resolve)"};
    schema cat{.description = kCatalogCatDesc};
    schema q{.description = kCatalogQDesc};
    schema limit{.description = "Max rows for q", .defaultValue = int64_t(50), .minimum = 1, .maximum = 500};
};

template <>
struct glz::json_schema<drift::mcp::ListAudioEffectsArgs>
{
    schema id{.description = "One audio effect id"};
    schema cat{.description = kCatalogCatDesc};
    schema q{.description = kCatalogQDesc};
    schema limit{.description = "Max rows for q", .defaultValue = int64_t(50), .minimum = 1, .maximum = 500};
};

template <>
struct glz::json_schema<drift::mcp::ListTransitionsArgs>
{
    schema id{.description = "One transition id"};
    schema cat{.description = kCatalogCatDesc};
    schema q{.description = kCatalogQDesc};
    schema limit{.description = "Max rows for q", .defaultValue = int64_t(50), .minimum = 1, .maximum = 500};
};

template <>
struct glz::json_schema<drift::mcp::ListAnimationsArgs>
{
    schema id{.description = "One animation id"};
    schema q{.description = "Case-insensitive substring over id/name/category"};
};

template <>
struct glz::json_schema<drift::mcp::AddEffectArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema effect{.description = "Effect catalog id from list_effects"};
};

template <>
struct glz::json_schema<drift::mcp::AddAdjustmentLayerArgs>
{
    schema effect{.description = "Effect catalog id from list_effects; omitted = an empty layer for add_effect"};
    schema at{.description = "Start in seconds (default: the playhead)", .minimum = 0.0};
    schema dur{.description = "Duration in seconds (default: that of a still image)", .exclusiveMinimum = 0.0};
    schema track{.description = "An existing standalone adjustment track with room there; omitted = the first one free then, else a new track on top"};
    schema name{.description = "Name for the layer"};
};

template <>
struct glz::json_schema<drift::mcp::CopyEffectsArgs>
{
    schema from{.description = "Source clip id"};
    schema to{.description = "Target clip ids"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveEffectArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc};
};

template <>
struct glz::json_schema<drift::mcp::RemoveAllEffectsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema masks{.description = "Also remove the clip's masks. Default false", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::SetEffectParamArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc};
    schema key{.description = "Parameter key from the effect's params in list_effects"};
    schema value{.description = "Value (booleans as 0/1; a clip id for clip params); range from list_effects({id})"};
};

template <>
struct glz::json_schema<drift::mcp::AddAudioEffectArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema effect{.description = "Audio effect catalog id from list_audio_effects"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveAudioEffectArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc};
};

template <>
struct glz::json_schema<drift::mcp::SetAudioEffectParamArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc};
    schema key{.description = "Parameter key from list_audio_effects"};
    schema value{.description = "Value (booleans as 0/1); range from list_audio_effects({id})"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyAudioEffectPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema effect_index{.description = "Position in the clip's audio effect stack", .minimum = 0};
    schema preset{.description = "Preset id from the effect's presets in list_audio_effects({id})"};
};

template <>
struct glz::json_schema<drift::mcp::AssistEqualizerArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema effect_index{.description = "Position in the clip's audio effect stack", .minimum = 0};
    schema goal{.description = "reduce_mud or add_clarity"};
};

template <>
struct glz::json_schema<drift::mcp::SyncAudioEffectTempoArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema effect_index{.description = "Position in the clip's audio effect stack", .minimum = 0};
    schema key{.description = "A parameter flagged tempoSync in list_audio_effects({id})"};
    schema division{.description = "1/4, 1/8, 1/8d (dotted) or 1/8t (triplet) of a beat; 1/N also works"};
};

template <>
struct glz::json_schema<drift::mcp::SetAudioChainArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema bypass{.description = "Bypass (true) or re-enable (false) the whole audio effect chain"};
    schema ring{.description = "Let reverb and echo tails continue after the clip ends"};
    schema swap_ab{.description = "true swaps the chain with its other A/B slot (session only, a copy on first use)"};
};

template <>
struct glz::json_schema<drift::mcp::SaveAudioChainArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema label{.description = "Chain name"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyAudioChainArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema preset{.description = kPresetDesc};
};

template <>
struct glz::json_schema<drift::mcp::AddTransitionArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema kind{.description = "Transition id from list_transitions; an unknown id fails not_found with the nearest ids",
                .defaultValue = std::string_view("crossfade")};
    schema duration{.description = "Seconds (ignored when clips already overlap)"};
    schema linked_audio{.description = "Mirror onto the clips' linked audio", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::RemoveTransitionArgs>
{
    schema track{.description = "Track index", .minimum = 0};
    schema id{.description = kTransitionIdDesc};
};

template <>
struct glz::json_schema<drift::mcp::SetEffectEnabledArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc, .minimum = 0};
    schema effect{.description = "The effect: stack position, or catalog id from list_effects"};
    schema enabled{.description = "Enabled"};
};

template <>
struct glz::json_schema<drift::mcp::MoveEffectArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema from{.description = kEffectIndexDesc, .minimum = 0};
    schema to{.description = "Destination stack position", .minimum = 0};
};

template <>
struct glz::json_schema<drift::mcp::SetEffectColorParamArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc, .minimum = 0};
    schema key{.description = "Parameter key from list_effects"};
    schema value{.description = "Color #RRGGBB; alpha is not carried, effect colours bind as vec3"};
};

template <>
struct glz::json_schema<drift::mcp::SetAudioEffectEnabledArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc, .minimum = 0};
    schema enabled{.description = "Enabled"};
};

template <>
struct glz::json_schema<drift::mcp::MoveAudioEffectArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema from{.description = kEffectIndexDesc, .minimum = 0};
    schema to{.description = "Destination stack position", .minimum = 0};
};

template <>
struct glz::json_schema<drift::mcp::ApplyEffectTemplateArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema template_{.description = "Template id from list_effect_templates"};
};

template <>
struct glz::json_schema<drift::mcp::SetTransitionKindArgs>
{
    schema track{.description = "Track index the transition lives on", .minimum = 0};
    schema id{.description = kTransitionIdDesc};
    schema kind{.description = "Transition id from list_transitions"};
};

template <>
struct glz::json_schema<drift::mcp::SetTransitionDurationArgs>
{
    schema track{.description = "Track index", .minimum = 0};
    schema id{.description = kTransitionIdDesc};
    schema duration{.description = "Seconds"};
};

template <>
struct glz::json_schema<drift::mcp::SetTransitionParamArgs>
{
    schema track{.description = "Track index", .minimum = 0};
    schema id{.description = kTransitionIdDesc};
    schema key{.description = "Param key from list_transitions"};
    schema value{.description = "Value"};
};

template <>
struct glz::json_schema<drift::mcp::CopyClipEffectsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::PasteClipEffectsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::SetEffectStringParamArgs>
{
    schema clip{.description = kEffectClipDesc};
    schema index{.description = kEffectIndexDesc};
    schema key{.description = "Parameter key from list_effects"};
    schema value{.description = "Absolute path, file:// URL, or string value"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyEffectPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema preset{.description = kPresetDesc};
};

template <>
struct glz::json_schema<drift::mcp::SaveEffectPresetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema label{.description = "Preset name"};
    schema effect_index{.description = kEffectIndexDesc};
    schema audio{.description = "effect_index is in the audio effect stack"};
};

template <>
struct glz::json_schema<drift::mcp::RenameEffectPresetArgs>
{
    schema preset{.description = kPresetDesc};
    schema label{.description = "New name"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteEffectPresetArgs>
{
    schema preset{.description = kPresetDesc};
};

template <>
struct glz::json_schema<drift::mcp::ExportEffectPresetArgs>
{
    schema preset{.description = kPresetDesc};
    schema path{.description = "Absolute destination path"};
};

template <>
struct glz::json_schema<drift::mcp::ImportEffectPresetArgs>
{
    schema path{.description = "Absolute path to the file"};
};

template <>
struct glz::json_schema<drift::mcp::EffectAuthoringGuideArgs>
{
    schema kind{.description = kKindDesc};
};

template <>
struct glz::json_schema<drift::mcp::CreateEffectArgs>
{
    schema kind{.description = kKindDesc};
    schema slug{.description = "a-z, 0-9, _ (max 48); the id becomes user.<slug>"};
    schema manifest{.description = "effect.json / transition.json / audio-effect.json body; id is set for you"};
    schema files{.description = "{\"main.frag\": \"<GLSL>\"} — .frag/.glsl sources named by the pipeline"};
    schema binary_files{.description = "{\"name.png\": \"<base64>\"} — static textures, thumbnail.png"};
};

template <>
struct glz::json_schema<drift::mcp::UpdateEffectArgs>
{
    schema kind{.description = kKindDesc};
    schema id{.description = "Existing user effect id"};
    schema manifest{.description = "Full manifest body"};
    schema files{.description = "All shader sources; the package is replaced, not merged"};
    schema binary_files{.description = "{\"name.png\": \"<base64>\"}"};
};

template <>
struct glz::json_schema<drift::mcp::GetEffectSourceArgs>
{
    schema kind{.description = kKindDesc};
    schema id{.description = "Id from list_effects / list_transitions / list_audio_effects"};
};

template <>
struct glz::json_schema<drift::mcp::ImportEffectArgs>
{
    schema path{.description = "Absolute path to the .driftfx file"};
    schema overwrite{.description = "Replace an installed package with the same folder"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteEffectArgs>
{
    schema kind{.description = kKindDesc};
    schema id{.description = "User effect id"};
    schema force{.description = "Delete even if the project uses it"};
};

template <>
struct glz::json_schema<drift::mcp::ExportEffectArgs>
{
    schema kind{.description = kKindDesc};
    schema id{.description = "User effect id"};
    schema path{.description = "Absolute .driftfx output path (optional)"};
    schema author{.description = "Shown in the import dialog"};
    schema description{.description = "Shown in the import dialog"};
};

namespace drift::mcp {

QString toName(EffectPackageKind value)
{
    const QByteArray json = drift::json::write(value);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

void addEffectsOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opListEffects>({
        .name = "list_effects",
        .toolbox = "effects",
        .when = "See available video effects",
        .description = "The installable catalog, not what is on a clip. Default reply is compact: "
                       "{cats:{<cat>:[{id, label}…]}, n}. Pass id for one effect with its params "
                       "[{key, type, default, min, max, bool, options}] (options names what an enum's 0..max mean), "
                       "cat for a whole category with params, or q for a "
                       "substring match (params included when ≤5 hits). Use id with add_effect and param keys with "
                       "set_effect_param. To see a clip's current stack use inspect({clips:true,detail:true}).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListAudioEffects>({
        .name = "list_audio_effects",
        .toolbox = "effects",
        .when = "See available audio effects",
        .description = "The installable catalog, not what is on a clip. Same shape and modes as list_effects: "
                       "compact {cats, n} by default; id, cat or q for params. Use id with add_audio_effect.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListTransitions>({
        .name = "list_transitions",
        .toolbox = "effects",
        .when = "See available transitions",
        .description = "Same shape and modes as list_effects: compact {cats, n} by default; id, cat or q for "
                       "params. Pass the id as `kind` to add_transition (default crossfade).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListAnimations>({
        .name = "list_animations",
        .toolbox = "effects",
        .when = "See shader-based in/out animation packages",
        .description = "Lists installed animation packages (bundled, add-ons and your own): {animations:[{id, "
                       "displayName, category, directions, defaultDurationMs}], n}. Pass the id as `kind` to "
                       "set_animation; built-in kinds (slideUp, pop, …) are not listed here. Loop-only packages "
                       "are for text slots and appear in list_text_animations instead.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddEffect>({
        .name = "add_effect",
        .toolbox = "effects",
        .when = "Put a video effect on a clip",
        .description = "Append a video effect to the end of the clip's stack. Returns effectIndex — its stack "
                       "position, which is what every other effect op takes as index (the reply's own index is "
                       "the clip's position on its track). Ids are matched case-insensitively with '.' and "
                       "'_' interchangeable; an unknown id fails not_found with the nearest ids. The stack is "
                       "stored on an adjustment clip linked to the target (created on its own lane the first "
                       "time, and reported as host:{track,index,clip}); keep addressing the original clip in "
                       "every effect op, and expect that extra lane in inspect.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddAdjustmentLayer>({
        .name = "add_adjustment_layer",
        .toolbox = "effects",
        .when = "Put an effect on the whole canvas, over every track below",
        .description = "Add a standalone adjustment layer: its effects run on everything composited on the tracks "
                       "below it, over the whole canvas, where a clip's own effects stop at the clip's frame. "
                       "Returns the layer's id, track and index, and effectIndex when `effect` is given. Stack more "
                       "with add_effect on that id, and time it like any clip. Effects that read one clip's face, "
                       "depth or masks fail bad_args. A reused adjustment track may sit below some tracks, which it "
                       "then leaves alone: check the returned track (0 = top).",
    }));
    ops.append(makeOp<&McpDispatcher::opCopyEffects>({
        .name = "copy_effects",
        .toolbox = "effects",
        .when = "Give other clips the same grade",
        .description = "Copy a clip's whole effect stack (video and audio effects, with their keyframes rescaled "
                       "to each target's length) onto other clips, appended after any effects they already have, "
                       "in one undo step. Audio effects only land on clips with audio. Clears nothing: remove a "
                       "target's effects first for a replacement. Repeated target ids count once. "
                       "Fails before anything is changed: not_found when the source has no effects or a target "
                       "id is unknown, bad_args for an adjustment target or an effect the target's track can't take. Returns to:[{id, effects, "
                       "audioEffects}] with what each target actually received, and not_installed:[ids] for "
                       "copied effects whose addon is missing.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveEffect>({
        .name = "remove_effect",
        .toolbox = "effects",
        .when = "Remove a video effect",
        .description = "Remove a video effect by stack index. Later effects shift down one position.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveAllEffects>({
        .name = "remove_all_effects",
        .toolbox = "effects",
        .when = "Strip every effect from a clip",
        .description = "Remove all of a clip's video and audio effects in one undo step: the adjustments pinned "
                       "to it are deleted, and a nested lane left empty goes too. masks:true also removes its "
                       "masks. The clip's effect host id (from add_effect) works too. Only this clip: a linked "
                       "audio partner keeps its own effects, so call again with its id. Returns removed, the "
                       "number of adjustment clips deleted (0: nothing to remove, no undo step).",
        .destructive = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetEffectParam>({
        .name = "set_effect_param",
        .toolbox = "effects",
        .when = "Tweak a video effect",
        .description = "Set one numeric/boolean video effect parameter, or a clip param (type \"clip\", e.g. "
                       "depth.occlude's target) to a clip id string — \"\" leaves the choice to the effect. Fails "
                       "not_found on a key the effect does not declare or a stack index that is not there. Take "
                       "keys from list_effects({id}). Use set_effect_color_param for colors.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddAudioEffect>({
        .name = "add_audio_effect",
        .toolbox = "effects",
        .when = "Put an audio effect on a clip",
        .description = "Append an audio effect to the clip's audio stack. Returns effectIndex — its stack position. The "
                       "audio stack is numbered separately from the video effect stack. Fails not_found on an "
                       "unknown id. Like add_effect, the stack lives on a linked adjustment clip reported as "
                       "host; keep addressing the original clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveAudioEffect>({
        .name = "remove_audio_effect",
        .toolbox = "effects",
        .when = "Remove an audio effect",
        .description = "Remove an audio effect by stack index. Later effects shift down one position.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetAudioEffectParam>({
        .name = "set_audio_effect_param",
        .toolbox = "effects",
        .when = "Tweak an audio effect",
        .description = "Set one audio effect parameter (booleans as 0/1). Fails not_found on a key the effect does "
                       "not declare or a stack index that is not there. Take keys from list_audio_effects({id}).",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyAudioEffectPreset>({
        .name = "apply_audio_effect_preset",
        .toolbox = "effects",
        .when = "Apply a named preset to an audio effect",
        .description = "Set every value of one of the effect's manifest presets (list_audio_effects({id}).presets) "
                       "as one undo step. A keyframed parameter keeps its keys and gets a new static value. Fails "
                       "not_found on an unknown preset or stack index.",
    }));
    ops.append(makeOp<&McpDispatcher::opAssistEqualizer>({
        .name = "assist_equalizer",
        .toolbox = "effects",
        .when = "Reduce mud or add clarity",
        .description = "Measure the clip's average spectrum and set one or two bands of its utility.eq to suit, by at "
                       "most 4 dB: reduce_mud cuts lowmid between 150 and 500 Hz, add_clarity raises highmid between 2 "
                       "and 5 kHz and the high shelf a little. One undo step. Replaces what those bands held. "
                       "measured:false means the clip was silent or unreadable and typical values were used.",
    }));
    ops.append(makeOp<&McpDispatcher::opSyncAudioEffectTempo>({
        .name = "sync_audio_effect_tempo",
        .toolbox = "effects",
        .when = "Set an audio effect time to a beat division",
        .description = "Set a tempoSync parameter (list_audio_effects) to a division of a beat at the project's "
                       "detected BPM, in ms, halved until it fits the parameter's maximum. Fails bad_args until "
                       "beats are detected (see detect_beats).",
    }));
    ops.append(makeOp<&McpDispatcher::opSetAudioChain>({
        .name = "set_audio_chain",
        .toolbox = "effects",
        .when = "Bypass, A/B or tail behaviour of a clip's audio effect chain",
        .description = "Chain-level switches of a clip's audio effects: bypass the whole chain, ring (reverb and echo "
                       "tails play on after the clip ends) and swap_ab (swap with the other A/B slot; the slot is not "
                       "saved). Pass any of them. Fails not_found when the clip has no audio effects.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveAudioChain>({
        .name = "save_audio_chain",
        .toolbox = "effects",
        .when = "Save a clip's audio effects as a reusable chain",
        .description = "Save only the clip's audio effects as a user preset (\"My chains\"). Returns {id, label}. "
                       "Rename or delete it with rename_effect_preset / delete_effect_preset.",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyAudioChain>({
        .name = "apply_audio_chain",
        .toolbox = "effects",
        .when = "Apply a saved audio chain",
        .description = "Append the audio effects of a saved preset (list_user_effect_presets, audioEffectCount > 0) "
                       "to the clip; any video effects in the preset are left out.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddTransition>({
        .name = "add_transition",
        .toolbox = "effects",
        .when = "Bridge two adjacent clips",
        .description = "Add or replace a transition between this clip and the next eligible clip on the same track "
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
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveTransition>({
        .name = "remove_transition",
        .toolbox = "effects",
        .when = "Remove a transition",
        .description = "Remove a transition by id from a track. Transition ids are unique within a track only, so "
                       "track is required. Ids come from add_transition or inspect({clips:true,detail:true}).",
        .destructive = true,
    }));

    ops.append(makeOp<&McpDispatcher::opSetEffectEnabled>({
        .name = "set_effect_enabled",
        .toolbox = "effects",
        .when = "Bypass a video effect without losing its settings",
        .description = "Bypass or re-enable one video effect without removing it; it keeps its stack position and "
                       "parameters. Pick it by index (stack position) or by effect: a stack position, or a catalog "
                       "id such as \"film.grain\" when the clip has exactly one effect of that id (bad_args lists "
                       "the positions when it has several; not_found when there is no such effect). The reply's effectIndex is the stack position it changed.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveEffect>({
        .name = "move_effect",
        .toolbox = "effects",
        .when = "Change the order a clip's effects render in",
        .description = "Move a video effect to a different stack position. Effects render in stack order, so this "
                       "changes the result. All indices between from and to shift.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetEffectColorParam>({
        .name = "set_effect_color_param",
        .toolbox = "effects",
        .when = "Color effect param",
        .description = "Set a color-typed effect parameter. Use this instead of set_effect_param for params whose "
                       "type is color in list_effects. Fails not_found on a key the effect has no colour parameter "
                       "for, or a stack index that isn't there.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetAudioEffectEnabled>({
        .name = "set_audio_effect_enabled",
        .toolbox = "effects",
        .when = "Toggle audio effect",
        .description = "Bypass or re-enable an audio effect without removing it.",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveAudioEffect>({
        .name = "move_audio_effect",
        .toolbox = "effects",
        .when = "Reorder audio effect",
        .description = "Move an audio effect to a different stack position. Audio effects process in stack order.",
    }));
    ops.append(makeOp<&McpDispatcher::opListEffectTemplates>({
        .name = "list_effect_templates",
        .toolbox = "effects",
        .when = "Find a preset bundle id before apply_effect_template",
        .description = "Returns {templates:[{id, label, cat}]} — preset bundles of effects and parameters. Use id "
                       "with apply_effect_template.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opApplyEffectTemplate>({
        .name = "apply_effect_template",
        .toolbox = "effects",
        .when = "Drop a preset effect bundle onto a clip",
        .description = "Apply a preset effect pack to a clip, appending its effects to the clip's stack.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTransitionKind>({
        .name = "set_transition_kind",
        .toolbox = "effects",
        .when = "Change transition type",
        .description = "Swap an existing transition to another kind. This clears its parameter overrides.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTransitionDuration>({
        .name = "set_transition_duration",
        .toolbox = "effects",
        .when = "Make a transition longer or shorter",
        .description = "Set a transition's length in seconds. Ignored when the two clips physically overlap — the "
                       "overlap dictates the duration there.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTransitionParam>({
        .name = "set_transition_param",
        .toolbox = "effects",
        .when = "Tweak one numeric setting of a transition",
        .description = "Set one numeric transition parameter. Fails not_found on an unknown transition id or a "
                       "key the transition doesn't declare; take keys from the transition's params in "
                       "list_transitions.",
    }));
    ops.append(makeOp<&McpDispatcher::opCopyClipEffects>({
        .name = "copy_clip_effects",
        .toolbox = "effects",
        .when = "Copy a clip's effect stack",
        .description = "Copy the clip's video and audio effects to the effect clipboard.",
    }));
    ops.append(makeOp<&McpDispatcher::opPasteClipEffects>({
        .name = "paste_clip_effects",
        .toolbox = "effects",
        .when = "Paste an effect stack",
        .description = "Paste the effect clipboard onto a clip. Fails bad_args when the clipboard is empty.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetEffectStringParam>({
        .name = "set_effect_string_param",
        .toolbox = "effects",
        .when = "File/string effect param",
        .description = "Set a file- or string-typed effect parameter (e.g. face_swap's sourceImage). Value is an "
                       "absolute path or file:// URL. Fails bad_args without index or key, and not_found on a key "
                       "the effect doesn't declare.",
    }));
    ops.append(makeOp<&McpDispatcher::opListUserEffectPresets>({
        .name = "list_user_effect_presets",
        .toolbox = "effects",
        .when = "User-saved effect stacks",
        .description = "Returns {presets:[{id, label, effectCount, audioEffectCount, labels}]}.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opApplyEffectPreset>({
        .name = "apply_effect_preset",
        .toolbox = "effects",
        .when = "Apply a saved effect stack",
        .description = "Apply a user-saved effect stack from list_user_effect_presets onto a clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveEffectPreset>({
        .name = "save_effect_preset",
        .toolbox = "effects",
        .when = "Save this clip's effects",
        .description = "Save the clip's current video+audio effect stack as a user preset, or with effect_index "
                       "just that one effect (audio:true for an audio effect). Returns {id, label}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameEffectPreset>({
        .name = "rename_effect_preset",
        .toolbox = "effects",
        .when = "Rename a saved effect stack",
        .description = "Rename a preset from list_user_effect_presets. Not a project edit, so not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteEffectPreset>({
        .name = "delete_effect_preset",
        .toolbox = "effects",
        .when = "Delete a saved effect stack",
        .description = "Delete a preset from disk. Clips that used it keep their effects. Not undoable.",
        .destructive = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportEffectPreset>({
        .name = "export_effect_preset",
        .toolbox = "effects",
        .when = "Write a saved effect stack to a file",
        .description = "Export a preset as a JSON file. Returns {path}.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opImportEffectPreset>({
        .name = "import_effect_preset",
        .toolbox = "effects",
        .when = "Load an effect stack file as a preset",
        .description = "Import a file written by export_effect_preset. Returns {id, label}. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opEffectAuthoringGuide>({
        .name = "effect_authoring_guide",
        .toolbox = "effects",
        .when = "How to write a custom effect",
        .description = "Read before create_effect. Returns {guide} — manifest grammar for effects, transitions and "
                       "audio effects, every parameter type and the inspector control it becomes, GLSL rules, "
                       "time effects (history: earlier source frames; previousOutput: the effect's last output) and "
                       "working examples — plus {processors:[{processor, examples, params}]} for audio effects.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCreateEffect>({
        .name = "create_effect",
        .toolbox = "effects",
        .when = "Write a new effect into My Effects",
        .description = "Create a GPU video effect, transition or audio effect from a manifest and shader sources. "
                       "The package is parsed and its shaders compiled before anything is installed; failures "
                       "return bad_manifest or shader_compile_failed with the driver log. Returns {id, kind, "
                       "shaderCheck: ok|skipped|n/a}; id is user.<slug> and works with add_effect / "
                       "add_transition / add_audio_effect immediately. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opUpdateEffect>({
        .name = "update_effect",
        .toolbox = "effects",
        .when = "Replace a My Effects package",
        .description = "Same as create_effect but replaces an existing user package by id, keeping the id so "
                       "clips already using it pick up the change. Bundled and add-on effects are refused "
                       "(not_user_effect) — fork those with create_effect. Not undoable.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGetEffectSource>({
        .name = "get_effect_source",
        .toolbox = "effects",
        .when = "Read an effect's manifest and shaders",
        .description = "Returns {id, kind, user, uses, manifest, files:{name: source}, binaryFiles:[names]} for any "
                       "package-backed effect, transition or audio effect — bundled ones too, to learn from or fork. uses (user packages only) is how many times the project uses it.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opImportEffect>({
        .name = "import_effect",
        .toolbox = "effects",
        .when = "Install a .driftfx file",
        .description = "Install an effect, transition or audio effect package exported by export_effect or Drift "
                       "Forge into My Effects. Returns {ids, kind, name}; the id works with add_effect / "
                       "add_transition / add_audio_effect. Fails exists when that package is already installed "
                       "unless overwrite:true. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteEffect>({
        .name = "delete_effect",
        .toolbox = "effects",
        .when = "Remove a My Effects package",
        .description = "Delete a user effect, transition or audio effect. Refuses with in_use when the project "
                       "uses it unless force:true (those uses then render as passthrough). Not undoable.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportEffect>({
        .name = "export_effect",
        .toolbox = "effects",
        .when = "Save a shareable .driftfx",
        .description = "Pack a My Effects package into a .driftfx the user can import elsewhere. Without path, or "
                       "when Drift is sandboxed (flatpak, snap) and path is outside its data folder, or the write "
                       "fails, the file goes to Drift's exports folder instead. Returns {path, fellBack, reason?} "
                       "— tell the user the returned path.",
    }));
}

} // namespace drift::mcp
