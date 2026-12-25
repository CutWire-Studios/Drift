#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/TranscriptArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::TranscribeEngine>
{
    using enum drift::mcp::TranscribeEngine;
    static constexpr auto value = glz::enumerate(local, elevenlabs);
};

template <>
struct glz::meta<drift::mcp::TranscriptView>
{
    using enum drift::mcp::TranscriptView;
    static constexpr auto value = glz::enumerate(phrases, words, text);
};

template <>
struct glz::meta<drift::mcp::TranscriptInclude>
{
    using enum drift::mcp::TranscriptInclude;
    static constexpr auto value = glz::enumerate(fillers, events);
};

template <>
struct glz::meta<drift::mcp::CutWordsMatch>
{
    using enum drift::mcp::CutWordsMatch;
    static constexpr auto value = glz::enumerate(word, phrase);
};

template <>
struct glz::meta<drift::mcp::CutWordsSnap>
{
    using enum drift::mcp::CutWordsSnap;
    static constexpr auto value = glz::enumerate(boundary, silence);
};

template <>
struct glz::json_schema<drift::mcp::TranscribeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id (alternative to clip)"};
    schema clips{.description = "Transcribe each clip's media"};
    schema engine{.description = "Transcriber", .defaultValue = std::string_view("local")};
    schema language{.description = "Language code (en, de, …); omit to auto-detect"};
    schema diarize{.description = "Label who speaks each word (local needs diarize-model)", .defaultValue = false};
    schema num_speakers{.description = "Known speaker count; helps diarization"};
    schema align{.description = "local: measure word timings with the aligner when one is installed",
                 .defaultValue = true};
    schema keyterms{.description = "elevenlabs: names and jargon to bias recognition toward"};
    schema force{.description = "Re-transcribe even if a transcript exists", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::GetTranscriptArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id"};
    schema start{.description = "Timeline start seconds (range mode)"};
    schema end{.description = "Timeline end seconds (range mode)"};
    schema view{.description = "Shape of the answer", .defaultValue = std::string_view("phrases")};
    schema break_on_silence{.description = "phrases: start a new line after a gap this long (s)",
                            .defaultValue = 0.7};
    schema max_words{.description = "phrases: cap words per line"};
    schema include{.description = "Only these extra token kinds (default: all)"};
    schema offset{.description = "First entry to return"};
    schema limit{.description = "Entries per page (phrases 200, words 400)"};
};

