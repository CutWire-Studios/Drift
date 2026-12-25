#pragma once

#include "app/editor/sessions/KeyframePointView.h"
#include "app/editor/sessions/KeyframeViews.h"
#include "app/qmldata/EasingViews.h"
#include "core/animation/Keyframe.h"
#include "core/base/Time.h"

#include <QList>
#include <QObject>
#include <QPair>
#include <QPointF>
#include <QString>
#include <QStringList>

class AppController;

namespace drift::manip {
class DragSession;
}

// Keyframe editing for the Keyframes panel, reached from QML as EditorState.keyframes. Keys are
// addressed by {prop, seconds} on the clip's timeline; fx, afx and mask keys resolve to the host
// clip that owns them. Every batch op is one undo step.
class KeyframeController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int clipboardCount READ clipboardCount NOTIFY clipboardChanged FINAL)
    // Destinations of the last move that land on a key outside the move. Releasing there
    // replaces that key.
    Q_PROPERTY(QList<drift::KeyframeRef> collisions READ collisions NOTIFY collisionsChanged FINAL)

public:
    explicit KeyframeController(AppController *app, QObject *parent = nullptr);

    int clipboardCount() const { return m_clipboard.size(); }
    QList<drift::KeyframeRef> collisions() const { return m_collisions; }

    Q_INVOKABLE QList<drift::KeyframePropEntry> animatableProperties(int track, int clip) const;
    QList<drift::KeyframePointView> keysFor(int track, int clip, const QString &prop) const;
    // Every key of this clip that sits at `seconds` (timeline time), as {prop, seconds} refs the
    // ops below take. What the timeline's own keyframe markers act on: one marker stands for
    // however many properties are keyed at that time.
    Q_INVOKABLE QList<drift::KeyframeRef> keysAt(int track, int clip, double seconds) const;
    // The nearest key of any of `props` before or after `seconds` (timeline time), or -1 when
    // there is none. What a group's ◀ ▶ buttons jump to.
    Q_INVOKABLE double prevKeyTime(int track, int clip, const QStringList &props, double seconds) const;
    Q_INVOKABLE double nextKeyTime(int track, int clip, const QStringList &props, double seconds) const;
    // Timeline seconds of the nearest key of this clip, on any animated property, before or after
    // the playhead, or -1 when there is none.
    double adjacentKeyTime(int track, int clip, bool forward) const;
    // Moves the playhead to the nearest key of the selected clips (the primary clip when nothing
    // is multi-selected). False, and the playhead stays, when there is no selection or no key.
    Q_INVOKABLE bool goToAdjacentKey(bool forward);
    bool snapEnabled() const;

    // The pointer entered or left a property row of the inspector: the key hotkeys act on that row
    // while it is hovered. `props` are the channel keys the row's diamond writes. A row clears
    // only a hover it set itself.
    Q_INVOKABLE void setPropertyHover(bool hovered, int track, int clip, const QStringList &props);
    // The key hotkeys. They act on the hovered property row when there is one, otherwise on
    // position X/Y, scale X/Y and rotation of the selected clips, at the playhead, as one undo
    // step. Insert keys what the property shows there; delete removes the keys within the
    // keyframe tolerance. False when nothing changed.
    Q_INVOKABLE bool insertKeysAtPlayhead();
    Q_INVOKABLE bool deleteKeysAtPlayhead();

    // Whether anything changed: a key already there, or none to remove, is not a change.
    Q_INVOKABLE bool addKeysAt(int track, int clip, const QStringList &props, double seconds);
    Q_INVOKABLE bool removeKeysAt(int track, int clip, const QStringList &props, double seconds);
    // The properties the key hotkeys take when no row is hovered: position X/Y, scale X/Y and
    // rotation, as far as the clip has them.
    QStringList transformKeyProps(int track, int clip) const;
    // Every property of this clip a key can be written on: its Keyframes panel rows and channels
    // plus whatever already carries keys.
    QStringList keyableProps(int track, int clip) const;
    Q_INVOKABLE void removeKeys(int track, int clip, const QList<drift::KeyframeRef> &keys);
    Q_INVOKABLE void clearProperties(int track, int clip, const QStringList &props);

    Q_INVOKABLE double snapKeyTime(double seconds, double pxPerSecond, const QList<double> &otherKeyTimes,
                                   bool snap) const;
    // The time a dragged key lands on: snapKeyTime, and with `timeline` also what the timeline snaps to
    // (clip edges, markers, beats). The toolbar's snap toggle and `suspend` (Ctrl) both turn snapping off.
    double gestureTime(double seconds, double pxPerSecond, const QList<double> &otherKeyTimes, bool suspend,
                       bool timeline) const;
    // The app's drag session, which every keyframe gesture runs in.
    drift::manip::DragSession *dragSession() const;
    // Writes one key's tangents without an undo entry; the caller holds a drag session open.
    void previewTangents(int track, int clip, const QString &prop, double seconds, double inDx, double inDy,
                         double outDx, double outDy, bool corner);

    Q_INVOKABLE QList<drift::KeyframeRef> previewMoveKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                                   double dtSeconds);
    Q_INVOKABLE void clearCollisions();
    Q_INVOKABLE bool collidesWith(const QList<drift::KeyframeRef> &refs) const;
    bool collides(const QString &prop, double seconds) const;
    // What a property holds when it has no keys: the level of its flat curve.
    double baseValue(int track, int clip, const QString &prop) const;
    // The axis a property's curve is drawn in; `hasRange` makes `min`..`max` the range.
    Q_INVOKABLE drift::KeyframeRange curveRange(const QString &prop, const QList<drift::KeyframePointView> &points, double base,
                                         bool hasRange, double min, double max) const;
    Q_INVOKABLE QList<drift::KeyframeRef> moveKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                            double dtSeconds);
    Q_INVOKABLE QList<drift::KeyframeRef> previewStretchKeys(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                                      double pivotSeconds, double factor);
    // Scales the clip about its anchor: `start` holds scaleX and scaleY as they were when the drag
    // began, and `scale` is the new scaleX; scaleY keeps the start ratio. Writes scaleX/scaleY only.
    Q_INVOKABLE void previewScale(int track, int clip, const drift::KeyframeScale &start, double scale);
    Q_INVOKABLE void setSegmentsEasing(int track, int clip, const QList<drift::KeyframeRef> &keys,
                                       const drift::EasingSpecView &spec);

    Q_INVOKABLE int copyKeys(int track, int clip, const QList<drift::KeyframeRef> &keys);
    Q_INVOKABLE QList<drift::KeyframeRef> pasteKeys(int track, int clip, double atSeconds);

