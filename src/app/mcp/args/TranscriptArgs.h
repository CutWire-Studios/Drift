#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <variant>
#include <vector>

// Args of the transcript toolbox's ops, registered in TranscriptOps.cpp.

namespace drift::mcp {

enum class TranscribeEngine { local, elevenlabs };
enum class TranscriptView { phrases, words, text };
enum class TranscriptInclude { fillers, events };
enum class CutWordsMatch { word, phrase };
enum class CutWordsSnap { boundary, silence };

struct TranscribeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> asset;
    std::optional<std::vector<QString>> clips;
    std::optional<TranscribeEngine> engine;
    std::optional<QString> language;
    std::optional<bool> diarize;
    std::optional<int> num_speakers;
    std::optional<bool> align;
    std::optional<std::vector<QString>> keyterms;
    std::optional<bool> force;
};

struct GetTranscriptArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> asset;
    std::optional<double> start;
    std::optional<double> end;
    std::optional<TranscriptView> view;
    std::optional<double> break_on_silence;
    std::optional<int> max_words;
    std::optional<QList<TranscriptInclude>> include;
    std::optional<int> offset;
    std::optional<int> limit;
};

struct CutWordsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QList<QList<int>>> words;
    // A word or phrase, or a list of them.
    std::optional<std::variant<QString, std::vector<QString>>> text;
    std::optional<CutWordsMatch> match;
    std::optional<CutWordsSnap> snap;
    std::optional<double> padding;
    std::optional<double> declick;
    std::optional<bool> dry_run;
};

struct KeepRange
{
    double start{};
    double end{};
};

struct KeepRangesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QList<KeepRange> ranges;
    std::optional<double> padding;
    std::optional<double> declick;
    std::optional<bool> ripple;
};

struct AssembleTake
{
    QString asset;
    double start{};
    double end{};
};

struct AssembleArgs
{
    QList<AssembleTake> edl;
    std::optional<int> track;
    std::optional<double> at;
    std::optional<double> padding;
    std::optional<double> declick;
};

struct DiarizeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> asset;
    std::optional<int> num_speakers;
    std::optional<double> threshold;
    std::optional<double> min_on;
    std::optional<double> min_off;
};

} // namespace drift::mcp