template <>
struct glz::json_schema<drift::mcp::CutWordsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema words{.description = "Runs of word indices to remove, each [i, j] inclusive"};
    schema text{.description = "A word or phrase (or a list) to remove wherever it is said in this clip"};
    schema match{.description = "text matches single words, or the whole phrase in order",
                 .defaultValue = std::string_view("word")};
    schema snap{.description = "Where in each gap to cut", .defaultValue = std::string_view("boundary")};
    schema padding{.description = "Air kept beside remaining words, seconds (0.03–0.2)",
                   .defaultValue = 0.05,
                   .minimum = 0.03,
                   .maximum = 0.2};
    schema declick{.description = "Audio ramp at each cut, seconds; 0 = off",
                   .defaultValue = 0.03,
                   .minimum = 0.0,
                   .maximum = 0.5};
    schema dry_run{.description = "Report the cuts without making them", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::KeepRange>
{
    schema start{.description = "Source seconds"};
    schema end{.description = "Source seconds"};
};

template <>
struct glz::json_schema<drift::mcp::KeepRangesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema ranges{.description = "Source ranges to keep, in play order"};
    schema padding{.description = "Seconds added to both ends of each range",
                   .defaultValue = 0.0,
                   .minimum = 0.0,
                   .maximum = 1.0};
    schema declick{.description = "Audio ramp at each cut, seconds; 0 = off",
                   .defaultValue = 0.03,
                   .minimum = 0.0,
                   .maximum = 0.5};
    schema ripple{.description = "Move later clips to follow the new length", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::AssembleTake>
{
    schema asset{.description = "Asset id"};
    schema start{.description = "Source seconds"};
    schema end{.description = "Source seconds"};
};

template <>
struct glz::json_schema<drift::mcp::AssembleArgs>
{
    schema edl{.description = "Ranges in play order"};
    schema track{.description = "Target track index"};
    schema at{.description = "Timeline seconds to start at (default: after the track's last clip)"};
    schema padding{.description = "Seconds added to both ends of each range",
                   .defaultValue = 0.0,
                   .minimum = 0.0,
                   .maximum = 1.0};
    schema declick{.description = "Audio ramp at each cut, seconds",
                   .defaultValue = 0.03,
                   .minimum = 0.0,
                   .maximum = 0.5};
};

template <>
struct glz::json_schema<drift::mcp::DiarizeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset{.description = "Asset id (alternative to clip)"};
    schema num_speakers{.description = "Known speaker count; otherwise estimated"};
    schema threshold{.description = "Cosine distance cut; lower finds more speakers",
                     .defaultValue = 0.5,
                     .minimum = 0.0,
                     .maximum = 2.0};
    schema min_on{.description = "Drop turns shorter than this (s)", .defaultValue = 0.3};
    schema min_off{.description = "Bridge same-speaker gaps shorter than this (s)", .defaultValue = 0.5};
};

namespace drift::mcp {

void addTranscriptOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opTranscribe>({
        .name = "transcribe",
        .toolbox = "transcript",
        .when = "Word-level transcript of a clip's media",
        .description = "Transcribe the whole source file behind an asset or clip, once: the result is stored "
                       "on the asset (in source time) and survives every later cut, trim, reorder and undo, so "
                       "get_transcript, cut_words and generate_subtitles reuse it. engine \"local\" = Whisper "
                       "+ word-timing aligner (align-model addon for the language) + Silero VAD when "
                       "installed; \"elevenlabs\" = Scribe, which keeps fillers (um, uh), tags audio events "
                       "and can label speakers (BILLABLE, needs the user's key). Async: returns {jobs:[{asset, "
                       "job_id}], cached:[asset]}; poll get_job. Already-transcribed media returns cached "
                       "unless force.",
    }));
    ops.append(makeOp<&McpDispatcher::opGetTranscript>({
        .name = "get_transcript",
        .toolbox = "transcript",
        .when = "Read what was said, with times",
        .description = "The primary way to read footage. Pass asset (source seconds), clip (timeline "
                       "seconds, only the part of the media that clip plays) or start+end (timeline, every "
                       "audible clip). view phrases (default): lines broken on silence >= break_on_silence or "
                       "speaker change, plus `compact` text \"[start-end] S1 text\" — the cheapest way to "
                       "read a whole take. view words: every word with a stable index i (into the asset's "
                       "transcript) for cut_words. Paginate with offset/limit; next_offset is set when more "
                       "remain. Fillers and audio events are included unless include narrows it. `stale` = "
                       "the source file changed since.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCutWords>({
        .name = "cut_words",
        .toolbox = "transcript",
        .when = "Cut words out of a clip",
        .description = "Remove words from a clip by transcript index ([i, j] runs from get_transcript view "
                       "words, stable across edits) or by text (\"um\", or match phrase for an exact word "
                       "sequence). Cuts land between words: snap boundary (default) also takes the pause "
                       "around the removed words, keeping `padding` of air beside the words that stay; snap "
                       "silence cuts at the quietest point of each gap instead. Linked audio/video are cut "
                       "together, what follows ripples, each cut gets a de-click ramp. One undo step. "
                       "dry_run returns the plan without editing. Returns {removed:[{start,end,text}] "
                       "(timeline, before the edit), removed_words, clips, delta}.",
    }));
    ops.append(makeOp<&McpDispatcher::opKeepRanges>({
        .name = "keep_ranges",
        .toolbox = "transcript",
        .when = "Keep only these source ranges of a clip",
        .description = "Rebuild a clip from source-time ranges, in the order given (reordering is fine): an "
                       "edit decision list for one clip. Ranges are source seconds (get_transcript({asset}) "
                       "times), padded by `padding`, may reach outside the clip's current trim, and touching "
                       "ranges play as one. Linked partners follow; later clips ripple; cut edges get a "
                       "de-click ramp. Refuses speed-ramped clips. One undo step. Returns {clips:[{id, "
                       "src_start, src_end, start, end}], duration, delta}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAssemble>({
        .name = "assemble",
        .toolbox = "transcript",
        .when = "Build a sequence from an edit decision list",
        .description = "Place takes from several assets back to back: edl [{asset, start, end}] in source "
                       "seconds, in play order (best take of each beat, any source). Appends to the end of "
                       "`track` (default: the usual track for the first asset) unless `at` is given; video "
                       "brings its linked audio. One undo step; nothing is left behind on failure. Returns "
                       "{clips:[{id, src_start, src_end, start, end}], track, end}.",
    }));
    ops.append(makeOp<&McpDispatcher::opDiarize>({
        .name = "diarize",
        .toolbox = "transcript",
        .when = "Who speaks when",
        .description = "Label speakers in an asset's (or clip's) whole source file with the local "
                       "diarize-model addon. Async: returns {job_id}; the job result is {speakers, "
                       "segments:[{start,end,speaker}]} in source seconds, and an existing transcript gets "
                       "its words labelled S1, S2… (read with get_transcript). transcribe({diarize:true}) "
                       "does both in one pass.",
    }));
}

} // namespace drift::mcp
