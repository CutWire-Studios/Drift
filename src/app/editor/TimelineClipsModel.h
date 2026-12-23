#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <QVariantList>

#include "core/animation/FadeShape.h"
#include "core/animation/Keyframe.h"

// Empty time between two clips, in seconds.
struct TimelineGap
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    bool operator==(const TimelineGap &) const = default;
};

// An overlap or transition between a clip and its transition partner, in seconds.
struct TransitionRegion
{
    Q_GADGET
    Q_PROPERTY(int leftClip MEMBER leftClip FINAL)
    Q_PROPERTY(int rightClip MEMBER rightClip FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(double cut MEMBER cut FINAL)
    Q_PROPERTY(bool hasTransition MEMBER hasTransition FINAL)
    Q_PROPERTY(bool overlap MEMBER overlap FINAL)
    Q_PROPERTY(double maxDuration MEMBER maxDuration FINAL)
    Q_PROPERTY(QString transitionId MEMBER transitionId FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    int leftClip = -1;
    int rightClip = -1;
    double start = 0.0;
    double end = 0.0;
    // Touching clips: the cut. Overlapping clips: the midpoint of the overlap. Always set, so
    // a cut with no transition yet (start == end) still has a position.
    double cut = 0.0;
    bool hasTransition = false;
    // The clips physically overlap, so the window is the overlap and only its start can move.
    bool overlap = false;
    // Longest duration setTransitionDuration / a project reload will keep.
    double maxDuration = 0.0;
    QString transitionId;
    QString label;
    QString kind;
    bool operator==(const TransitionRegion &) const = default;
};

// One effect in a clip's stack as the timeline shows it: its label, and whether it is switched on.
struct EffectBadge
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
public:
    QString label;
    bool enabled = true;
    bool operator==(const EffectBadge &) const = default;
};

// One track's clips, exposed as roles.
//
// The timeline delegate used to read its clip out of AppController::tracks() — a QVariantList of
// nested QVariantMaps rebuilt in full on every edit, and deep-converted to JS in full every time
// QML read it. Both costs scale with the whole project, for an edit that touched one clip.
//
// Rows here are plain values that compare by field, so a rebuild notifies only the clips that
// actually changed, and only the roles that changed on them. Delegates bind to roles, which QML
// pulls per row on demand instead of converting the project up front.
class TimelineClipsModel : public QAbstractListModel
{
    Q_OBJECT
    // Per-track decorations derived from the clips. Computed in C++ once per edit, and only
    // re-announced when they actually differ, so the Repeaters over them do not rebuild on every
    // edit the way the JS-array models they replace did.
    Q_PROPERTY(QList<TimelineGap> gaps READ gaps NOTIFY decorationsChanged FINAL)
    Q_PROPERTY(QList<TransitionRegion> transitionRegions READ transitionRegions NOTIFY decorationsChanged FINAL)
    Q_PROPERTY(QList<int> adjustmentLanes READ adjustmentLanes NOTIFY decorationsChanged FINAL)

public:
    // Role names are the row's field names. `clipId` rather than `id`: a delegate cannot declare
    // `required property ... id`, and TimelineClipItem's required roles are its clip's properties.
    enum Role {
        ClipIdRole = Qt::UserRole + 1,
        NameRole,
        PathRole,
        KindRole,
        AdjustmentKindRole,
        LinkedClipIdRole,
        LinkIdRole,
        LinkedRole,
        FilmstripPathRole,
        TextContentRole,
        RotationCorrectionRole,
        StartRole,
        DurationRole,
        InPointRole,
        OutPointRole,
        SourceDurationRole,
        AudioStreamIndexRole,
        HasEmbeddedAudioRole,
        FadeInRole,
        FadeOutRole,
        FadeInCurveRole,
        FadeInShapeRole,
        FadeInHandlesRole,
        FadeOutCurveRole,
        FadeOutShapeRole,
        FadeOutHandlesRole,
        EffectsRole,
        AudioEffectsRole,
        VolumeKeysRole,
        KeyTimesRole,
        LoopRole,
        LoopPeriodRole,
        LoopPhaseRole,
        ClipEnabledRole,
        GeneratedByRole,
        SequenceIdRole,
    };
    Q_ENUM(Role)

