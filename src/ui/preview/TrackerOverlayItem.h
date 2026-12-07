#pragma once

#include "app/jobs/vision/TrackingController.h"

#include <QColor>
#include <QHash>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// The point under a press: kind "point" and its index, or kind "" and -1.
struct TrackerHitView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)

public:
    QString kind;
    int index = -1;
    bool operator==(const TrackerHitView &) const = default;
};

// One tracked point in item pixels, with the dragged values while a drag runs. `has` false and
// `shown` false mean the point is not in the frame at all.
struct TrackerPointView
{
    Q_GADGET
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double pw MEMBER pw FINAL)
    Q_PROPERTY(double ph MEMBER ph FINAL)
    Q_PROPERTY(double sw MEMBER sw FINAL)
    Q_PROPERTY(double sh MEMBER sh FINAL)
    Q_PROPERTY(double nx MEMBER nx FINAL)
    Q_PROPERTY(double ny MEMBER ny FINAL)
    Q_PROPERTY(double boxW MEMBER boxW FINAL)
    Q_PROPERTY(double confidence MEMBER confidence FINAL)
    Q_PROPERTY(QString tint MEMBER tint FINAL)
    Q_PROPERTY(bool has MEMBER has FINAL)
    Q_PROPERTY(bool ghost MEMBER ghost FINAL)
    Q_PROPERTY(bool userKey MEMBER userKey FINAL)
    Q_PROPERTY(bool shown MEMBER shown FINAL)
    Q_PROPERTY(bool selected MEMBER selected FINAL)

public:
    double x = 0;
    double y = 0;
    double pw = 0;
    double ph = 0;
    double sw = 0;
    double sh = 0;
    double nx = 0;
    double ny = 0;
    double boxW = 0;
    double confidence = 0;
    QString tint = QStringLiteral("warn");
    bool has = false;
    bool ghost = false;
    bool userKey = false;
    bool shown = false;
    bool selected = false;
    bool operator==(const TrackerPointView &) const = default;
};

// Draws a tracker over the clip frame it fills: each point's pattern and search boxes and crosshair,
// ghost markers off the tracked span, the onion-skin path of dots over +-N frames (user keys in their
// own colour), and a planar tracker's outline. The grips themselves are QML HandleKnobs placed from
// pointInfo / cornerAt. It reads the frame straight from TrackingController and owns the drag:
// beginDrag(kind, ...) / dragTo / endDrag move a marker, a corner or a box's size, with the dragged
// values held here so the frame can keep refreshing underneath; cancelDrag drops it unwritten. The
// clip is addressed by id and resolved on every call.
class TrackerOverlayItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject *tracking READ tracking WRITE setTracking NOTIFY trackingChanged FINAL)
    Q_PROPERTY(QString clipId READ clipId WRITE setClipId NOTIFY clipIdChanged FINAL)
    Q_PROPERTY(QString trackerId READ trackerId WRITE setTrackerId NOTIFY trackerIdChanged FINAL)
    Q_PROPERTY(double seconds READ seconds WRITE setSeconds NOTIFY secondsChanged FINAL)
    Q_PROPERTY(double minConfidence READ minConfidence WRITE setMinConfidence NOTIFY minConfidenceChanged FINAL)
    Q_PROPERTY(bool showTrails READ showTrails WRITE setShowTrails NOTIFY showTrailsChanged FINAL)
    Q_PROPERTY(double lineWidth READ lineWidth WRITE setLineWidth NOTIFY lineWidthChanged FINAL)
    Q_PROPERTY(QColor patternColor MEMBER m_pattern NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor trailColor MEMBER m_trail NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor goodColor MEMBER m_good NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor warnColor MEMBER m_warn NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor badColor MEMBER m_bad NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor userKeyColor MEMBER m_userKey NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor regionColor MEMBER m_region NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor searchColor MEMBER m_search NOTIFY colorsChanged FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY layoutChanged FINAL)
    Q_PROPERTY(QString dragKind READ dragKind NOTIFY layoutChanged FINAL)
    Q_PROPERTY(int dragIndex READ dragIndex NOTIFY layoutChanged FINAL)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int pointCount READ pointCount NOTIFY frameChanged FINAL)
    Q_PROPERTY(int cornerCount READ cornerCount NOTIFY frameChanged FINAL)

