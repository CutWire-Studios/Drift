#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>
#include <QVariantMap>

#include <optional>
#include <vector>

// Args of the subtitles toolbox's ops, registered in SubtitlesOps.cpp.

namespace drift::mcp {

struct AddSubtitleClipArgs
{
    std::optional<double> at;
};

struct ImportSubtitleFileArgs
{
    QString path;
    std::optional<double> at;
};

struct ImportSubtitleIntoClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString path;
};

struct ExportSubtitleFileArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString path;
    std::optional<bool> timeline_times;
};

struct SubtitleWordStyleArgs
{
    std::optional<QString> color;
    std::optional<double> scale;
    std::optional<bool> bold;
    std::optional<bool> italic;
};

// One word of a cue, in set_subtitle_cues.
struct SubtitleCueWordArgs
{
    std::optional<double> start;
    std::optional<double> end;
    std::optional<QString> text;
    std::optional<int> role;
    std::optional<QString> emoji;
    std::optional<double> confidence;
    std::optional<bool> hidden;
    std::optional<bool> locked;
    std::optional<SubtitleWordStyleArgs> style;
};

// One word of upsert_subtitle_cue's cue; the same fields as SubtitleCueWordArgs.
struct SubtitleUpsertWordArgs
{
    std::optional<double> start;
    std::optional<double> end;
    std::optional<QString> text;
    std::optional<int> role;
    std::optional<QString> emoji;
    std::optional<double> confidence;
    std::optional<bool> hidden;
    std::optional<bool> locked;
    std::optional<SubtitleWordStyleArgs> style;
};

struct SubtitleCueArgs
{
    std::optional<double> start;
    std::optional<double> end;
    std::optional<QString> text;
    std::optional<QList<SubtitleCueWordArgs>> words;
    std::optional<QString> styleId;
    // Free-form: the keys are the caption style's own.
    std::optional<QVariantMap> styleOverride;
};

struct SetSubtitleCuesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QList<SubtitleCueArgs> cues;
};

struct UpsertSubtitleCueArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString text;
    std::optional<QList<SubtitleUpsertWordArgs>> words;
};

struct SetSubtitleWordArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int cue{};
    int word{};
    std::optional<double> start;
    std::optional<double> end;
    std::optional<QString> text;
    std::optional<int> role;
    std::optional<QString> emoji;
    std::optional<bool> hidden;
    std::optional<bool> locked;
    std::optional<SubtitleWordStyleArgs> style;
};

struct SplitSubtitleCueArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int cue{};
    int word{};
};

struct MergeSubtitleCuesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int cue{};
};

struct ListWhisperLanguagesArgs
{
};

struct GenerateSubtitlesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> language;
    std::optional<int> max_words_per_cue;
    std::optional<std::vector<QString>> clips;
    std::optional<double> start;
    std::optional<double> end;
};

struct CancelSubtitleGenerationArgs
{
};

struct ListCaptionStylesArgs
{
    std::optional<QString> chip;
    std::optional<QString> q;
};

struct RunCaptionEmphasisArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> from;
    std::optional<int> to;
    std::optional<bool> emoji;
};

struct ApplyCaptionStyleArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> style;
    std::optional<QList<int>> cues;
};

} // namespace drift::mcp
