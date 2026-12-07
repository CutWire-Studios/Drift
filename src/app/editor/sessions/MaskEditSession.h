#pragma once

#include "core/effects/Mask.h"
#include "core/geom/BezierPath.h"
#include "core/shapes/ShapeVertex.h"

#include <QList>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

class AppController;
class MaskingController;

// A freeform vertex as QML and the mask path keys see it: anchor, both tangent handles and the
// tangent mode by name. The fields are the {x, y, inX, inY, outX, outY, mode} map it replaces.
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
    double x = 0;
    double y = 0;
    double inX = 0;
    double inY = 0;
    double outX = 0;
    double outY = 0;
    QString mode = QStringLiteral("corner");

    static MaskVertexView fromShape(const drift::ShapeVertex &v)
    {
        return {v.p.x(), v.p.y(), v.in.x(), v.in.y(), v.out.x(), v.out.y(), drift::tangentModeToString(v.mode)};
    }
    static QList<MaskVertexView> fromShapes(const QVector<drift::ShapeVertex> &vertices)
    {
        QList<MaskVertexView> out;
        out.reserve(vertices.size());
        for (const drift::ShapeVertex &v : vertices)
            out.append(fromShape(v));
        return out;
    }
    static QVector<drift::ShapeVertex> toShapes(const QList<MaskVertexView> &vertices)
    {
        QVector<drift::ShapeVertex> out;
        out.reserve(vertices.size());
        for (const MaskVertexView &v : vertices)
            out.append(drift::ShapeVertex{QPointF(v.x, v.y), QPointF(v.inX, v.inY), QPointF(v.outX, v.outY),
                                          drift::tangentModeFromString(v.mode)});
        return out;
    }

    bool operator==(const MaskVertexView &) const = default;
};

// Direct manipulation of one mask adjustment from the preview overlay, addressed by clip id so a
// track inserted mid-drag cannot redirect a write. QML forwards pointer positions normalized to the
// host clip's frame; this class does the snapping, resize/rotate maths and picks static, keyframe or
// path-key writes. The live* properties are what the handles draw while the project lags the drag.
class MaskEditSession : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool active READ active NOTIFY liveChanged FINAL)
    Q_PROPERTY(QString clipId READ clipId NOTIFY liveChanged FINAL)
    Q_PROPERTY(double liveX READ liveX NOTIFY liveChanged FINAL)
    Q_PROPERTY(double liveY READ liveY NOTIFY liveChanged FINAL)
    Q_PROPERTY(double liveW READ liveW NOTIFY liveChanged FINAL)
    Q_PROPERTY(double liveH READ liveH NOTIFY liveChanged FINAL)
    Q_PROPERTY(double liveRotation READ liveRotation NOTIFY liveChanged FINAL)
    Q_PROPERTY(double snapGuideX READ snapGuideX NOTIFY snapGuidesChanged FINAL)
    Q_PROPERTY(double snapGuideY READ snapGuideY NOTIFY snapGuidesChanged FINAL)
    Q_PROPERTY(QList<QPointF> livePoints READ livePoints NOTIFY liveChanged FINAL)
    Q_PROPERTY(QList<MaskVertexView> liveVertices READ liveVertices NOTIFY liveChanged FINAL)
    Q_PROPERTY(QList<int> selectedPoints READ selectedPoints NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QString selectionClipId READ selectionClipId NOTIFY selectionChanged FINAL)

