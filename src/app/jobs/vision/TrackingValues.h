#pragma once

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A clip a tracker drives, as the Tracking panel lists it. mode: "mask" | "followClip" | "stabilize";
// via: "clip" | "camera".
struct TrackerTargetView
{
    Q_GADGET
    Q_PROPERTY(QString clipId MEMBER clipId FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
    Q_PROPERTY(bool center MEMBER center FINAL)
    Q_PROPERTY(QString via MEMBER via FINAL)
    Q_PROPERTY(double zoom MEMBER zoom FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    QString clipId;
    QString mode;
    bool center = false;
    QString via;
    double zoom = 1.0;
    QString name;
    bool operator==(const TrackerTargetView &) const = default;
};

// One tracker on a clip. kind: "point" | "planar". Seconds are timeline; sampleRange is
// [startSec, endSec], empty when nothing is tracked yet.
struct TrackerInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString solve MEMBER solve FINAL)
    Q_PROPERTY(double minConfidence MEMBER minConfidence FINAL)
    Q_PROPERTY(int pointCount MEMBER pointCount FINAL)
    Q_PROPERTY(double referenceSeconds MEMBER referenceSeconds FINAL)
    Q_PROPERTY(QList<drift::TrackerTargetView> targets MEMBER targets FINAL)
    Q_PROPERTY(QList<double> sampleRange MEMBER sampleRange FINAL)
public:
    QString id;
    QString name;
    QString kind;
    QString solve;
    double minConfidence = 0.0;
    int pointCount = 0;
    double referenceSeconds = 0.0;
    QList<TrackerTargetView> targets;
    QList<double> sampleRange;
    bool operator==(const TrackerInfo &) const = default;
};

// A mask or clip a tracker could drive. kind: "mask" | "clip".
struct TrackerCandidate
{
    Q_GADGET
    Q_PROPERTY(QString clipId MEMBER clipId FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    QString clipId;
    QString name;
    QString kind;
    bool operator==(const TrackerCandidate &) const = default;
};

// A tracker that drives a clip, and the clip it lives on.
struct TrackerDriver
{
    Q_GADGET
    Q_PROPERTY(QString trackerId MEMBER trackerId FINAL)
    Q_PROPERTY(QString trackerName MEMBER trackerName FINAL)
    Q_PROPERTY(QString hostClipId MEMBER hostClipId FINAL)
    Q_PROPERTY(QString hostName MEMBER hostName FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
public:
    QString trackerId;
    QString trackerName;
    QString hostClipId;
    QString hostName;
    QString mode;
    bool operator==(const TrackerDriver &) const = default;
};

// Where a clip sits on the timeline. Empty (track -1) when there is no such clip.
struct TrackerClipRef
{
    Q_GADGET
    Q_PROPERTY(QString clipId MEMBER clipId FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    QString clipId;
    int track = -1;
    int clip = -1;
    QString name;
    bool operator==(const TrackerClipRef &) const = default;
};

} // namespace drift
