#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/VoiceArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::TtsProvider>
{
    using enum drift::mcp::TtsProvider;
    static constexpr auto value = glz::enumerate(elevenlabs, fish, local);
};

template <>
struct glz::meta<drift::mcp::VoiceListProvider>
{
    using enum drift::mcp::VoiceListProvider;
    static constexpr auto value = glz::enumerate(elevenlabs, fish);
};

template <>
struct glz::json_schema<drift::mcp::TtsGenerateArgs>
{
    schema provider{.description = "Voice service", .defaultValue = std::string_view("elevenlabs")};
    schema place{.description = "true = at the playhead on a free audio lane; or {at, track}"};
    schema text{.description = "What to say (≤5000 characters)"};
    schema voice{.description = "Voice id (ElevenLabs voice_id / Fish reference_id / local list_local_voices id)"};
    schema model{.description = "Model id; omitted = Settings default (eleven_multilingual_v2 / s2.1-pro)"};
    schema language{.description = "ElevenLabs: ISO language code to enforce. local: Chatterbox language code (local_tts_status), default the last used"};
    schema exaggeration{.description = "local only: expressiveness, default the last used (0.5 at first)", .minimum = 0.25, .maximum = 2.0};
    schema speed{.description = "Speaking rate (ElevenLabs 0.7–1.2, Fish 0.5–2)"};
    schema stability{.description = "ElevenLabs voice setting", .minimum = 0.0, .maximum = 1.0};
    schema similarity_boost{.description = "ElevenLabs voice setting", .minimum = 0.0, .maximum = 1.0};
    schema style{.description = "ElevenLabs voice setting", .minimum = 0.0, .maximum = 1.0};
};

