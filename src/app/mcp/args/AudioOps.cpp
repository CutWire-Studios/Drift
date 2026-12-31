#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/AudioArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::BeatUnit>
{
    using enum drift::mcp::BeatUnit;
    static constexpr auto value = glz::enumerate(beat, bar, onset);
};

template <>
struct glz::meta<drift::mcp::RhythmPart>
{
    using enum drift::mcp::RhythmPart;
    static constexpr auto value = glz::enumerate(beats, onsets, hits, sections, drops, energy);
};

template <>
struct glz::meta<drift::mcp::RhythmMethod>
{
    using enum drift::mcp::RhythmMethod;
    static constexpr auto value = glz::enumerate("auto", auto_, "dsp", dsp);
};

template <>
struct glz::meta<drift::mcp::SilenceMethod>
{
    using enum drift::mcp::SilenceMethod;
    static constexpr auto value = glz::enumerate(energy, vad);
};

template <>
struct glz::meta<drift::mcp::SpatialOutputName>
{
    using enum drift::mcp::SpatialOutputName;
    static constexpr auto value = glz::enumerate(headphones, speakers);
};

template <>
struct glz::meta<drift::mcp::EarsAction>
{
    using enum drift::mcp::EarsAction;
    static constexpr auto value = glz::enumerate("import", import_, "rename", rename, "remove", remove);
};

template <>
struct glz::meta<drift::mcp::SpatialRoomName>
{
    using enum drift::mcp::SpatialRoomName;
    static constexpr auto value = glz::enumerate(none, smallRoom, livingRoom, studio, hall, cathedral, outdoors);
};

template <>
struct glz::meta<drift::mcp::SheetReturn>
{
    using enum drift::mcp::SheetReturn;
    static constexpr auto value = glz::enumerate(image, path);
};

template <>
struct glz::meta<drift::mcp::AudioSheetArgs>
{
    using T = drift::mcp::AudioSheetArgs;
    static constexpr auto modify = glz::object("return", &T::return_);
};

template <>
struct glz::json_schema<drift::mcp::GetWaveformArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema image{.description = "Return a waveform PNG instead of numbers", .defaultValue = false};
    schema width{.description = "image only: PNG width", .defaultValue = int64_t(1400), .minimum = 200, .maximum = 2000};
    schema height{.description = "image only: PNG height (grows by 120 with a spectrogram)", .defaultValue = int64_t(300), .minimum = 120, .maximum = 800};
    schema words{.description = "image: a lane of the transcript's words (with their indices in the reply) when the media is transcribed", .defaultValue = true};
    schema spectrogram{.description = "image only: add a 64-bin log spectrogram lane", .defaultValue = false};
    schema summary_buckets{.description = "image only: how many numeric peaks to return beside the image", .defaultValue = int64_t(50), .minimum = 1, .maximum = 4096};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode, which always spans the whole trimmed clip."};
    schema duration{.description = "Range length in seconds, max 3600. Required for timeline mode; in asset mode omit it for the whole file."};
    schema buckets{.description = "How many peaks to return", .defaultValue = int64_t(400), .minimum = 1, .maximum = 4096};
};

template <>
struct glz::json_schema<drift::mcp::DetectBeatsArgs>
{
    schema start{.description = "Range start in timeline seconds", .defaultValue = 0.0};
    schema duration{.description = "Range length in seconds", .minimum = 4.0, .maximum = 600.0};
    schema force{.description = "Re-analyse the music file even when a current analysis is already stored"};
    schema include_onsets{.description = "Also return the onsets [{at, s}] in the range (can be hundreds); onsetCount is always returned", .defaultValue = false};
    schema method{.description = "auto uses the beat-this-model addon for beats and downbeats and the stem-model addon to take the vocals out of drum hits, each when installed; dsp uses neither. A stored map from beat-this is re-analysed for dsp; the mix fallback is always dsp; detector in the reply says which ran", .defaultValue = std::string_view("auto")};
};

template <>
struct glz::json_schema<drift::mcp::AnalyzeRhythmArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema source{.description = "A media file by asset id or path; times are then seconds in the file, not on the timeline"};
    schema parts{.description = "Arrays to return besides the summary. Default beats, sections and drops; onsets, hits and energy are large."};
    schema force{.description = "Re-analyse even when a current analysis is stored"};
    schema method{.description = "auto uses the beat-this-model addon for beats and downbeats and the stem-model addon to take the vocals out of drum hits, each when installed; dsp uses neither. A stored map from beat-this is re-analysed for dsp; detector in the reply says which ran", .defaultValue = std::string_view("auto")};
};