public:
    explicit MaskEditSession(AppController *app, MaskingController *owner);

    bool active() const { return m_active; }
    QString clipId() const { return m_clipId; }
    double liveX() const { return m_x; }
    double liveY() const { return m_y; }
    double liveW() const { return m_w; }
    double liveH() const { return m_h; }
    double liveRotation() const { return m_rotation; }
    double snapGuideX() const { return m_snapGuideX; }
    double snapGuideY() const { return m_snapGuideY; }
    // Anchor positions only; liveVertices carries the handles and tangent mode as well.
    QList<QPointF> livePoints() const;
    QList<MaskVertexView> liveVertices() const;
    QList<int> selectedPoints() const { return m_selected; }
    QString selectionClipId() const { return m_selClipId; }

    // Starts a preview drag on the mask adjustment `clipId`. frameW/frameH are the clip frame's
    // size in pixels: the snap tolerance, nudge steps and rotate angle are screen distances.
    // False if the clip is not an enabled mask adjustment.
    // `ownsDrag` false leaves the preview drag to a caller that already opened one (EditorState.drag):
    // commit() and cancel() then only close this session.
    Q_INVOKABLE bool begin(const QString &clipId, double frameW, double frameH, bool ownsDrag = true);
    // Commits the preview drag as one undo step and clears the live state.
    Q_INVOKABLE void commit();
    // Abandons the preview drag, restoring the project.
    Q_INVOKABLE void cancel();

    // Body move. beginBody records the press (normalized, in the clip frame); moveBody takes the
    // current pointer. bypassSnap (Ctrl) skips edge/centre snapping. A freeform shifts every vertex.
    Q_INVOKABLE void beginBody(double nx, double ny);
    Q_INVOKABLE void moveBody(double nx, double ny, bool bypassSnap);
    // Resize about the opposite edge. gripDx/gripDy are -1/0/1 for the grip's side.
    Q_INVOKABLE void beginResize(int gripDx, int gripDy, double nx, double ny);
    // Edges snap to the clip frame's 0, 0.5 and 1 unless bypassSnap (Ctrl) or the mask is rotated.
    // fromCenter (Alt) keeps the centre and moves both opposite edges, so the size changes by twice the
    // pointer's travel; frame snapping is skipped then.
    Q_INVOKABLE void resize(double nx, double ny, bool lockAspect, bool bypassSnap = false, bool fromCenter = false);
    // Angle of the pointer about the mask centre; snap15 rounds to 15 degrees.
    Q_INVOKABLE void rotate(double nx, double ny, bool snap15);
    Q_INVOKABLE void movePoint(int index, double nx, double ny);
    // Moves the dragged vertex to the pointer and every other selected vertex by the same offset.
    // A vertex outside the selection moves alone. Same write path as movePoint.
    Q_INVOKABLE void movePointGroup(int anchorIndex, double nx, double ny);
    // Path editing: the whole freeform outline replaces the live one. `ops` are the vertex-count
    // changes made since the last call; they are replayed on every shape key of an animated mask so
    // the keys keep matching counts. Without them an animated mask writes a key at the playhead.
    void setOutline(const QVector<drift::ShapeVertex> &vertices, const QVector<drift::geom::PathOp> &ops);
    // The freeform's outline at the playhead, or the live one during a drag. Empty when `clipId` is not one.
    QVector<drift::ShapeVertex> outlineOf(const QString &clipId) const;
    // Counts the drag as a body move, so commit() offers the tracker the correction.
    void markBodyMoved() { m_bodyMoved = true; }
    // Bars: both bands derive from h, clamped to 0..2.
    Q_INVOKABLE void setBarsHeight(double h);

    // One undo step each; not part of a drag.
    Q_INVOKABLE void insertPoint(const QString &clipId, int index, double nx, double ny);
    Q_INVOKABLE void removePoint(const QString &clipId, int index);
    // Vertex selection of one polygon mask. mode: 0 replace, 1 add, 2 toggle. Cleared when the
    // vertex count changes. beginPointMarquee snapshots the selection that selectPointsInRect
    // (rect normalized to the clip frame) combines with, so a marquee can be re-evaluated per move.
    Q_INVOKABLE void setPointSelected(const QString &clipId, int index, int mode);
    Q_INVOKABLE void beginPointMarquee(const QString &clipId);
    Q_INVOKABLE void selectPointsInRect(const QString &clipId, const QRectF &rect, int mode);
    Q_INVOKABLE void clearPointSelection();
    // Drops the selection unless it belongs to `clipId`.
    Q_INVOKABLE void keepSelectionFor(const QString &clipId);

    // Arrow-key step of one pixel (ten when coarse) in the given direction, committed immediately.
    // Moves only the selected vertices of a polygon when some are selected.
    Q_INVOKABLE void nudge(const QString &clipId, int dirX, int dirY, bool coarse, double frameW, double frameH);

    static QPointF bounds(const QList<QPointF> &points, QSizeF *size);

signals:
    void liveChanged();
    void snapGuidesChanged();
    void selectionChanged();

private:
    struct Ref
    {
        int track = -1;
        int clip = -1;
    };
    Ref find(const QString &clipId) const;
    bool load(const QString &clipId);
    // Writes the live geometry (or points) through the right channel for the mask's animation state.
    void write(bool includeRotation);
    void writeStatic(const drift::Mask &mask);
    void snapCentre(double &nx, double &ny);
    void setSnapGuides(double x, double y);
    void syncFreeformBounds();
    QList<QPointF> pointsOf(const QString &clipId) const;
    void setSelection(const QString &clipId, QList<int> indices);

    AppController *m_app = nullptr;
    MaskingController *m_owner = nullptr;

    bool m_active = false;
    bool m_ownsDrag = true;
    QString m_clipId;
    double m_frameW = 1;
    double m_frameH = 1;
    drift::Mask m_base;
    bool m_animated = false;
    bool m_freeform = false;
    bool m_pathAnimated = false;
    bool m_bodyMoved = false;
    double m_snapGuideX = -1, m_snapGuideY = -1;

    double m_x = 0, m_y = 0, m_w = 0, m_h = 0, m_rotation = 0;
    QVector<drift::ShapeVertex> m_vertices;

    double m_startX = 0, m_startY = 0, m_startW = 0, m_startH = 0;
    QVector<drift::ShapeVertex> m_startVertices;
    QList<int> m_selected;
    QString m_selClipId;
    QList<int> m_marqueeBase;
    double m_pressX = 0, m_pressY = 0;
    int m_gripDx = 0, m_gripDy = 0;
};