public:
    explicit TrackerOverlayItem(QQuickItem *parent = nullptr);

    QObject *tracking() const;
    void setTracking(QObject *tracking);
    QString clipId() const { return m_clipId; }
    void setClipId(const QString &id);
    QString trackerId() const { return m_trackerId; }
    void setTrackerId(const QString &id);
    double seconds() const { return m_seconds; }
    void setSeconds(double seconds);
    double minConfidence() const { return m_minConfidence; }
    void setMinConfidence(double value);
    bool showTrails() const { return m_showTrails; }
    void setShowTrails(bool show);
    double lineWidth() const { return m_lineWidth; }
    void setLineWidth(double width);
    int revision() const { return m_revision; }
    QString dragKind() const;
    int dragIndex() const { return m_dragIndex; }
    int selectionCount() const { return m_selected.size(); }
    int pointCount() const { return m_frame.points.size(); }
    int cornerCount() const { return m_frame.region.size(); }

    // Reads the tracker's frame at `seconds` again. Does nothing while a drag runs.
    Q_INVOKABLE void refresh();
    // {kind: "point"|"", index} for a position in item pixels; a point's hit area is at least
    // minSide square, which the caller sets from the press device.
    Q_INVOKABLE TrackerHitView hitTest(double x, double y, double minSide = 24) const;
    // {x, y, pw, ph, sw, sh (item px; the dragged values while one runs), nx, ny, boxW (normalized),
    // confidence, tint: "good"|"warn"|"bad", has, ghost, userKey, shown, selected}. Empty when there is no such point.
    Q_INVOKABLE TrackerPointView pointInfo(int index) const;
    Q_INVOKABLE QPointF cornerAt(int index) const;
    // Starts a drag of kind "point" (the selection moves together), "corner", "pattern" or "search"
    // (the box resizes about its centre). `extend` toggles the point in the selection instead of
    // replacing it. False when nothing can be dragged.
    Q_INVOKABLE bool beginDrag(const QString &kind, int index, double x, double y, bool extend = false);
    Q_INVOKABLE void dragTo(double x, double y, bool constrain = false);
    // The kind when the drag moved something, else "". Marker moves are preview edits the caller
    // commits; corner and size changes are written here, each as its own undo step.
    Q_INVOKABLE QString endDrag();
    // Drops a drag without writing; the caller reverts the project.
    Q_INVOKABLE void cancelDrag();
    // Moves the selected points (all of them when none is selected) by a pixel delta, as preview edits.
    Q_INVOKABLE void nudge(double dx, double dy);
    Q_INVOKABLE void selectInRect(double x0, double y0, double x1, double y1, bool extend);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(int index) const;

signals:
    void trackingChanged();
    void clipIdChanged();
    void trackerIdChanged();
    void secondsChanged();
    void minConfidenceChanged();
    void showTrailsChanged();
    void lineWidthChanged();
    void layoutChanged();
    void selectionChanged();
    void colorsChanged();
    void frameChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    QPointF pointPos(int i) const;
    QPointF cornerPos(int i) const;

    QPointer<TrackingController> m_tracking;
    QString m_clipId;
    QString m_trackerId;
    double m_seconds = 0;
    double m_minConfidence = 0.5;
    bool m_showTrails = true;
    double m_lineWidth = 1;
    QColor m_pattern, m_trail, m_good, m_warn, m_bad, m_userKey, m_region, m_search;
    TrackingController::FrameView m_frame;

    QSizeF boxPx(const TrackingController::FramePoint &p, bool search) const;
    void bump();
    QVector<int> targets() const;

    enum class Drag { None, Point, Corner, Pattern, Search };
    Drag m_drag = Drag::None;
    int m_dragIndex = -1;
    QPointF m_dragPress;
    QHash<int, QPointF> m_dragStart;
    QHash<int, QPointF> m_dragNorms;
    double m_dragWidth = 0;
    bool m_dragMoved = false;
    QVector<QPointF> m_dragCorners;
    QSet<int> m_selected;
    int m_revision = 0;
};