template <>
struct glz::json_schema<drift::mcp::CorrectBeatsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema source{.description = "A media file by asset id or path; times are then seconds in the file"};
    schema shift{.description = "Move the whole grid by this many seconds (timeline seconds), added to any earlier shift", .minimum = -10.0, .maximum = 10.0};
    schema tempo_scale{.description = "0.5 keeps every other beat (half tempo), 2 adds a beat between each pair (double tempo), 1 goes back to the detected tempo", .minimum = 0.5, .maximum = 2.0};
    schema add{.description = "Beats to add, in seconds; a time next to an existing beat is ignored, one where a beat was removed brings it back", .maxItems = 500};
    schema remove{.description = "Beats to remove, in seconds; each takes the nearest beat within a quarter of the beat interval", .maxItems = 500};
    schema downbeat_shift{.description = "Move the bar line by this many beats (positive later), added to any earlier shift", .minimum = -16, .maximum = 16};
    schema beats_per_bar{.description = "Meter: 2 to 12 beats per bar, or 0 for the detected one", .minimum = 0, .maximum = 12};
    schema reset{.description = "Drop every earlier correction before applying these", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::SetBeatSourceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema automatic{.description = "Go back to the automatic choice (the file with the most audio on the audio tracks) instead of naming a clip", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::SetBeatLayersArgs>
{
    schema grid{.description = "Show the beat grid", .defaultValue = true};
    schema onsets{.description = "Show onset markers", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::BookmarkBeatsArgs>
{
    schema unit{.description = "Grid to use from the last detect_beats. beat = every beat; bar = every beatsPerBar-th beat counted from firstDownbeat; onset = detected transients, which need no tempo and work when bpm is 0.", .defaultValue = std::string_view("beat")};
    schema start{.description = "Only mark from this timeline second on", .defaultValue = 0.0};
    schema duration{.description = "Only mark this many seconds; omit for the rest of the analysed range"};
    schema min_strength{.description = "For unit:\"onset\" only — drop onsets weaker than this", .defaultValue = 0.0, .minimum = 0.0, .maximum = 1.0};
    schema label{.description = "Label prefix; each mark gets its grid number appended", .defaultValue = std::string_view("Beat")};
};

template <>
struct glz::json_schema<drift::mcp::SplitOnBeatsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema unit{.description = "Grid to use from the last detect_beats. beat = every beat; bar = every beatsPerBar-th beat counted from firstDownbeat; onset = detected transients, which need no tempo and work when bpm is 0.", .defaultValue = std::string_view("beat")};
    schema min_strength{.description = "For unit:\"onset\" only — drop onsets weaker than this", .defaultValue = 0.0, .minimum = 0.0, .maximum = 1.0};
    schema min_gap{.description = "Skip a cut that would leave a piece shorter than this many seconds", .defaultValue = 0.1};
};

template <>
struct glz::json_schema<drift::mcp::SnapClipsToBeatsArgs>
{
    schema unit{.description = "Grid to use from the last detect_beats. beat = every beat; bar = every beatsPerBar-th beat counted from firstDownbeat; onset = detected transients, which need no tempo and work when bpm is 0.", .defaultValue = std::string_view("beat")};
    schema clips{.description = "Clip UUIDs to quantise"};
    schema min_strength{.description = "For unit:\"onset\" only — drop onsets weaker than this", .defaultValue = 0.0, .minimum = 0.0, .maximum = 1.0};
    schema max_distance{.description = "Leave a clip alone when the nearest grid time is further than this many seconds", .defaultValue = 0.25};
    schema track{.description = "Quantise every clip on this track index; ignored when clips is given"};
};

template <>
struct glz::json_schema<drift::mcp::AddBeatMarkersArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema every{.description = "Beats between markers; 0 = one per bar", .defaultValue = int64_t(1), .minimum = 0, .maximum = 16};
};

template <>
struct glz::json_schema<drift::mcp::AutoCutToBeatArgs>
{
    schema clips{.description = "Video or image clips to cut together"};
    schema music{.description = "UUID of the music clip"};
    schema beats_per_cut{.description = "Beats between cuts", .defaultValue = int64_t(2), .minimum = 1, .maximum = 16};
    schema from_playhead{.description = "Start at the playhead instead of the music's start"};
    schema sync_downbeats{.description = "Only cut on bar lines", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::SetVolumeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema value{.description = "Volume (1 = unity, 2 = mixer maximum)", .minimum = 0.0, .maximum = 2.0};
    schema at{.description = "Timeline seconds for a keyframe; omit to set the level (see the description for an animated clip)"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipSpatialArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema enabled{.description = "Turn the clip's 3D sound on or off. While on it replaces the clip's and the track's pan"};
    schema x{.description = "Metres to the right of the listener (negative: left)", .minimum = -100.0, .maximum = 100.0};
    schema y{.description = "Metres above the ears (negative: below)", .minimum = -100.0, .maximum = 100.0};
    schema z{.description = "Metres in front of the listener (negative: behind)", .minimum = -100.0, .maximum = 100.0};
    schema direction{.description = "Degrees around the listener: 0 ahead, positive to the right, +-180 behind. Use with height and distance instead of x/y/z",
                     .minimum = -180.0, .maximum = 180.0};
    schema height{.description = "Degrees above the ears (negative: below), -90 to 90", .minimum = -90.0, .maximum = 90.0};
    schema distance{.description = "Metres from the listener", .minimum = 0.2, .maximum = 30.0};
    schema width{.description = "Degrees between the clip's left and right channel, 0 plays both from one point (default 30)",
                 .minimum = 0.0, .maximum = 180.0};
    schema room{.description = "How much of the clip reaches the project's room, 0 none, 1 default (set_spatial_audio picks the room)",
                .minimum = 0.0, .maximum = 2.0};
    schema orbit{.description = "Circle the listener around the vertical axis, at the clip's position and distance"};
    schema orbit_seconds_per_turn{.description = "Seconds for one full turn, default 8", .minimum = 0.1, .maximum = 3600.0};
    schema orbit_clockwise{.description = "Turn clockwise seen from above (front, right, back, left), default true"};
    schema orbit_phase_degrees{.description = "How far the orbit has turned where the clip starts"};
    schema at{.description = "TIMELINE seconds: write keyframes there for the position, width and room instead of setting them"};
};

template <>
struct glz::json_schema<drift::mcp::SetSpatialAudioArgs>
{
    schema output{.description = "How 3D sound is heard: headphones (binaural, the default) or speakers"};
    schema room{.description = "The room every clip with 3D sound sits in"};
    schema ears{.description = "Id of the ears (head model) to hear it through, from ears_sets: standard, ears1..ears5 or an imported one"};
};

template <>
struct glz::json_schema<drift::mcp::ManageEarsArgs>
{
    schema action{.description = "import a SOFA file as new ears (and choose them), rename or remove imported ears"};
    schema path{.description = "import: absolute path of a .sofa file"};
    schema id{.description = "rename, remove: id of imported ears (custom-...)"};
    schema name{.description = "rename: the new name; import: the name to give (default: the file's)"};
};

template <>
struct glz::json_schema<drift::mcp::AdjustVolumeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema gain_db{.description = "Decibels to add to the whole volume curve (negative is quieter)", .minimum = -100.0, .maximum = 100.0};
};

template <>
struct glz::json_schema<drift::mcp::DetectSilenceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema method{.description = "Detector", .defaultValue = std::string_view("energy")};
    schema start{.description = "Timeline start seconds (timeline mode)"};
    schema duration{.description = "Range length seconds (timeline mode)"};
    schema threshold{.description = "energy: speech-band amplitude below which a bucket is silence (default 0.02). vad: speech probability below which audio is silence (default 0.5)", .minimum = 0.0, .maximum = 1.0};
    schema min_duration{.description = "Ignore silences shorter than this many seconds", .defaultValue = 0.35};
    schema padding{.description = "Seconds of room tone to keep on each side of speech", .defaultValue = 0.08};
};

template <>
struct glz::json_schema<drift::mcp::RemoveSilenceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema method{.description = "Same as detect_silence", .defaultValue = std::string_view("energy")};
    schema threshold{.description = "Same as detect_silence", .minimum = 0.0, .maximum = 1.0};
    schema min_duration{.description = "Same as detect_silence", .defaultValue = 0.35};
    schema padding{.description = "Same as detect_silence", .defaultValue = 0.08};
    schema declick{.description = "Audio ramp in seconds at each cut; 0 turns it off", .defaultValue = 0.03, .minimum = 0.0, .maximum = 0.5};
};

template <>
struct glz::json_schema<drift::mcp::AnalyzeLoudnessArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema start{.description = "Timeline start seconds (timeline mode)"};
    schema duration{.description = "Range length seconds (timeline mode)"};
};

