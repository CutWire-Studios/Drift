#pragma once

#include "core/animation/Easing.h"

#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A segment easing as QML reads and writes it: drift::EasingSpec with its kind and function as
// the strings EasingSpec::toJson() uses ("linear", "hold", "bezier", "function"). Only the fields
// of its kind mean anything. An empty `kind` is no easing (nothing found, an unparsable paste).
struct EasingSpecView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double x1 MEMBER x1 FINAL)
    Q_PROPERTY(double y1 MEMBER y1 FINAL)
    Q_PROPERTY(double x2 MEMBER x2 FINAL)
    Q_PROPERTY(double y2 MEMBER y2 FINAL)
    Q_PROPERTY(QString fn MEMBER fn FINAL)
    Q_PROPERTY(double amplitude MEMBER amplitude FINAL)
    Q_PROPERTY(double period MEMBER period FINAL)
public:
    QString kind;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 1.0;
    double y2 = 1.0;
    QString fn;
    double amplitude = 1.0;
    double period = 0.3;
    bool operator==(const EasingSpecView &) const = default;
};

// One entry of the easing picker: a built-in preset (translated label) or a user one
// (`user`, family "user"), with its curve sampled for the thumbnail.
struct EasingPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString family MEMBER family FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(drift::EasingSpecView spec MEMBER spec FINAL)
    Q_PROPERTY(QList<QPointF> samples MEMBER samples FINAL)
public:
    QString id;
    QString label;
    QString family;
    bool user = false;
    EasingSpecView spec;
    QList<QPointF> samples;
    bool operator==(const EasingPresetView &) const = default;
};

// A named non-bezier curve a fade or text ease can pick, sampled for its thumbnail.
struct CurveStyleView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<QPointF> samples MEMBER samples FINAL)
public:
    QString id;
    QString label;
    QList<QPointF> samples;
    bool operator==(const CurveStyleView &) const = default;
};

// The easing of the segment leaving a key, and the preset it matches (empty for a custom curve).
// `hasSegment` is false on a track's last key. No key near the time: `spec.kind` is empty.
struct KeyframeSegmentEasing
{
    Q_GADGET
    Q_PROPERTY(drift::EasingSpecView spec MEMBER spec FINAL)
    Q_PROPERTY(QString presetId MEMBER presetId FINAL)
    Q_PROPERTY(QList<QPointF> samples MEMBER samples FINAL)
    Q_PROPERTY(bool hasSegment MEMBER hasSegment FINAL)
public:
    EasingSpecView spec;
    QString presetId;
    QList<QPointF> samples;
    bool hasSegment = false;
    bool operator==(const KeyframeSegmentEasing &) const = default;
};

inline EasingSpecView easingSpecToView(const EasingSpec &spec)
{
    EasingSpecView view;
    view.kind = spec.toJson().value(QStringLiteral("kind")).toString();
    view.x1 = spec.x1;
    view.y1 = spec.y1;
    view.x2 = spec.x2;
    view.y2 = spec.y2;
    view.fn = easingFnToString(spec.fn);
    view.amplitude = spec.amplitude;
    view.period = spec.period;
    return view;
}

// Read the way EasingSpec::fromJson reads a spec map, so a view QML built from a literal with
// fields missing gets the same defaults the map did.
inline EasingSpec easingSpecFromView(const EasingSpecView &view)
{
    return EasingSpec::fromJson(QJsonObject{{QStringLiteral("kind"), view.kind},
                                            {QStringLiteral("x1"), view.x1},
                                            {QStringLiteral("y1"), view.y1},
                                            {QStringLiteral("x2"), view.x2},
                                            {QStringLiteral("y2"), view.y2},
                                            {QStringLiteral("fn"), view.fn},
                                            {QStringLiteral("amplitude"), view.amplitude},
                                            {QStringLiteral("period"), view.period}});
}

} // namespace drift
