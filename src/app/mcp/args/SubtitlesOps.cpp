#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/SubtitlesArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::AddSubtitleClipArgs>
{
    schema at{.description = "Start seconds (default: playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::ImportSubtitleFileArgs>
{
    schema path{.description = "Absolute .srt or .vtt path"};
    schema at{.description = "Start seconds (default: playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::ImportSubtitleIntoClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema path{.description = "Absolute .srt or .vtt path"};
};

template <>
struct glz::json_schema<drift::mcp::ExportSubtitleFileArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema path{.description = "Absolute output path; extension picks the format"};
    schema timeline_times{.description = "Offset cues by the clip's start so they match the exported video"};
};

template <>
struct glz::json_schema<drift::mcp::SubtitleCueWordArgs>
{
    schema start{.description = "Seconds from cue start"};
    schema end{.description = "Seconds from cue start"};
    schema text{.description = "One word of text"};
    schema role{.description = "Word role 0-4", .minimum = 0.0, .maximum = 4.0};
    schema emoji{.description = "Emoji shown with the word"};
    schema confidence{.description = "Recognizer confidence 0..1", .minimum = 0.0, .maximum = 1.0};
    schema hidden{.description = "Hide this word"};
    schema locked{.description = "Keep this word when cues are rebuilt"};
    schema style{.description = "Per-word colour, scale, bold and italic"};
};

template <>
struct glz::json_schema<drift::mcp::SubtitleUpsertWordArgs>
{
    schema start{.description = "Seconds from cue start"};
    schema end{.description = "Seconds from cue start"};
    schema text{.description = "One word of text"};
    schema role{.description = "Word role 0-4 (2-4 emphasis); locks the word", .minimum = 0.0, .maximum = 4.0};
    schema emoji{.description = "Emoji shown with the word; locks it"};
    schema confidence{.description = "Recognizer confidence 0..1", .minimum = 0.0, .maximum = 1.0};
    schema hidden{.description = "Hide this word"};
    schema locked{.description = "Keep this word when cues are rebuilt"};
    schema style{.description = "Per-word colour, scale, bold and italic"};
};

template <>
struct glz::json_schema<drift::mcp::SubtitleCueArgs>
{
    schema start{.description = "Start seconds"};
    schema end{.description = "End seconds"};
    schema text{.description = "Caption"};
    schema words{.description = "Optional per-word timing"};
    schema styleId{.description = "Optional caption style pack for this cue"};
    schema styleOverride{.description = "Free-form per-cue style override"};
};

template <>
struct glz::json_schema<drift::mcp::SetSubtitleCuesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema cues{.description = "Full cue list; replaces the existing one"};
};

template <>
struct glz::json_schema<drift::mcp::UpsertSubtitleCueArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema text{.description = "Caption text, must be non-empty"};
    schema words{.description = "Per-word timing; omit to keep or interpolate"};
};

template <>
struct glz::json_schema<drift::mcp::SubtitleWordStyleArgs>
{
    schema color{.description = "#RRGGBB"};
    schema scale{.description = "Size factor, 1 = unchanged"};
    schema bold{.description = "Bold"};
    schema italic{.description = "Italic"};
};

template <>
struct glz::json_schema<drift::mcp::SetSubtitleWordArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema cue{.description = "Cue index", .minimum = 0.0, .maximum = 100000.0};
    schema word{.description = "Word index within the cue", .minimum = 0.0, .maximum = 10000.0};
    schema start{.description = "Seconds from cue start"};
    schema end{.description = "Seconds from cue start"};
    schema text{.description = "Replacement text, one token"};
    schema role{.description = "Word role -1 inherit, 0 base, 2-4 emphasis", .minimum = -1.0, .maximum = 4.0};
    schema emoji{.description = "Emoji shown with the word; empty clears"};
    schema hidden{.description = "Hide the word from the caption"};
    schema locked{.description = "Override the automatic lock"};
    schema style{.description = "Per-word look override; {} clears it"};
};