template <>
struct glz::json_schema<drift::mcp::AudioMeasureArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema curve{.description = "Include the momentary and short-term loudness curves", .defaultValue = false};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 3600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioEventsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema limit{.description = "Most events to return, strongest kept", .defaultValue = int64_t(200), .minimum = 1, .maximum = 500};
    schema min_prominence_db{.description = "Skip events less than this many dB over their bed (6 = deliberate accents)", .defaultValue = 0.0};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioSyncArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema at{.description = "Cue times to check instead of the timeline's cuts (timeline seconds, or source seconds in asset mode)"};
    schema tolerance_ms{.description = "How close an onset must be to count as ok (a frame is 33 at 30 fps)", .defaultValue = 40.0, .minimum = 5.0, .maximum = 250.0};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioTagArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema at{.description = "Cut or cue times: events within 100 ms of one are always tagged (timeline seconds, or source seconds in asset mode)"};
    schema limit{.description = "Most events to tag, most important first", .defaultValue = int64_t(20), .minimum = 1, .maximum = 96};
    schema sections{.description = "Also split the range into labelled sections", .defaultValue = true};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioFindArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema term{.description = "A vocabulary term, e.g. \"heavy rain\", \"a door slam\", \"upbeat pop music\""};
    schema top{.description = "Most moments to return", .defaultValue = int64_t(5), .minimum = 1, .maximum = 20};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioRankArgs>
{
    schema assets{.description = "Assets to rank; omit for every audio and video asset in the bin"};
    schema term{.description = "A vocabulary term, e.g. \"a deep cinematic whoosh\", \"applause\""};
    schema top{.description = "Most results to return", .defaultValue = int64_t(5), .minimum = 1, .maximum = 100};
};

template <>
struct glz::json_schema<drift::mcp::AudioPresenceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::AudioSheetArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id, bin index (number or numeric string), or exact asset name (case-insensitive). A numeric value is tried as a bin index first, so prefer the id from list_assets."};
    schema at{.description = "Cue times to mark and sync-check instead of the timeline's cuts (timeline seconds, or source seconds in asset mode)"};
    schema return_{.description = "image is an inline JPEG; path writes the full-size PNG to disk", .defaultValue = std::string_view("image")};
    schema frames{.description = "Draw a frame after each cut", .defaultValue = true};
    schema tags{.description = "Add sections, sound names and speech / music when audio.clap / audio.ast are installed", .defaultValue = true};
    schema width{.description = "Sheet width in px", .defaultValue = int64_t(2000), .minimum = 1000, .maximum = 2400};
    schema start{.description = "Range start in seconds. Timeline seconds in timeline mode, source seconds in asset mode. Ignored in clip mode."};
    schema duration{.description = "Range length in seconds, max 600. Required for timeline mode; in asset mode omit it for the whole file."};
};

