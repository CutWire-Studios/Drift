#pragma once

#include "core/shapes/ShapeVertex.h"

#include <QList>
#include <QPointF>
#include <QString>
#include <QVector>
#include <QtCore/qobjectdefs.h>

namespace drift {

// The mask as QML and MCP see it. Field names and C++ types match the JSON MCP has always sent
// (GadgetJson writes it byte for byte), so no field may be float. Keyframe times are timeline
// seconds.

struct MaskVertexView
{
    Q_GADGET
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double inX MEMBER inX FINAL)
    Q_PROPERTY(double inY MEMBER inY FINAL)
    Q_PROPERTY(double outX MEMBER outX FINAL)
    Q_PROPERTY(double outY MEMBER outY FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
public:
    double x = 0.0;
    double y = 0.0;
    double inX = 0.0;
    double inY = 0.0;
    double outX = 0.0;
    double outY = 0.0;
    QString mode = QStringLiteral("corner");

    static MaskVertexView fromShape(const ShapeVertex &v)
    {
        return {v.p.x(), v.p.y(), v.in.x(), v.in.y(), v.out.x(), v.out.y(), tangentModeToString(v.mode)};
    }
    static QList<MaskVertexView> fromShapes(const QVector<ShapeVertex> &vertices)
    {
        QList<MaskVertexView> out;
        out.reserve(vertices.size());
        for (const ShapeVertex &v : vertices)
            out.append(fromShape(v));
        return out;
    }
    static QVector<ShapeVertex> toShapes(const QList<MaskVertexView> &vertices)
    {
        QVector<ShapeVertex> out;
        out.reserve(vertices.size());
        for (const MaskVertexView &v : vertices)
            out.append(ShapeVertex{QPointF(v.x, v.y), QPointF(v.inX, v.inY), QPointF(v.outX, v.outY),
                                   tangentModeFromString(v.mode)});
        return out;
    }

    bool operator==(const MaskVertexView &) const = default;
};

struct MaskKeyframePointView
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
    double seconds = 0.0;
    double value = 0.0;
    double inDx = 0.0;
    double inDy = 0.0;
    double outDx = 0.0;
    double outDy = 0.0;
    bool corner = false;
    bool hold = false;
    QString easing;
    bool custom = false;
    QString fn;
    double fnAmp = 1.0;
    double fnPeriod = 0.3;
    bool operator==(const MaskKeyframePointView &) const = default;
};

// One animated scalar of a mask. Serialized as {"points": [...]} keyed by `prop`, the shape the
// map had under keyframes.
struct MaskKeyframeTrackEntry
{
    Q_GADGET
    Q_CLASSINFO("DriftJsonKey", "prop")
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QList<drift::MaskKeyframePointView> points MEMBER points FINAL)
public:
    QString prop;
    QList<MaskKeyframePointView> points;
    bool operator==(const MaskKeyframeTrackEntry &) const = default;
};

struct MaskView
{
    Q_GADGET
    Q_PROPERTY(QString shape MEMBER shape FINAL)
    Q_PROPERTY(QString op MEMBER op FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double w MEMBER w FINAL)
    Q_PROPERTY(double h MEMBER h FINAL)
    Q_PROPERTY(double rotation MEMBER rotation FINAL)
    Q_PROPERTY(double feather MEMBER feather FINAL)
    Q_PROPERTY(double roundness MEMBER roundness FINAL)
    Q_PROPERTY(bool invert MEMBER invert FINAL)
    Q_PROPERTY(bool lockAspect MEMBER lockAspect FINAL)
    Q_PROPERTY(QList<drift::MaskVertexView> points MEMBER points FINAL)
    Q_PROPERTY(QString mediaPath MEMBER mediaPath FINAL)
    Q_PROPERTY(QString mediaFgrPath MEMBER mediaFgrPath FINAL)
    Q_PROPERTY(qint64 mediaSrcOffsetUs MEMBER mediaSrcOffsetUs FINAL)
    Q_PROPERTY(QString mediaFit MEMBER mediaFit FINAL)
    Q_PROPERTY(QString mediaChannel MEMBER mediaChannel FINAL)
    Q_PROPERTY(QString sequenceId MEMBER sequenceId FINAL)
    Q_PROPERTY(bool mediaLoop MEMBER mediaLoop FINAL)
    Q_PROPERTY(QString mediaTimeBase MEMBER mediaTimeBase FINAL)
    Q_PROPERTY(bool animated MEMBER animated FINAL)
    Q_PROPERTY(int pathKeyCount MEMBER pathKeyCount FINAL)
    Q_PROPERTY(QList<drift::MaskKeyframeTrackEntry> keyframes MEMBER keyframes FINAL)
public:
    QString shape = QStringLiteral("none");
    QString op = QStringLiteral("add");
    bool enabled = true;
    QString name;
    double x = 0.5;
    double y = 0.5;
    double w = 0.6;
    double h = 0.6;
    double rotation = 0.0;
    double feather = 0.0;
    double roundness = 0.0;
    bool invert = false;
    bool lockAspect = false;
    QList<MaskVertexView> points;
    QString mediaPath;
    QString mediaFgrPath;
    qint64 mediaSrcOffsetUs = 0;
    QString mediaFit = QStringLiteral("stretch");
    QString mediaChannel = QStringLiteral("luma");
    QString sequenceId;
    bool mediaLoop = false;
    QString mediaTimeBase = QStringLiteral("hostSource");
    // Read-only for the inspector and the preview overlay: keyframes are edited through the generic
    // keyframe invokables, so setClipMask ignores these three.
    bool animated = false;
    int pathKeyCount = 0;
    QList<MaskKeyframeTrackEntry> keyframes;
    bool operator==(const MaskView &) const = default;
};

// A row of the mask picker: the shape id and its translated label.
struct MaskCatalogEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const MaskCatalogEntry &) const = default;
};

} // namespace drift