    struct Row
    {
        QString id;
        QString name;
        QString path;
        QString kind;
        QString adjustmentKind;
        QString linkedClipId;
        QString linkId;
        bool linked = false;
        QString filmstripPath;
        QString textContent;
        int rotationCorrection = 0;
        double start = 0.0;
        double duration = 0.0;
        double inPoint = 0.0;
        double outPoint = 0.0;
        double sourceDuration = 0.0;
        int audioStreamIndex = 0;
        bool hasEmbeddedAudio = false;
        double fadeIn = 0.0;
        double fadeOut = 0.0;
        QString fadeInCurve;
        QVariantList fadeInShape;
        QVariantList fadeInHandles;
        QString fadeOutCurve;
        QVariantList fadeOutShape;
        QVariantList fadeOutHandles;
        QList<EffectBadge> effects;
        QList<EffectBadge> audioEffects;
        QVariantList volumeKeys;
        // Every time this clip carries a keyframe at, on any of its own curves, in seconds from
        // its own start (drift::clipKeyTimes). One entry per distinct time, not per property:
        // the timeline draws a marker per time, which is what "where are my keys" asks.
        QList<double> keyTimes;
        // A looping clip: the timeline length of one pass through inPoint..outPoint, and how far
        // into the first pass the clip starts (both seconds, both 0 when not looping).
        bool loop = false;
        double loopPeriod = 0.0;
        double loopPhase = 0.0;
        bool enabled = true;
        // The project-folder script that made this clip; it is locked while set.
        QString generatedBy;
        // The nested timeline a composite (or the audio separated from one) plays; empty otherwise.
        QString sequenceId;

        // Not roles: typed copies for the scene-graph renderer, derived from the fields above so
        // any change to them already arrives as a changed row.
        drift::FadeCurve fadeInCurveTyped = drift::FadeCurve::Smooth;
        drift::FadeShape fadeInShapeTyped;
        drift::FadeCurve fadeOutCurveTyped = drift::FadeCurve::Smooth;
        drift::FadeShape fadeOutShapeTyped;
        drift::KeyframeTrack<double> volumeTyped;
        // The effect stack as one line, "(off)" marks included; empty when there are none.
        QString effectsLabel;
        // "-6.0 dB" for a constant gain off unity; empty when keyframed or at unity.
        QString volumeLabel;
        // A procedural clip whose package is not in the catalog; it renders nothing but keeps its data.
        bool packageMissing = false;
        // A 3D scene whose code waits for permission to run; it renders nothing until then.
        bool codeWithheld = false;
    };

    struct Decorations
    {
        QList<TimelineGap> gaps;
        QList<TransitionRegion> transitions;
        QList<int> adjustmentLanes;
        bool operator==(const Decorations &) const = default;
    };

    explicit TimelineClipsModel(QObject *parent = nullptr);

    // Replaces the contents, diffed by clip id. Clips kept in the same relative order update in
    // place (dataChanged, only the differing roles); clips that appear or disappear are inserted
    // or removed around them. Only a reorder resets.
    void setRows(QList<Row> rows);
    const QList<Row> &rows() const { return m_rows; }

    void setDecorations(Decorations decorations);
    const Decorations &decorations() const { return m_decorations; }
    const QList<TimelineGap> &gaps() const { return m_decorations.gaps; }
    const QList<TransitionRegion> &transitionRegions() const { return m_decorations.transitions; }
    const QList<int> &adjustmentLanes() const { return m_decorations.adjustmentLanes; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void decorationsChanged();

private:
    QList<Row> m_rows;
    Decorations m_decorations;
};
