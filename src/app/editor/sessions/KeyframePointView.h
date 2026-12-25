#pragma once

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One key of a property's track as the editor and MCP see it. Times are timeline seconds, and the
// handle offsets are in seconds too (inDx/outDx), so QML works in one unit throughout.
struct KeyframePointView
{
    Q_GADGET
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(double value MEMBER value FINAL)
    Q_PROPERTY(double inDx MEMBER inDx FINAL)
    Q_PROPERTY(double inDy MEMBER inDy FINAL)
    Q_PROPERTY(double outDx MEMBER outDx FINAL)
    Q_PROPERTY(double outDy MEMBER outDy FINAL)
    Q_PROPERTY(bool corner MEMBER corner FINAL)
    Q_PROPERTY(bool hold MEMBER hold FINAL)
    Q_PROPERTY(QString easing MEMBER easing FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
    Q_PROPERTY(QString fn MEMBER fn FINAL)
    Q_PROPERTY(double fnAmp MEMBER fnAmp FINAL)
    Q_PROPERTY(double fnPeriod MEMBER fnPeriod FINAL)
public:
    double seconds = 0;
    double value = 0;
    double inDx = 0;
    double inDy = 0;
    double outDx = 0;
    double outDy = 0;
    bool corner = false;
    bool hold = false;
    QString easing;
    bool custom = false;
    QString fn;
    double fnAmp = 1.0;
    double fnPeriod = 0.3;
    bool operator==(const KeyframePointView &) const = default;
};

// A property's whole track as the inspectors read it: `points`, in time order.
struct KeyframeTrackView
{
    Q_GADGET
    Q_PROPERTY(QList<drift::KeyframePointView> points MEMBER points FINAL)
public:
    QList<KeyframePointView> points;
    bool operator==(const KeyframeTrackView &) const = default;
};

// One animated property's keys in an id-keyed keyframe map (a text or shape style's `keyframes`).
// Serialized as {"points": [...]} under `prop`, the shape the maps had.
struct KeyframeTrackEntry
{
    Q_GADGET
    Q_CLASSINFO("DriftJsonKey", "prop")
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QList<drift::KeyframePointView> points MEMBER points FINAL)
public:
    QString prop;
    QList<KeyframePointView> points;
    bool operator==(const KeyframeTrackEntry &) const = default;
};

} // namespace drift
