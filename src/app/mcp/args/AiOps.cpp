#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/AiArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::DepthQuality>
{
    using enum drift::mcp::DepthQuality;
    static constexpr auto value = glz::enumerate(draft, high);
};

template <>
struct glz::meta<drift::mcp::VoiceStem>
{
    using enum drift::mcp::VoiceStem;
    static constexpr auto value = glz::enumerate(vocals, accompaniment);
};

template <>
struct glz::json_schema<drift::mcp::MaskFacesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema padding{.description = "Face oval scale, default 1.4", .minimum = 1.0, .maximum = 3.0};
};

template <>
struct glz::json_schema<drift::mcp::EstimateDepthArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema quality{.description = "draft (short side 392) or high (518)", .defaultValue = std::string_view("draft")};
};

template <>
struct glz::json_schema<drift::mcp::SampleDepthArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema x{.description = "0..1 across the clip's frame", .minimum = 0.0, .maximum = 1.0};
    schema y{.description = "0..1 down the clip's frame", .minimum = 0.0, .maximum = 1.0};
    schema time{.description = "Timeline seconds (default: playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyDenoiseArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::IsolateVoiceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema stem{.description = "Stem to keep: vocals keeps the voice, accompaniment removes it"};
};

template <>
struct glz::json_schema<drift::mcp::DetectFacesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ClearFaceTrackArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ClearDepthArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ListFaceTrackArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::InstallAddonArgs>
{
    schema id{.description = "Add-on id from list_addons"};
};

template <>
struct glz::json_schema<drift::mcp::InstallAddonsArgs>
{
    schema ids{.description = "Add-on ids from list_addons"};
};

template <>
struct glz::json_schema<drift::mcp::AddonDetailsArgs>
{
    schema id{.description = "Add-on id from list_addons"};
};

template <>
struct glz::json_schema<drift::mcp::CancelAddonInstallArgs>
{
    schema id{.description = "Add-on id"};
};

template <>
struct glz::json_schema<drift::mcp::SetAccelerationArgs>
{
    schema variant{.description = "Acceleration id (auto, cpu, cuda, …)"};
};

template <>
struct glz::json_schema<drift::mcp::GetJobArgs>
{
    schema id{.description = "Job id"};
};

template <>
struct glz::json_schema<drift::mcp::CancelJobArgs>
{
    schema id{.description = "Job id"};
};