signals:
    void clipboardChanged();
    void collisionsChanged();

private:
    struct ClipKey
    {
        QString prop;
        QString catalogId;
        int occurrence = -1;
        drift::TimeUs offsetUs = 0;
        drift::Keyframe<double> key;
    };

    // A resolved key: `rel` is the key's own time on the host clip, `dv` an optional value offset.
    struct KeyTarget
    {
        QString prop;
        int track = -1;
        int clip = -1;
        drift::TimeUs rel = 0;
        double dv = 0.0;
    };

    struct Moved
    {
        KeyTarget from;
        drift::TimeUs to = 0;
        drift::Keyframe<double> key;
    };

    bool resolveKey(int track, int clip, const QString &prop, double seconds, KeyTarget *out) const;
    QList<KeyTarget> resolveKeys(int track, int clip, const QList<drift::KeyframeRef> &keys) const;
    QList<KeyTarget> expandLinked(const QList<KeyTarget> &keys) const;
    QStringList mirrorLinkedProps(const QStringList &props) const;
    double shownValue(int track, int clip, const QString &prop, double seconds) const;
    bool eraseKeys(const QList<KeyTarget> &keys);
    QList<double> keyTimes(int track, int clip, const QStringList &props) const;
    QList<QPair<int, int>> selectedClips() const;

    struct KeyTargetSet
    {
        int track = -1;
        int clip = -1;
        QStringList props;
    };
    QList<KeyTargetSet> hotkeyTargets() const;
    // addKeysAt / removeKeysAt without the undo entry, for callers that batch several clips.
    bool applyAddKeys(int track, int clip, const QStringList &props, double seconds);
    bool applyRemoveKeys(int track, int clip, const QStringList &props, double seconds);
    drift::KeyframeRef keyRef(const KeyTarget &key, drift::TimeUs rel) const;
    void restorePreviewTracks(int track, int clip, const QList<drift::KeyframeRef> &keys);
    void relocate(const QList<Moved> &moved);
    QList<drift::KeyframeRef> applyMove(const QList<KeyTarget> &own, double dtSeconds, bool *changed);
    QList<drift::KeyframeRef> applyStretch(const QList<KeyTarget> &own, double pivotSeconds, double factor);

    void setCollisions(const QList<drift::KeyframeRef> &collisions);

    AppController *m_app = nullptr;
    QList<ClipKey> m_clipboard;
    QList<drift::KeyframeRef> m_collisions;
    int m_hoverTrack = -1;
    int m_hoverClip = -1;
    QStringList m_hoverProps;
};