template <>
struct glz::json_schema<drift::mcp::NormalizeVolumeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema target_lufs{.description = "Target integrated LUFS", .defaultValue = -16.0};
};

template <>
struct glz::json_schema<drift::mcp::DuckUnderArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema over_clips{.description = "Speech clips; wins over over_track"};
    schema over_track{.description = "Track whose non-silent ranges drive the duck"};
    schema amount{.description = "Multiplier during speech", .defaultValue = 0.3, .minimum = 0.0, .maximum = 1.0};
    schema attack{.description = "Seconds to ramp down before speech", .defaultValue = 0.12};
    schema release{.description = "Seconds to ramp back after speech", .defaultValue = 0.25};
    schema reduce_db{.description = "Reduction in dB (<= 0); overrides amount", .minimum = -60.0, .maximum = 0.0};
    schema hold{.description = "Pauses shorter than this stay ducked, seconds", .defaultValue = 0.5, .minimum = 0.0, .maximum = 10.0};
    schema sensitivity{.description = "0 = only loud speech, 1 = quiet speech too", .defaultValue = 0.5, .minimum = 0.0, .maximum = 1.0};
    schema method{.description = "auto, energy (loudness) or vad (voice model)", .defaultValue = std::string_view("auto")};
};

namespace drift::mcp {

void addAudioOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opAudioSummary>({
        .name = "audio_summary",
        .toolbox = "audio",
        .when = "What carries sound",
        .description = "List every clip that actually reaches the mix — audio clips, plus video clips whose "
                       "embedded audio is not suppressed — with per-clip volume keyframe count, audio effect "
                       "count, fades, and the asset's sampleRate/channels/hasAudio. Cheaper and far smaller than "
                       "inspect({clips:true,detail:true}) when all you need is a range worth analysing. Also "
                       "returns beats.{analysed, bpm, stale, gridVisible, onsetsVisible}, and soloed:[tracks] when any is soloed.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGetWaveform>({
        .name = "get_waveform",
        .toolbox = "audio",
        .when = "See the amplitude",
        .description = "Amplitude peaks as an array of numbers in 0..1, one per bucket, evenly spaced across the "
                       "range. Three modes: pass clip (or track+index) for that clip's trimmed source window, "
                       "asset for a media file, or neither (with start and duration) for the MIXED TIMELINE — "
                       "every track summed with volume, fades, mutes and solo applied. WARNING: clip and asset mode "
                       "read the source file, so clip speed, reverse and volume are NOT applied; only timeline "
                       "mode is what you would actually hear. Silence reads as a true 0, so this is usable for "
                       "finding dead air. Blocks while decoding, so the data is there on the first call. "
                       "image:true returns a PNG instead — mixed lane, speech-band lane, silence shaded, onset "
                       "ticks when detect_beats is current, the transcript's words (reply `words` carries their "
                       "indices for cut_words) when the media is transcribed, optional spectrogram — plus a summary_buckets "
                       "numeric summary; clip mode is then timeline-space (through the clip's volume and fades), "
                       "asset mode draws the mixed lane only. image:true cannot be used inside apply.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDetectBeats>({
        .name = "detect_beats",
        .toolbox = "audio",
        .when = "Find the tempo",
        .description = "Find the beat grid of the timeline's music. The grid comes from the music FILE (the clip set by "
                       "set_beat_source, else the file with the most audio on the audio tracks), analysed once and saved "
                       "in the project with the user's corrections, then laid onto the timeline through each clip's trim, "
                       "speed and position — moving or trimming clips re-maps it without analysing again. With no such "
                       "clip it renders the mix over the range instead (not saved). BLOCKS while a new file is analysed "
                       "(a few seconds; up to a minute or two when the beat-this-model or stem-model addon runs). Returns detector (dsp or beat-this), bpm, confidence, beatsPerBar, beats and downbeats (timeline seconds in "
                       "[start, start+duration)), salience (0..1 per beat, parallel to beats: bar lines and accents "
                       "score high), firstDownbeat (index into beats), onsetCount, and onsets [{at, s}] only with "
                       "include_onsets. duration 4 to 600. WARNING: bpm 0 means no trustworthy tempo — beats is empty, "
                       "but unit:\"onset\" still works everywhere a grid is accepted. cached:true means the file was "
                       "already analysed (force re-analyses). Returns conflict when an analysis is already running. Long "
                       "lists are trimmed to 2000 beats / 500 strongest onsets, flagged as truncated. Call "
                       "set_beat_layers next to make these beats snap targets. See analyze_rhythm for sections, drops, "
                       "hits and energy and correct_beats to fix the grid.",
    }));
    ops.append(makeOp<&McpDispatcher::opAnalyzeRhythm>({
        .name = "analyze_rhythm",
        .toolbox = "audio",
        .when = "Beats, sections, drops, hits",
        .description = "The full rhythm map of a clip's music file with the user's corrections applied. With clip: that "
                       "clip's part of the file in timeline seconds. With source (asset id or path): the whole file in "
                       "file seconds. With neither: the beat source's grid on the timeline. Analyses the file first when "
                       "needed (BLOCKS a few seconds; up to a minute or two when the beat-this-model or stem-model addon runs). Always returns {rhythmic, bpm, confidence, beatsPerBar, "
                       "detector, corrected, start, duration, times}; parts picks arrays: beats {t, salience, bar "
                       "(-1 before the first bar line), beat (0 = downbeat)} + downbeats; onsets {t, s}; hits "
                       "{kick|snare|hat: {t, s}}; sections [{start, end, kind, group, energy}]; drops [t]; energy "
                       "{rate, start, values} (0..1). Default beats, sections and drops. rhythmic:false means no steady "
                       "beat (ambient, speech): beats is empty, the rest still works.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCorrectBeats>({
        .name = "correct_beats",
        .toolbox = "audio",
        .when = "Fix a wrong beat grid",
        .description = "Correct the saved beat grid of a music file: shift the grid, half or double the tempo, add or "
                       "remove single beats, move the bar line (downbeat_shift) or set the meter (beats_per_bar). Names "
                       "the file by clip (times are timeline seconds), by source (file seconds), or neither for the beat "
                       "source. Analyses the file first when needed. shift and downbeat_shift add to what was set before; "
                       "tempo_scale and beats_per_bar replace it; reset clears everything first. Corrections survive "
                       "re-analysis of the same file and apply to every clip that plays it. Returns {bpm, beatsPerBar, "
                       "beats, corrections, ignored_add, ignored_remove} — ignored times matched no beat to remove or "
                       "already had one. One undo step. Check the result with analyze_rhythm or detect_beats.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetBeatSource>({
        .name = "set_beat_source",
        .toolbox = "audio",
        .when = "Pick the music clip",
        .description = "Choose the clip whose file drives the beat grid (detect_beats, snapping, effect templates), when "
                       "the automatic choice — the file with the most audio on the audio tracks — is not the music. "
                       "automatic:true goes back to it. Saved with the project; one undo step. Returns {picked, source, "
                       "mode}: source is the clip now driving the grid, mode \"mix\" when none is (the grid then "
                       "renders the mix).",
    }));
    ops.append(makeOp<&McpDispatcher::opSetBeatLayers>({
        .name = "set_beat_layers",
        .toolbox = "audio",
        .when = "Arm beat snapping",
        .description = "Show or hide the detected beat grid and onset markers. SIDE EFFECT, and the reason to "
                       "call it: only visible layers become snap targets, so with grid:true every later "
                       "place_clip, move_clip and move_to_track magnets to the nearest beat within 150 ms, and "
                       "so do the user's own drags. Turn it off to place something at an exact time instead. "
                       "Onsets are thinned against beats so a dense track still leaves un-snapped positions. "
                       "Returns the resulting flags plus snapTargets and snapEnabled — snapping does nothing "
                       "when snapEnabled is false.",
    }));
    ops.append(makeOp<&McpDispatcher::opBookmarkBeats>({
        .name = "bookmark_beats",
        .toolbox = "audio",
        .when = "Beats as markers",
        .description = "Write the detected grid into the project as bookmarks, which persist with the project, "
                       "show in the bookmark lane, and are snap targets in their own right — this is how a grid "
                       "outlives the transient analysis. Skips any beat within 150 ms of an existing bookmark, "
                       "since stacked markers make the magnet ambiguous rather than stronger. Requires "
                       "detect_beats first. Returns {added}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSplitOnBeats>({
        .name = "split_on_beats",
        .toolbox = "audio",
        .when = "Cut to the beat",
        .description = "Split one clip at every grid time strictly inside it — the beat-cut edit. Requires "
                       "detect_beats first. Cuts run back to front so the clip id you passed stays valid "
                       "throughout; it ends up naming the FIRST piece. Returns clips (all resulting ids in "
                       "timeline order, including the original) and at (the times actually cut). One undo step "
                       "however many cuts it makes. min_gap drops cuts that would leave a sliver.",
    }));
    ops.append(makeOp<&McpDispatcher::opSnapClipsToBeats>({
        .name = "snap_clips_to_beats",
        .toolbox = "audio",
        .when = "Quantise to the grid",
        .description = "Move clip starts onto the nearest grid time. Requires detect_beats first. Pass clips "
                       "(a list of UUIDs) or track (every clip on that lane); clips wins when both are given. "
                       "Clips further than max_distance from any grid time are left alone and reported in "
                       "skipped. WARNING: the placed time can still differ from the beat — overlap resolution "
                       "pushes a clip to the next free gap when overlap is off — so read the `to` values back "
                       "rather than assuming. One undo step for the whole pass.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddBeatMarkers>({
        .name = "add_beat_markers",
        .toolbox = "audio",
        .when = "Beat markers on a music clip",
        .description = "Mark the beats of ONE audio or video clip (its own sound, not the mix) as project markers. "
                       "BLOCKS a few seconds; no detect_beats needed. every: 1 each beat, 2 each second beat, 0 one "
                       "per bar, counted from the first bar line. Uses the saved, corrected grid of the clip's file. Returns {added, beats, bpm, "
                       "confidence}; not_found when no steady beat. One undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opAutoCutToBeat>({
        .name = "auto_cut_to_beat",
        .toolbox = "audio",
        .when = "Cut clips together on the beat",
        .description = "Lay video and image clips (in timeline order) end to end on a NEW video track so each cut "
                       "lands on a beat of the music clip. BLOCKS while the music is analysed. Clips are trimmed to "
                       "their slot; shorter footage leaves a gap (short). Stops when the music ends; unused clips "
                       "stay put (unused). beats_per_cut 1, 2, 4 or 8; sync_downbeats cuts only on bar lines. "
                       "Returns {placed:[{clip, start, duration}], track, bpm, short, unused}. One undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetVolume>({
        .name = "set_volume",
        .toolbox = "audio",
        .when = "Make a clip louder or quieter, or keyframe a duck",
        .description = "Set a clip's volume. 1 is unity, 0 is silent, 2 is the maximum the mixer allows. "
                       "Without `at` this sets the clip's static level; with `at` it writes a keyframe at that "
                       "TIMELINE second, which is how you ramp or duck. WARNING: once a clip has any volume "
                       "keyframe, or with autoKey (record keyframes) on, a call without `at` updates the key at the "
                       "playhead, or adds one there, rather than flattening the animation — read the keys back with list_keyframes({prop:\"volume\"}). "
                       "Track-level volume does not exist; mute a whole lane with set_track, or hear one alone with its solo.",
    }));
    ops.append(makeOp<&McpDispatcher::opAdjustVolume>({
        .name = "adjust_volume",
        .toolbox = "audio",
        .when = "Make a clip louder or quieter by decibels, keeping its volume keys",
        .description = "Shift the clip's whole volume (every key) by gain_db decibels; keys clamp to 0..2. "
                       "Unlike set_volume this keeps the shape of a keyframed curve, the same as dragging the "
                       "volume line on the timeline. Returns {id, volume} with the volume at the clip's start.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipSpatial>({
        .name = "set_clip_spatial",
        .toolbox = "audio",
        .when = "Place a clip's sound around the listener (3D sound)",
        .description = "Turn on and place a clip's 3D sound. The listener is at the origin facing +z; x right, y up, z "
                       "forward, in metres. Give the position as x/y/z OR as direction (degrees, 0 ahead, + right), "
                       "height (degrees above the ears) and distance (0.2..30 m), not both; omitted parts keep their "
                       "value. width is the angle between the clip's left and right channel, room how much of it reaches "
                       "the room set by set_spatial_audio, orbit_* turn the position around the listener. Without `at` "
                       "this sets the static value, or updates the key under the playhead when the clip is animated "
                       "(autoKey on counts); with `at` (TIMELINE seconds) it writes keys at that time, all of x, y and "
                       "z when the position is given. While enabled it replaces the clip's and the track's pan. Works "
                       "on audio clips and video clips that have audio. Headphones mode (the default) is baked into "
                       "exports and sounds right only on headphones. Read keys back with list_keyframes({prop:\"spatialX\"}) "
                       "(spatialY, spatialZ, spatialWidth, spatialRoomSend). Returns the clip's spatial state. One undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSpatialAudio>({
        .name = "set_spatial_audio",
        .toolbox = "audio",
        .when = "Choose headphones or speakers, the room and the ears for 3D sound",
        .description = "Set how the project plays 3D sound, the same for every clip: output headphones (binaural, the "
                       "default; baked into exports) or speakers (equal-power panning), room none, smallRoom, "
                       "livingRoom (the default), studio, hall, cathedral or outdoors, and ears, the head the headphones "
                       "mode is heard through (an id from ears_sets; people hear direction differently, so the user "
                       "picks the set where front sounds in front). At least one field is required; omitted fields "
                       "keep their value. Returns {output, room, ears, ears_sets, ears_missing?}; ears_missing means "
                       "the project's ears are not on this computer and the standard ones play. One undo step per field.",
    }));
    ops.append(makeOp<&McpDispatcher::opManageEars>({
        .name = "manage_ears",
        .toolbox = "audio",
        .when = "Import, rename or remove ears (SOFA head models)",
        .description = "import reads a .sofa file (BLOCKS for seconds), keeps a converted copy, and chooses it for the "
                       "project, the same file always getting the same id. rename and remove take the id of imported "
                       "ears; the built-in ones cannot change. Removing the ears the project uses keeps its id, "
                       "ears_missing shows and the standard ears play until they are imported again. Returns the "
                       "set_spatial_audio state, plus id for an import.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opClearBeatAnalysis>({
        .name = "clear_beat_analysis",
        .toolbox = "audio",
        .when = "Drop the beat grid",
        .description = "Hide the beat grid and its snap layers. The analysed rhythm and the corrections stay in the project, "
                       "so the next detect_beats returns at once.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDetectSilence>({
        .name = "detect_silence",
        .toolbox = "audio",
        .when = "Find dead air",
        .description = "Find ranges with no speech. method \"energy\" (default) thresholds speech-band amplitude; "
                       "\"vad\" uses the Silero voice-activity model (addon vad-model), which ignores music, "
                       "breath and room noise that energy mistakes for speech. BLOCKS. Pass clip for that clip, "
                       "or start+duration for the mixed timeline. Returns {ranges:[{start,end}], threshold, "
                       "source, method} in timeline seconds.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveSilence>({
        .name = "remove_silence",
        .toolbox = "audio",
        .when = "Cut dead air in one step",
        .description = "Cut the silences out of a clip (or every clip on a track) and ripple what follows. Linked "
                       "audio/video are cut together. Each cut edge gets a short audio-only de-click ramp. One "
                       "undo step. Returns {removed:[{start,end}] (timeline seconds before the edit), clips:[surviving ids]}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAnalyzeLoudness>({
        .name = "analyze_loudness",
        .toolbox = "audio",
        .when = "Measure LUFS and true peak",
        .description = "Integrated loudness (EBU R128 / BS.1770) plus a 4×-interpolated true-peak estimate. Pass "
                       "clip or start+duration. BLOCKS. Returns {lufs, true_peak_db, duration}.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioMeasure>({
        .name = "audio_measure",
        .toolbox = "audio",
        .when = "Full loudness report",
        .description = "Everything a loudness meter shows over a range: integrated LUFS, loudness range (LRA, needs 6 s), "
                       "4x-oversampled true peak, sample peak, loudest momentary (0.4 s) and short-term (3 s) readings, "
                       "clipping runs, and gaps (0.1 s loudness under max(-60, integrated-20) LUFS for at least 0.25 s: "
                       "{start,end,level_lufs,kind:digital silence|near silence|drop,where?:lead-in|tail|whole file}). "
                       "curve:true adds the momentary and short-term LUFS curves (thinned to 600 points; dt says the step). "
                       "Three modes like get_waveform: clip (or track+index) measures that clip through its volume and fades "
                       "on the timeline, asset a media file in source seconds (omit duration for the whole file), neither "
                       "(with start and duration) the MIXED TIMELINE as it would export, master clipper off. Range is capped at "
                       "3600 s. BLOCKS. A missing lufs/lra/true_peak_db key means it cannot be computed (all gated out, too "
                       "short, or digital silence — then silent:true).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioEvents>({
        .name = "audio_events",
        .toolbox = "audio",
        .when = "Find the hits and swells",
        .description = "Sound events in a range: transient hits (superflux onsets on a 96-band log-mel, refined to the attack "
                       "on 1 ms envelopes, so at is where the sound actually begins) and swells (whoosh / riser build-ups, "
                       "timed at their peak). Each event has strength 0..1, level_db (dBFS peak), prominence_db (rise of the "
                       "K-weighted level over the bed just before — the number to rank by; a hit after silence is huge), band "
                       "(full, low < 200 Hz, high > 2 kHz) and length_ms. Use it to find where a sound effect lands, what is "
                       "loud enough to be an accent, or to place a cut on a hit. Same clip / asset / timeline modes as "
                       "audio_measure; range capped at 600 s. BLOCKS. Returns {n, swells, truncated, events:[{at,kind:hit|swell,"
                       "strength,level_db,prominence_db,band,length_ms}]} in chronological order; over limit keeps the most "
                       "prominent. Dense music always has some onset nearby, so read audio_sync's chance figures before "
                       "trusting a match.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioSync>({
        .name = "audio_sync",
        .toolbox = "audio",
        .when = "Check sound lands on the cuts",
        .description = "For each cut, the audio event that answers it. Cuts are the video-track clip boundaries inside the "
                       "range, or pass at:[…] for explicit times (required in asset mode, which has no timeline). status: ok = "
                       "an onset within tolerance_ms; near = within 100 ms; swell = a build-up peaking within 300 ms; peak = no "
                       "onset, only a soft level peak within 150 ms (check it); off = only a strong onset within 250 ms; "
                       "no_sound = nothing. offset_ms = sound minus picture (negative = sound early). stats carry hit rates "
                       "next to chance_* — what random cue times would score at this event density — and accent_* for strong "
                       "accents only (>= 6 dB over the bed, top 20%): on a dense mix read those, a plain hit rate means little "
                       "when chance is high. no_sound lists the cuts with no hit. Same clip / asset / timeline modes as "
                       "audio_measure; range capped at 600 s; at beyond 400 cues is trimmed (truncated:true). BLOCKS. Fix a "
                       "miss by moving the sound clip by offset_ms.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioTag>({
        .name = "audio_tag",
        .toolbox = "audio",
        .when = "Name the sounds and sections",
        .description = "What a range sounds like, from the audio.clap addon (and audio.ast for speech and music). sections: the "
                       "range cut where the sound changes (3 s windows merged while neighbours stay alike, split at strong "
                       "timbre or level changes), each with a label (genre, instruments, mood, 'also:' sources from AST, ambience, "
                       "voice), the top two vocabulary tags per category (music_genre, music_mood, instruments, ambience, voice) "
                       "with z, and speech / music / silence probabilities. events: the most important hits and swells of "
                       "audio_events (limit of them; those at a cut first), each with sound (WHOOSH, RISER, HIT, KEY, UI, STEP, "
                       "FOLEY, NOTE, DRUM, VOICE), label, the top 3 sound tags with z, exposed (>= 12 dB over its bed, so the tag "
                       "is more reliable) and sounds_like (calibrated vocabulary terms with verdict strong|plausible|weak). "
                       "Tags on music mixes are guesses; trust exposed hits and z >= 2.5 sections. Same clip / asset / timeline "
                       "modes as audio_measure; range capped at 600 s. BLOCKS (about a second per tagged event and per 2 s of "
                       "section; a minute of audio takes tens of seconds on CPU). Missing addons return addon_missing.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioFind>({
        .name = "audio_find",
        .toolbox = "audio",
        .when = "Find a sound by name",
        .description = "Where in a range a described sound happens. term is one of the 322 vocabulary terms (sound, music "
                       "and ambience descriptions such as \"heavy rain\", \"a fast whoosh\", \"applause\", \"crisp hi-hats\"), or "
                       "words that all appear in one (\"whoosh\" picks the shortest such term); the reply's term is the one used. "
                       "There is no free-text search: anything else returns error unknown_term with the closest vocabulary terms in "
                       "closest. Sliding windows plus excerpts around the strongest hits are scored with the calibrated CLAP "
                       "match. Returns moments:[{start,end,z,cosine,verdict,source:window|event}] best first, non-overlapping, "
                       "in the scope's seconds (timeline seconds, or source seconds in asset mode). z >= 3 strong (right 98% of "
                       "the time on a held-out set), 2.5 plausible, 2 weak, below 2 nothing in this range sounds like the term. "
                       "Same clip / asset / timeline modes as audio_measure; range capped at 600 s. BLOCKS (up to ~90 model "
                       "runs). Needs the audio.clap addon (addon_missing otherwise).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioRank>({
        .name = "audio_rank",
        .toolbox = "audio",
        .when = "Rank media by a sound",
        .description = "Rank media-bin audio and video assets by how well their sound matches one vocabulary term (same terms as "
                       "audio_find; unknown_term lists the closest). Each file is embedded from up to six 10 s windows spread "
                       "over it. Returns results:[{asset,name,z,cosine,verdict,near_silent,sounds_most_like}] best first; "
                       "near-silent files (peak under -60 dBFS) rank last with verdict no match. z >= 3 strong, 2.5 plausible, "
                       "2 weak. Pick a sound effect or a clip from the bin by what it sounds like. Files without an audio track "
                       "are listed in skipped_no_audio. At most 100 assets per call. BLOCKS (roughly a second per asset). Needs "
                       "the audio.clap addon.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioPresence>({
        .name = "audio_presence",
        .toolbox = "audio",
        .when = "Where speech and music are",
        .description = "Speech, music and silence along a range, from the audio.ast addon (AudioSet classifier, 5.12 s windows "
                       "every 2.56 s). Returns segments:[{start,end,kind}] with kind speech | music | speech+music | silence | "
                       "other (sound that is neither), plus speech_seconds, music_seconds and silence_seconds. Music under "
                       "speech reads as speech+music. A window counts as speech or music from probability 0.3. Use it to find "
                       "where dialogue is before ducking music, or where nothing is said. Same clip / asset / timeline modes as "
                       "audio_measure; range capped at 600 s. BLOCKS. Needs the audio.ast addon.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAudioSheet>({
        .name = "audio_sheet",
        .toolbox = "audio",
        .when = "See the soundtrack",
        .description = "One annotated image of the sound over a range, on a shared time axis: a frame after each cut, "
                       "labelled hits and swells, a 30 Hz-16 kHz spectrogram (silence is black), the waveform, momentary and "
                       "short-term loudness with the integrated level and gaps shaded yellow, beat ticks, and a marker per cut "
                       "coloured by sync (green onset within tolerance, amber within 100 ms, blue swell, violet level peak "
                       "only, red no hit) with dashed cut lines through every lane. Use it to judge a whole mix at a glance "
                       "— where the sound dies, what clips, whether hits land on the cuts. Same clip / asset / timeline modes "
                       "as audio_measure; range capped at 600 s (zoom with start+duration). BLOCKS. Returns a summary, the "
                       "measure numbers, events, cuts, sync stats and items (as audio_measure / audio_sync) and an inline "
                       "JPEG (long edge <= 1600 px); return:\"path\" writes the full-width PNG to this session's agent-image cache "
                       "folder (deleted when Drift quits, or swept after a day if it crashed; import_media copies it into the project) and returns its path instead. Asset mode draws frames only for video files and only at the "
                       "at times. With the audio.clap / audio.ast addons installed the sheet also gets a sections lane, sound "
                       "names on the hits and a speech / music lane (tags:false skips that and its model time; the reply then "
                       "carries sections, tagged_events and presence, or tags_missing naming the addons to install). image "
                       "result cannot run inside apply unless return is path.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opNormalizeVolume>({
        .name = "normalize_volume",
        .toolbox = "audio",
        .when = "Match a LUFS target",
        .description = "Measure the clip, then set its scalar volume so integrated loudness matches target_lufs. "
                       "Clamped to 0..2.",
    }));
    ops.append(makeOp<&McpDispatcher::opDuckUnder>({
        .name = "duck_under",
        .toolbox = "audio",
        .when = "Lower music under speech",
        .description = "Write volume keyframes on this (music) clip that dip whenever speech is present on "
                       "over_track or over_clips (all other tracks are ignored). Speech is found with the "
                       "Silero voice model when installed (method auto/vad), otherwise by loudness (energy). "
                       "amount is the volume multiplier during speech, or give reduce_db. Pauses shorter than "
                       "hold + attack + release stay ducked. Re-running replaces the previous pass. One undo "
                       "step. Returns {keys, speech, rest, ducked, method}.",
    }));
}

} // namespace drift::mcp
