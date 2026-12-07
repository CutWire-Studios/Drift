#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

// The clip queries AppController answers for QML (and, where noted, MCP and the tests): trim
// previews, transform layer spans, move and replace targets, audio streams and the attributes
// clipboard. Field names and types are the keys and value types of the maps they replace.

// What trimming an edge to the requested time would do, without doing it. Only `ok` is set when
// the trim is refused. `rippleIds` are the clips that would move by `rippleDelta` seconds.
struct TrimPreview
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(bool changed MEMBER changed FINAL)
    Q_PROPERTY(int outcome MEMBER outcome FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double inPoint MEMBER inPoint FINAL)
    Q_PROPERTY(double outPoint MEMBER outPoint FINAL)
    Q_PROPERTY(QStringList rippleIds MEMBER rippleIds FINAL)
    Q_PROPERTY(double rippleDelta MEMBER rippleDelta FINAL)
public:
    bool ok = false;
    bool changed = false;
    int outcome = 0;
    double start = 0.0;
    double duration = 0.0;
    double inPoint = 0.0;
    double outPoint = 0.0;
    QStringList rippleIds;
    double rippleDelta = 0.0;
    bool operator==(const TrimPreview &) const = default;
};

// A clip's span on the timeline in seconds; both 0 when there is no such clip.
struct ClipTimeRange
{
    Q_GADGET
    Q_PROPERTY(double startSeconds MEMBER startSeconds FINAL)
    Q_PROPERTY(double endSeconds MEMBER endSeconds FINAL)
public:
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    bool operator==(const ClipTimeRange &) const = default;
};

// A track a clip could move to.
struct TrackChoice
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    int index = -1;
    QString name;
    bool operator==(const TrackChoice &) const = default;
};

// A bin asset that can stand in for a clip's media. `duration` is the bin's formatted length.
struct ReplaceCandidate
{
    Q_GADGET
    Q_PROPERTY(int assetIndex MEMBER assetIndex FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString duration MEMBER duration FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    int assetIndex = -1;
    QString name;
    QString kind;
    QString duration;
    QString thumbnail;
    bool operator==(const ReplaceCandidate &) const = default;
};

// One place a transform layer's span may end: on track `endIndex` (id `endId`), covering `count`
// transformable tracks from `firstIndex`. `kind` is "only", "range" or "all" (down to the lowest
// transformable track).
struct TransformSpanOption
{
    Q_GADGET
    Q_PROPERTY(QString endId MEMBER endId FINAL)
    Q_PROPERTY(int endIndex MEMBER endIndex FINAL)
    Q_PROPERTY(int firstIndex MEMBER firstIndex FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool current MEMBER current FINAL)
public:
    QString endId;
    int endIndex = -1;
    int firstIndex = -1;
    int count = 0;
    QString kind;
    bool current = false;
    bool operator==(const TransformSpanOption &) const = default;
};

// The tracks a transform layer covers. `endIndex` is -1 when the track is not a layer; `depth` is
// how many layers enclose this one.
struct TransformLayerCoverage
{
    Q_GADGET
    Q_PROPERTY(int endIndex MEMBER endIndex FINAL)
    Q_PROPERTY(QString endId MEMBER endId FINAL)
    Q_PROPERTY(QList<int> covers MEMBER covers FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(int depth MEMBER depth FINAL)
public:
    int endIndex = -1;
    QString endId;
    QList<int> covers;
    int count = 0;
    int depth = 0;
    bool operator==(const TransformLayerCoverage &) const = default;
};

// An audio stream of a clip's file. `index` is its position among the audio streams, which is
// what a clip's audioStreamIndex selects; `streamIndex` is the container's own.
struct AudioStreamView
{
    Q_GADGET
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(int streamIndex MEMBER streamIndex FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString language MEMBER language FINAL)
    Q_PROPERTY(QString codec MEMBER codec FINAL)
    Q_PROPERTY(int channels MEMBER channels FINAL)
    Q_PROPERTY(int sampleRate MEMBER sampleRate FINAL)
public:
    int index = 0;
    int streamIndex = 0;
    QString label;
    QString title;
    QString language;
    QString codec;
    int channels = 0;
    int sampleRate = 0;
    bool operator==(const AudioStreamView &) const = default;
};

// What the clip on the clipboard carries that Paste Attributes could apply, and how many clips it
// would go to. Only `hasClip` (false) is set when the clipboard is empty.
struct ClipboardAttributes
{
    Q_GADGET
    Q_PROPERTY(bool hasClip MEMBER hasClip FINAL)
    Q_PROPERTY(QString clipName MEMBER clipName FINAL)
    Q_PROPERTY(bool isVisual MEMBER isVisual FINAL)
    Q_PROPERTY(bool hasTransform MEMBER hasTransform FINAL)
    Q_PROPERTY(bool isAudioOrVideo MEMBER isAudioOrVideo FINAL)
    Q_PROPERTY(bool hasSpeed MEMBER hasSpeed FINAL)
    Q_PROPERTY(double speed MEMBER speed FINAL)
    Q_PROPERTY(bool hasSpeedCurve MEMBER hasSpeedCurve FINAL)
    Q_PROPERTY(bool reverse MEMBER reverse FINAL)
    Q_PROPERTY(bool hasVolume MEMBER hasVolume FINAL)
    Q_PROPERTY(bool hasEffects MEMBER hasEffects FINAL)
    Q_PROPERTY(int effectCount MEMBER effectCount FINAL)
    Q_PROPERTY(bool hasAudioEffects MEMBER hasAudioEffects FINAL)
    Q_PROPERTY(int audioEffectCount MEMBER audioEffectCount FINAL)
    Q_PROPERTY(bool hasTransitions MEMBER hasTransitions FINAL)
    Q_PROPERTY(int transitionCount MEMBER transitionCount FINAL)
    Q_PROPERTY(int targetClipCount MEMBER targetClipCount FINAL)
public:
    bool hasClip = false;
    QString clipName;
    bool isVisual = false;
    bool hasTransform = false;
    bool isAudioOrVideo = false;
    bool hasSpeed = false;
    double speed = 1.0;
    bool hasSpeedCurve = false;
    bool reverse = false;
    bool hasVolume = false;
    bool hasEffects = false;
    int effectCount = 0;
    bool hasAudioEffects = false;
    int audioEffectCount = 0;
    bool hasTransitions = false;
    int transitionCount = 0;
    int targetClipCount = 0;
    bool operator==(const ClipboardAttributes &) const = default;
};

// Which attributes Paste Attributes applies. `replaceEffects` replaces the targets' effect stacks
// instead of adding to them.
struct PasteAttributeOptions
{
    Q_GADGET
    Q_PROPERTY(bool transform MEMBER transform FINAL)
    Q_PROPERTY(bool speed MEMBER speed FINAL)
    Q_PROPERTY(bool volume MEMBER volume FINAL)
    Q_PROPERTY(bool effects MEMBER effects FINAL)
    Q_PROPERTY(bool audioEffects MEMBER audioEffects FINAL)
    Q_PROPERTY(bool transitions MEMBER transitions FINAL)
    Q_PROPERTY(bool replaceEffects MEMBER replaceEffects FINAL)
public:
    bool transform = false;
    bool speed = false;
    bool volume = false;
    bool effects = false;
    bool audioEffects = false;
    bool transitions = false;
    bool replaceEffects = false;
    bool operator==(const PasteAttributeOptions &) const = default;
};