template <>
struct glz::json_schema<drift::mcp::SplitSubtitleCueArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema cue{.description = "Cue index", .minimum = 0.0, .maximum = 100000.0};
    schema word{.description = "First word of the new cue", .minimum = 1.0, .maximum = 10000.0};
};

template <>
struct glz::json_schema<drift::mcp::MergeSubtitleCuesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema cue{.description = "Index of the first cue", .minimum = 0.0, .maximum = 100000.0};
};

template <>
struct glz::json_schema<drift::mcp::GenerateSubtitlesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema language{.description = "Language id from list_whisper_languages; omitted auto-detects"};
    schema max_words_per_cue{.description = "Cap words per caption; omit or 0 for the recommended length. Short "
                                            "caps drift slightly out of sync."};
    schema clips{.description = "Video/audio clips to caption together"};
    schema start{.description = "Range start seconds (with track and end)"};
    schema end{.description = "Range end seconds (with track and start)"};
};

template <>
struct glz::json_schema<drift::mcp::ListCaptionStylesArgs>
{
    schema chip{.description = "Gallery chip; default all"};
    schema q{.description = "Case-insensitive substring over label and tags"};
};

template <>
struct glz::json_schema<drift::mcp::RunCaptionEmphasisArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema from{.description = "First cue index"};
    schema to{.description = "Last cue index"};
    schema emoji{.description = "Also place emoji"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyCaptionStyleArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema style{.description = "Style id from list_caption_styles; empty = none"};
    schema cues{.description = "Cue indices to restyle; omit for the whole clip"};
};

