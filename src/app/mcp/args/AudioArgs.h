#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <variant>
#include <vector>

// Args of the audio toolbox's ops, registered in AudioOps.cpp.

namespace drift::mcp {

// An asset by id or name (string) or by bin index (number).
using AudioAssetRef = std::variant<int, QString>;

enum class BeatUnit { beat, bar, onset };
enum class RhythmPart { beats, onsets, hits, sections, drops, energy };
enum class RhythmMethod { auto_, dsp };
enum class SilenceMethod { energy, vad };
enum class SheetReturn { image, path };
enum class SpatialOutputName { headphones, speakers };
enum class EarsAction { import_, rename, remove };
enum class SpatialRoomName { none, smallRoom, livingRoom, studio, hall, cathedral, outdoors };

struct AudioSummaryArgs
{
};

struct GetWaveformArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<bool> image;
    std::optional<int> width;
    std::optional<int> height;
    std::optional<bool> words;
    std::optional<bool> spectrogram;
    std::optional<int> summary_buckets;
    std::optional<double> start;
    std::optional<double> duration;
    std::optional<int> buckets;
};

struct DetectBeatsArgs
{
    std::optional<double> start;
    double duration{};
    std::optional<bool> force;
    std::optional<bool> include_onsets;
    std::optional<RhythmMethod> method;
};

struct AnalyzeRhythmArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> source;
    std::optional<std::vector<RhythmPart>> parts;
    std::optional<bool> force;
    std::optional<RhythmMethod> method;
};

struct CorrectBeatsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> source;
    std::optional<double> shift;
    std::optional<double> tempo_scale;
    std::optional<std::vector<double>> add;
    std::optional<std::vector<double>> remove;
    std::optional<int> downbeat_shift;
    std::optional<int> beats_per_bar;
    std::optional<bool> reset;
};

struct SetBeatSourceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> automatic;
};

struct SetBeatLayersArgs
{
    std::optional<bool> grid;
    std::optional<bool> onsets;
};

struct BookmarkBeatsArgs
{
    std::optional<BeatUnit> unit;
    std::optional<double> start;
    std::optional<double> duration;
    std::optional<double> min_strength;
    std::optional<QString> label;
};

struct SplitOnBeatsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<BeatUnit> unit;
    std::optional<double> min_strength;
    std::optional<double> min_gap;
};

struct SnapClipsToBeatsArgs
{
    std::optional<std::vector<QString>> clips;
    std::optional<BeatUnit> unit;
    std::optional<double> min_strength;
    std::optional<double> max_distance;
    std::optional<int> track;
};

struct AddBeatMarkersArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> every;
};

struct AutoCutToBeatArgs
{
    QString music;
    QStringList clips;
    std::optional<int> beats_per_cut;
    std::optional<bool> from_playhead;
    std::optional<bool> sync_downbeats;
};

struct SetVolumeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double value{};
    std::optional<double> at;
};

struct SetClipSpatialArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> enabled;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> z;
    std::optional<double> direction;
    std::optional<double> height;
    std::optional<double> distance;
    std::optional<double> width;
    std::optional<double> room;
    std::optional<bool> orbit;
    std::optional<double> orbit_seconds_per_turn;
    std::optional<bool> orbit_clockwise;
    std::optional<double> orbit_phase_degrees;
    std::optional<double> at;
};

struct SetSpatialAudioArgs
{
    std::optional<SpatialOutputName> output;
    std::optional<SpatialRoomName> room;
    std::optional<QString> ears;
};

struct ManageEarsArgs
{
    EarsAction action{};
    std::optional<QString> path;
    std::optional<QString> id;
    std::optional<QString> name;
};

struct AdjustVolumeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double gain_db{};
};

struct ClearBeatAnalysisArgs
{
};

struct DetectSilenceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> start;
    std::optional<double> duration;
    std::optional<SilenceMethod> method;
    std::optional<double> threshold;
    std::optional<double> min_duration;
    std::optional<double> padding;
};

struct RemoveSilenceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<SilenceMethod> method;
    std::optional<double> threshold;
    std::optional<double> min_duration;
    std::optional<double> padding;
    std::optional<double> declick;
};

struct AnalyzeLoudnessArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioMeasureArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<bool> curve;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioEventsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<int> limit;
    std::optional<double> min_prominence_db;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioSyncArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<QList<double>> at;
    std::optional<double> tolerance_ms;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioTagArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<int> limit;
    std::optional<bool> sections;
    std::optional<QList<double>> at;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioFindArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString term;
    std::optional<AudioAssetRef> asset;
    std::optional<int> top;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioRankArgs
{
    QString term;
    std::optional<QList<AudioAssetRef>> assets;
    std::optional<int> top;
};

struct AudioPresenceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<double> start;
    std::optional<double> duration;
};

struct AudioSheetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<AudioAssetRef> asset;
    std::optional<QList<double>> at;
    std::optional<bool> frames;
    std::optional<bool> tags;
    std::optional<int> width;
    std::optional<SheetReturn> return_;
    std::optional<double> start;
    std::optional<double> duration;
};

struct NormalizeVolumeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> target_lufs;
};

struct DuckUnderArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> over_track;
    std::optional<std::vector<QString>> over_clips;
    std::optional<double> amount;
    std::optional<double> attack;
    std::optional<double> release;
    std::optional<double> reduce_db;
    std::optional<double> hold;
    std::optional<double> sensitivity;
    std::optional<QString> method;
};

} // namespace drift::mcp