template <>
struct glz::json_schema<drift::mcp::SfxGenerateArgs>
{
    schema place{.description = "true = at the playhead; or {at, track}"};
    schema prompt{.description = "Describe the sound"};
    schema duration{.description = "Seconds (0.5–30); omitted = the model picks"};
    schema prompt_influence{.description = "How literally to follow the prompt", .defaultValue = 0.3, .minimum = 0.0, .maximum = 1.0};
    schema loop{.description = "Make it loop seamlessly", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::ListVoicesArgs>
{
    schema provider{.description = "Voice service", .defaultValue = std::string_view("elevenlabs")};
    schema page{.description = "next from the previous page"};
    schema search{.description = "Filter by name"};
    schema mine{.description = "Fish: only the user's own voices", .defaultValue = false};
    schema limit{.description = "Voices per page", .defaultValue = int64_t(30), .minimum = 1.0, .maximum = 100.0};
};

template <>
struct glz::json_schema<drift::mcp::LocalTtsStatusArgs>
{
    schema warm_up{.description = "Start loading the model if it isn't loaded", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::AddVoiceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema path{.description = "Absolute path of an audio or video file (instead of clip)"};
    schema name{.description = "Name for the voice"};
    schema in{.description = "Sample start, seconds in the source file"};
    schema out{.description = "Sample end, seconds in the source file"};
};

template <>
struct glz::json_schema<drift::mcp::RenameVoiceArgs>
{
    schema voice{.description = "Voice id from list_local_voices"};
    schema name{.description = "New name"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveVoiceArgs>
{
    schema voice{.description = "Voice id from list_local_voices"};
};

template <>
struct glz::json_schema<drift::mcp::VoiceoverFromSubtitlesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema voice{.description = "list_local_voices id; omitted = the last used"};
    schema language{.description = "Chatterbox language code (local_tts_status); omitted = the last used"};
    schema exaggeration{.description = "Expressiveness; omitted = the last used", .minimum = 0.25, .maximum = 2.0};
};

template <>
struct glz::json_schema<drift::mcp::SetTeleprompterArgs>
{
    schema script{.description = "The whole script; \"\" clears it. Line breaks are kept (\\r\\n becomes \\n)"};
    schema replace{.description = "Allow replacing a different, non-empty script (default false)"};
    schema speed{.description = "Scroll speed in lines per second (panel default 0.6)", .minimum = 0.1, .maximum = 5.0};
    schema font_size{.description = "Text size in pixels (panel default 32)", .minimum = 12, .maximum = 96};
    schema overlay{.description = "Show the script over the preview"};
    schema follow_recording{.description = "Scrolling starts, pauses and stops with audio recording"};
};

namespace drift::mcp {

void addVoiceOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opTtsGenerate>({
        .name = "tts_generate",
        .toolbox = "voice",
        .when = "Voiceover from text (billable)",
        .description = "Speak `text` with an ElevenLabs or Fish Audio voice and import the MP3 into the bin (and "
                       "onto the timeline with place). BILLABLE on the user's account. Needs a key and the user's "
                       "consent (errors not_configured / consent_required tell you what to ask for). Async: "
                       "returns {job_id}; the job result has {asset, clip?, duration, path}. Voice ids come from "
                       "list_voices; omitted = the default set in Settings. provider \"local\" runs Chatterbox on "
                       "this machine instead: free, no key, needs the tts-model addon (local_tts_status); voice is "
                       "a list_local_voices id, language/exaggeration apply, and place defaults to off (bin only).",
    }));
    ops.append(makeOp<&McpDispatcher::opSfxGenerate>({
        .name = "sfx_generate",
        .toolbox = "voice",
        .when = "Sound effect from a prompt (billable)",
        .description = "ElevenLabs text-to-sound-effects: import the result into the bin (and onto the timeline "
                       "with place). BILLABLE. Async: returns {job_id}; the job result has {asset, clip?, duration}.",
    }));
    ops.append(makeOp<&McpDispatcher::opListVoices>({
        .name = "list_voices",
        .toolbox = "voice",
        .when = "Voices you can speak with",
        .description = "Voices on the user's ElevenLabs or Fish Audio account (and public ones they can use). "
                       "Returns {voices:[{id, name, …}], next?, default_voice}; pass next back as page.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCloudProviderStatus>({
        .name = "cloud_provider_status",
        .toolbox = "voice",
        .when = "Which cloud services are ready",
        .description = "For elevenlabs and fish: {configured, key_source, consent, tts_model, default_voice, "
                       "stt_model}. Keys are never returned.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opLocalTtsStatus>({
        .name = "local_tts_status",
        .toolbox = "voice",
        .when = "Is local TTS ready",
        .description = "Local Chatterbox voice model: {available, model_loaded, loading, running, addon_id, "
                       "languages:[{code,label}], last_voice, last_language, last_exaggeration}. available false = "
                       "install addon_id first. warm_up starts loading the model now (about a minute) so the next "
                       "generation doesn't wait; it returns at once.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListLocalVoices>({
        .name = "list_local_voices",
        .toolbox = "voice",
        .when = "Local voice library",
        .description = "Voices for tts_generate provider local and voiceover_from_subtitles: {voices:[{id, name, "
                       "built_in, source}]}. The built-in voice has id \"default\".",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddVoice>({
        .name = "add_voice",
        .toolbox = "voice",
        .when = "Clone a voice from a sample",
        .description = "Add a voice to the local library from 3-20 s of clean speech: a file (path, absolute) or "
                       "a clip's source audio (clip; the clip's trimmed range unless in/out are given). in/out are "
                       "seconds in the source file; a longer range keeps its first 20 s. Needs the tts-model addon. "
                       "Async: returns {job_id}; the job result has {voice, name}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRenameVoice>({
        .name = "rename_voice",
        .toolbox = "voice",
        .when = "Rename a local voice",
        .description = "Rename a cloned voice. The built-in voice can't be renamed.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveVoice>({
        .name = "remove_voice",
        .toolbox = "voice",
        .when = "Delete a local voice",
        .description = "Delete a cloned voice and its stored sample. The built-in voice can't be removed.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opVoiceoverFromSubtitles>({
        .name = "voiceover_from_subtitles",
        .toolbox = "voice",
        .when = "Speak a subtitle clip",
        .description = "Speak every caption of a subtitle clip with a local voice, each line placed at its cue "
                       "time on new audio tracks (one undo step). Needs the tts-model addon. Async: returns "
                       "{job_id}; the job result has {placed, longer} (longer = lines that ran past their caption).",
    }));
    ops.append(makeOp<&McpDispatcher::opGetTeleprompter>({
        .name = "get_teleprompter",
        .toolbox = "voice",
        .when = "Read the teleprompter script and its settings",
        .description = "Read the Teleprompter panel: {script, lines, chars, speed, font_size, overlay, "
                       "follow_recording, playing, position}. script is saved with the project. speed (lines per "
                       "second), font_size, overlay (the script shown over the preview) and follow_recording "
                       "(scrolling starts, pauses and stops with audio recording) are the user's global settings. "
                       "playing and position (lines scrolled) are the live scroll.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetTeleprompter>({
        .name = "set_teleprompter",
        .toolbox = "voice",
        .when = "Put a script in the teleprompter for the user to read",
        .description = "Put a script in the Teleprompter panel for the user to read while recording a voice-over "
                       "themselves, and set how it scrolls. Only supplied keys change. The script is saved with the "
                       "project and, as in the panel, is not undoable: replacing a non-empty script that differs "
                       "fails conflict unless replace:true, so read it with get_teleprompter first. A new script "
                       "stops the scroll and starts from the top. speed, font_size, overlay and follow_recording are "
                       "the user's global settings, kept across sessions. Returns the settings plus lines and chars "
                       "(not the script).",
        .destructive = true,
    }));
}

} // namespace drift::mcp