namespace drift::mcp {

void addAiOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opDenoiseStatus>({
        .name = "denoise_status",
        .toolbox = "ai",
        .when = "Check the denoise model is installed before apply_denoise",
        .description = "Returns {available}. Check this before apply_denoise — the model ships separately.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opApplyDenoise>({
        .name = "apply_denoise",
        .toolbox = "ai",
        .when = "Remove hiss/hum/background noise from a clip's audio",
        .description = "Run AI audio denoise over the clip — this removes background noise (hiss, HVAC, rumble), "
                       "not reverb. \"Sounds like a bathroom\" is reverb and this will not fix it. Async and with "
                       "no progress field — re-read inspect({clips:true,detail:true}) and compare to detect "
                       "completion. Cancel with cancel_denoise.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelDenoise>({
        .name = "cancel_denoise",
        .toolbox = "ai",
        .when = "Abort a running apply_denoise",
        .description = "Cancel an in-flight denoise. Returns ok even when nothing was running.",
    }));
    ops.append(makeOp<&McpDispatcher::opVoiceIsolationStatus>({
        .name = "voice_isolation_status",
        .toolbox = "ai",
        .when = "Check the stem-separation model is installed before isolate_voice",
        .description = "Returns {available}. Check this before isolate_voice — the model ships separately.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opIsolateVoice>({
        .name = "isolate_voice",
        .toolbox = "ai",
        .when = "Split a clip's audio into vocals and accompaniment",
        .description = "Run voice isolation over the clip, keeping the specified stem and adding it as a new audio clip "
                       "above the original. This separates vocals from backing instruments. Async and with no progress "
                       "field — re-read inspect({clips:true,detail:true}) and compare to detect completion. Cancel "
                       "with cancel_voice_isolation.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelVoiceIsolation>({
        .name = "cancel_voice_isolation",
        .toolbox = "ai",
        .when = "Abort a running isolate_voice",
        .description = "Cancel an in-flight voice isolation. Returns ok even when nothing was running.",
    }));
    ops.append(makeOp<&McpDispatcher::opAiCapabilities>({
        .name = "ai_capabilities",
        .toolbox = "ai",
        .when = "What models are installed",
        .description = "Which optional model add-ons are present and what each unlocks, plus the active ONNX "
                       "Runtime. Call this before an op that needs a model, or after one fails, so you can "
                       "tell the user exactly what to install instead of retrying. Returns "
                       "{models:[{kind, installed, unlocks}], runtime, hint}. Missing models install with "
                       "install_addon after list_addons; set_acceleration picks the ONNX Runtime.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opFaceDetectionStatus>({
        .name = "face_detection_status",
        .toolbox = "ai",
        .when = "Face track availability",
        .description = "Returns {available}. Check this before detect_faces — the model ships separately.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDetectFaces>({
        .name = "detect_faces",
        .toolbox = "ai",
        .when = "Track faces so auto_reframe can follow them",
        .description = "Run face detection over a clip and store a face-track sidecar (per-frame anchors: eyes, "
                       "nose, mouth, chin, forehead). Read it with list_face_track; auto_reframe consumes it to "
                       "write transform keyframes that keep a face in frame. inspect({clips:true,detail:true}) "
                       "reports hasFaceTrack. Async and with no progress field — re-read inspect and compare. "
                       "Cancel with cancel_face_detection.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelFaceDetection>({
        .name = "cancel_face_detection",
        .toolbox = "ai",
        .when = "Cancel face detect",
        .description = "Cancel an in-flight face detection. Returns ok even when nothing was running.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearFaceTrack>({
        .name = "clear_face_track",
        .toolbox = "ai",
        .when = "Remove face track",
        .description = "Delete the stored face track from a clip, undoing detect_faces.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMaskFaces>({
        .name = "mask_faces",
        .toolbox = "ai",
        .when = "Mask every face so a mask effect covers it",
        .description = "Lay one keyframed ellipse mask on each face in a clip's face track, pinned to the clip "
                       "and following the face. Run detect_faces first. This is how you blur or pixelate faces: "
                       "add_effect the privacy_blur effect to the same clip, then call this. The effect reads "
                       "the clip's folded mask stack, and a clip whose chain reads its masks is not cut out by "
                       "them — so without such an effect these masks crop the clip to the faces instead of "
                       "blurring them. Re-running replaces the masks an earlier call made and leaves "
                       "hand-drawn masks alone. padding scales the detected oval, which traces the skin "
                       "boundary and so leaves hair, ears and jaw outside it. Returns {faces}, the number "
                       "masked.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opEstimateDepth>({
        .name = "estimate_depth",
        .toolbox = "ai",
        .when = "Estimate depth for the depth effects",
        .description = "Estimate a video or image clip's depth with the depth-model addon (Video Depth Anything), "
                       "which the depth effects read: depth.relight (3D lights), depth.focus (depth of field), "
                       "depth.fog, depth.view, and depth.occlude (put a layer above it behind whatever is nearer). "
                       "Without it those effects pass the frame through. Pass the media clip or the effects "
                       "adjustment pinned to it. Slow: roughly 0.5 s per frame on CPU at quality \"draft\", about "
                       "twice that at \"high\"; re-estimating the same pixels returns the cached result at once. "
                       "Async: returns {job_id}; poll get_job, whose result is {path, frames, cached}, then "
                       "inspect({clips:true,detail:true}) reports hasDepth. Cancel with cancel_job.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearDepth>({
        .name = "clear_depth",
        .toolbox = "ai",
        .when = "Remove estimated depth",
        .description = "Detach the estimated depth from a clip, undoing estimate_depth. Its depth effects then pass "
                       "the frame through.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSampleDepth>({
        .name = "sample_depth",
        .toolbox = "ai",
        .when = "Read depth at a point",
        .description = "Normalised depth (0 = farthest thing in the clip, 1 = nearest) at a point of the clip's "
                       "frame, x/y in 0..1 from the top-left, at a timeline time (default: the playhead). Use it "
                       "to set depth.focus focusDepth or depth.occlude depth from what is at a spot. Returns "
                       "{depth}; errors when the clip has no depth (run estimate_depth).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListAddons>({
        .name = "list_addons",
        .toolbox = "ai",
        .when = "What add-ons exist",
        .description = "Returns {addons:[{id, name, kind, version, state, installed, categories, tagline, requires}]}. "
                       "state is available, queued, downloading, installing, installed, update-available, failed or "
                       "needs-newer-app. requires lists the add-on ids it needs. system:true marks one baked into a "
                       "read-only install (a container image), which an install_addon update shadows but nothing removes. "
                       "Use id with install_addon; addon_details has the full store entry.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opInstallAddon>({
        .name = "install_addon",
        .toolbox = "ai",
        .when = "Install a model or pack",
        .description = "Queue an add-on from list_addons for download and install, after whatever it requires "
                       "(an AI model pulls in the AI engine). Downloads run one at a time. Async: poll list_addons "
                       "for state. Returns the plan {ids, added:[{id, name, reason, forName}], missing, downloadSize}; "
                       "ids is empty when nothing needed doing. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opInstallAddons>({
        .name = "install_addons",
        .toolbox = "ai",
        .when = "Install several add-ons",
        .description = "install_addon for a list, planned together so shared requirements download once. Returns the "
                       "same plan. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddonDetails>({
        .name = "addon_details",
        .toolbox = "ai",
        .when = "Describe an add-on",
        .description = "The store entry for one add-on: name, tagline, summary, useCases, howTo, unlocks, requires "
                       "(with installed flags), recommends, size, state and categories.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCancelAddonInstall>({
        .name = "cancel_addon_install",
        .toolbox = "ai",
        .when = "Stop an add-on install",
        .description = "Cancel an in-flight install_addon. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetAcceleration>({
        .name = "set_acceleration",
        .toolbox = "ai",
        .when = "Pick ONNX Runtime",
        .description = "Set the ONNX Runtime used by AI features. A change may require an app restart. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opListFaceTrack>({
        .name = "list_face_track",
        .toolbox = "ai",
        .when = "Read face anchors",
        .description = "The per-frame face-track sidecar written by detect_faces. Returns {fps, n, frames:[{t, "
                       "faces:[{cx, cy, rx, ry, valid}]}]}. t is source seconds. Long tracks are subsampled.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGetJob>({
        .name = "get_job",
        .toolbox = "ai",
        .when = "Progress of a background job",
        .description = "State of a job started by transcribe, diarize, tts_generate, sfx_generate, add_voice, "
                       "voiceover_from_subtitles or a repair_* op: {id, kind, target, active, progress, status}; "
                       "once active is "
                       "false, ok plus result or error. inspect({detail:true}).jobs.list shows every recent job.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCancelJob>({
        .name = "cancel_job",
        .toolbox = "ai",
        .when = "Stop a background job",
        .description = "Cancel a running job by id. Returns {cancelled}; false when it had already finished.",
    }));
}

} // namespace drift::mcp