namespace drift::mcp {

void addSubtitlesOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opAddSubtitleClip>({
        .name = "add_subtitle_clip",
        .toolbox = "subtitles",
        .when = "Empty subtitle lane",
        .description = "Add an empty subtitle clip, creating a subtitle track when needed. Returns {id, track, "
                       "index}. Fill it with set_subtitle_cues or import_subtitle_into_clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opImportSubtitleFile>({
        .name = "import_subtitle_file",
        .toolbox = "subtitles",
        .when = "Bring an .srt/.vtt file in as a new subtitle clip",
        .description = "Import an .srt or .vtt file as a NEW subtitle clip. Returns {id, track, index}. Use "
                       "import_subtitle_into_clip to fill an existing clip instead.",
    }));
    ops.append(makeOp<&McpDispatcher::opImportSubtitleIntoClip>({
        .name = "import_subtitle_into_clip",
        .toolbox = "subtitles",
        .when = "Load into clip",
        .description = "Import a subtitle file into an existing subtitle clip, replacing its cues.",
    }));
    ops.append(makeOp<&McpDispatcher::opExportSubtitleFile>({
        .name = "export_subtitle_file",
        .toolbox = "subtitles",
        .when = "Save a subtitle clip's cues as .srt/.vtt",
        .description = "Write a subtitle clip's cues to a file. The format follows the path's extension "
                       "(.srt/.vtt). Cue times are clip-local unless timeline_times is true.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSubtitleCues>({
        .name = "set_subtitle_cues",
        .toolbox = "subtitles",
        .when = "Replace all cues",
        .description = "REPLACE every cue on a subtitle clip. This is not a merge — cues you leave out are "
                       "deleted, so read the current list from inspect({clips:true,cues:true}) or "
                       "inspect({clips:true,detail:true}).subtitleCues first when editing. Times "
                       "are seconds relative to the clip's start (clip-local). A cue without words keeps the "
                       "words, styleId and styleOverride of the existing cue at the same index, re-synced to "
                       "the new text.",
    }));
    ops.append(makeOp<&McpDispatcher::opUpsertSubtitleCue>({
        .name = "upsert_subtitle_cue",
        .toolbox = "subtitles",
        .when = "Edit cue at playhead",
        .description = "Set the text of the cue under the playhead, creating one if there is none. Uses the "
                       "playhead, not a time argument — seek first. Optional words give per-word timing.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSubtitleWord>({
        .name = "set_subtitle_word",
        .toolbox = "subtitles",
        .when = "Edit one caption word",
        .description = "Edit one word of a cue (cue and word are 0-based indices). Times are seconds from the "
                       "cue start and are clamped between the neighbouring words. Any of role, emoji, hidden, "
                       "style or times locks the word so auto emphasis leaves it alone, unless locked is "
                       "passed. An empty style {} clears the word's look override.",
    }));
    ops.append(makeOp<&McpDispatcher::opSplitSubtitleCue>({
        .name = "split_subtitle_cue",
        .toolbox = "subtitles",
        .when = "Split a cue before a word",
        .description = "Cut a cue in two before the given word (index 1 or more); the second cue starts at "
                       "that word's time.",
    }));
    ops.append(makeOp<&McpDispatcher::opMergeSubtitleCues>({
        .name = "merge_subtitle_cues",
        .toolbox = "subtitles",
        .when = "Merge a cue with the next one",
        .description = "Join a cue and the one after it into one cue, keeping per-word timing.",
    }));
    ops.append(makeOp<&McpDispatcher::opListWhisperLanguages>({
        .name = "list_whisper_languages",
        .toolbox = "subtitles",
        .when = "Pick a language id before generate_subtitles",
        .description = "Returns {languages:[{id, label}]}. Pass an id as generate_subtitles.language.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opGenerateSubtitles>({
        .name = "generate_subtitles",
        .toolbox = "subtitles",
        .when = "Auto transcribe, including word-by-word captions",
        .description = "Transcribe audio with Whisper into a new subtitle clip. Sources: clips (several "
                       "UUIDs), else track+start+end (every video/audio clip on that track in the range), else "
                       "one clip ref. Several sources produce ONE subtitle clip spanning them; they must not "
                       "overlap in time (bad_args). Async: returns {started:true} immediately — poll "
                       "inspect({detail:true}).jobs.subtitleGen.{active,progress,status} until active is "
                       "false. Cancel with cancel_subtitle_generation. For word-by-word captions pass "
                       "max_words_per_cue:1. Run this AFTER remove_silence — silence removal shifts the "
                       "timeline and would invalidate cue times.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelSubtitleGeneration>({
        .name = "cancel_subtitle_generation",
        .toolbox = "subtitles",
        .when = "Abort a running generate_subtitles",
        .description = "Cancel in-flight subtitle generation. Returns ok even when nothing was running; "
                       "confirm with inspect({detail:true}).jobs.subtitleGen.active.",
    }));
    ops.append(makeOp<&McpDispatcher::opListCaptionStyles>({
        .name = "list_caption_styles",
        .toolbox = "subtitles",
        .when = "Caption style gallery",
        .description = "Returns {styles:[{id, label, sampleText, tags, builtIn, fromAddon}], n}. chip is one of "
                       "all, trending, word-pop, karaoke, box, minimal, emoji, cinematic, mine, addons "
                       "(default all); q matches label and tags. Pass an id to apply_caption_style.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRunCaptionEmphasis>({
        .name = "run_caption_emphasis",
        .toolbox = "subtitles",
        .when = "Auto emphasis and emoji",
        .description = "Score the words of a subtitle clip and give the key ones an emphasis role (2-4; "
                       "keywords, numbers, names). from/to are 0-based cue indices (default all). emoji also "
                       "places at most one emoji per caption page. Words set by hand or by upsert_subtitle_cue "
                       "are locked and kept.",
    }));
    ops.append(makeOp<&McpDispatcher::opApplyCaptionStyle>({
        .name = "apply_caption_style",
        .toolbox = "subtitles",
        .when = "Style captions per clip or cue",
        .description = "Apply a caption style id from list_caption_styles to a subtitle clip: its look, word "
                       "paging (page, accumulate, single word, karaoke line), case, position. With cues "
                       "(0-based indices) only those cues switch style and override the clip's; an empty style "
                       "clears them. An empty style without cues is No style, the plain subtitle look.",
    }));
}

} // namespace drift::mcp
