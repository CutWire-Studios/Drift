#pragma once

#include "core/animation/Keyframe.h"
#include "core/base/Time.h"

#include <QList>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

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
    Q_PROPERTY(QVariantList collisions READ collisions NOTIFY collisionsChanged FINAL)

public:
    explicit KeyframeController(AppController *app, QObject *parent = nullptr);

    int clipboardCount() const { return m_clipboard.size(); }
    QVariantList collisions() const { return m_collisions; }

    Q_INVOKABLE QVariantList animatableProperties(int track, int clip) const;
    QVariantList keysFor(int track, int clip, const QString &prop) const;
    // Every key of this clip that sits at `seconds` (timeline time), as {prop, seconds} refs the
    // ops below take. What the timeline's own keyframe markers act on: one marker stands for
    // however many properties are keyed at that time.
    Q_INVOKABLE QVariantList keysAt(int track, int clip, double seconds) const;
    bool snapEnabled() const;

    Q_INVOKABLE void addKeysAt(int track, int clip, const QStringList &props, double seconds);
    Q_INVOKABLE void removeKeysAt(int track, int clip, const QStringList &props, double seconds);
    Q_INVOKABLE void removeKeys(int track, int clip, const QVariantList &keys);
    Q_INVOKABLE void clearProperties(int track, int clip, const QStringList &props);

    Q_INVOKABLE double snapKeyTime(double seconds, double pxPerSecond, const QVariantList &otherKeyTimes,
                                   bool snap) const;
    // The time a dragged key lands on: snapKeyTime, and with `timeline` also what the timeline snaps to
    // (clip edges, markers, beats). The toolbar's snap toggle and `suspend` (Ctrl) both turn snapping off.
    double gestureTime(double seconds, double pxPerSecond, const QVariantList &otherKeyTimes, bool suspend,
                       bool timeline) const;
    // The app's drag session, which every keyframe gesture runs in.
    drift::manip::DragSession *dragSession() const;
    // Writes one key's tangents without an undo entry; the caller holds a drag session open.
    void previewTangents(int track, int clip, const QString &prop, double seconds, double inDx, double inDy,
                         double outDx, double outDy, bool corner);

    Q_INVOKABLE QVariantList previewMoveKeys(int track, int clip, const QVariantList &keys,
                                             double dtSeconds);
    Q_INVOKABLE void clearCollisions();
    Q_INVOKABLE bool collidesWith(const QVariantList &refs) const;
    bool collides(const QString &prop, double seconds) const;
    // What a property holds when it has no keys: the level of its flat curve.
    double baseValue(int track, int clip, const QString &prop) const;
    // The axis a property's curve is drawn in; `hasRange` makes `min`..`max` the range.
    Q_INVOKABLE QVariantMap curveRange(const QString &prop, const QVariantList &points, double base, bool hasRange,
                                       double min, double max) const;
    Q_INVOKABLE QVariantList moveKeys(int track, int clip, const QVariantList &keys,
                                      double dtSeconds);
    Q_INVOKABLE QVariantList previewStretchKeys(int track, int clip, const QVariantList &keys,
                                                double pivotSeconds, double factor);
    // Scales the clip about its anchor: `start` holds scaleX and scaleY as they were when the drag
    // began, and `scale` is the new scaleX; scaleY keeps the start ratio. Writes scaleX/scaleY only.
    Q_INVOKABLE void previewScale(int track, int clip, const QVariantMap &start, double scale);
    Q_INVOKABLE void setSegmentsEasing(int track, int clip, const QVariantList &keys,
                                       const QVariantMap &spec);

    Q_INVOKABLE int copyKeys(int track, int clip, const QVariantList &keys);
    Q_INVOKABLE QVariantList pasteKeys(int track, int clip, double atSeconds);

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
    QList<KeyTarget> resolveKeys(int track, int clip, const QVariantList &keys) const;
    QList<KeyTarget> expandLinked(const QList<KeyTarget> &keys) const;
    QStringList mirrorLinkedProps(const QStringList &props) const;
    double shownValue(int track, int clip, const QString &prop, double seconds) const;
    bool eraseKeys(const QList<KeyTarget> &keys);
    QVariantMap keyRef(const KeyTarget &key, drift::TimeUs rel) const;
    void restorePreviewTracks(int track, int clip, const QVariantList &keys);
    void relocate(const QList<Moved> &moved);
    QVariantList applyMove(const QList<KeyTarget> &own, double dtSeconds, bool *changed);
    QVariantList applyStretch(const QList<KeyTarget> &own, double pivotSeconds, double factor);

    void setCollisions(const QVariantList &collisions);

    AppController *m_app = nullptr;
    QList<ClipKey> m_clipboard;
    QVariantList m_collisions;
};
