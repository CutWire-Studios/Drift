#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSGGeometry>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QTimer>

#include "ui/timeline/TimelineLayout.h"
#include "ui/timeline/TimelineViewState.h"

class AppController;
class AssetLibrary;
class Haptics;
class TimelineClipsModel;

// What the panel's drop rules need about one clip, read by TimelineTrackArea.
struct TimelineClipInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString adjustmentKind MEMBER adjustmentKind FINAL)
public:
    QString id;
    double start = 0.0;
    double duration = 0.0;
    QString kind;
    QString adjustmentKind;
    bool operator==(const TimelineClipInfo &) const = default;
};

// The clips of one track, filtered to those that need a QML overlay right now: the selected ones
// (trim handles, fade dots, the context menu) and, with a pointer, the one under it (so its trim
// strips can be approached). Everything else is drawn by TimelineTrackItem alone.
class ActiveClipsModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    enum { SourceIndexRole = Qt::UserRole + 1000 };

    explicit ActiveClipsModel(QObject *parent = nullptr);

    void setSourceClips(TimelineClipsModel *model);
    void setActiveIds(const QSet<QString> &ids);
    const QSet<QString> &activeIds() const { return m_ids; }

    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    void announceSourceIndexes();

    QSet<QString> m_ids;
};

// One track row's clips, drawn straight into the scene graph.
//
// Replaces a QML delegate per clip — ~45 objects and a few hundred bindings each, all of them
// alive for every clip in the project whether on screen or not. This builds nodes for the clips
// inside the viewport only, rebuilds them when something they show actually changed, and handles
// the body gestures (select, move, context menu) itself. Trim handles and fade dots stay in QML,
// on an overlay that only exists for the clips in activeClips.
class TimelineTrackItem : public QQuickItem
{
    Q_OBJECT

    Q_PROPERTY(TimelineViewState *viewState READ viewState WRITE setViewState NOTIFY viewStateChanged FINAL)
    Q_PROPERTY(QObject *clipsModel READ clipsModel WRITE setClipsModel NOTIFY clipsModelChanged FINAL)
    Q_PROPERTY(int trackIndex READ trackIndex WRITE setTrackIndex NOTIFY trackChanged FINAL)
    Q_PROPERTY(QString trackType READ trackType WRITE setTrackType NOTIFY trackChanged FINAL)
    Q_PROPERTY(int clipDisplay READ clipDisplay WRITE setClipDisplay NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool trackDimmed READ trackDimmed WRITE setTrackDimmed NOTIFY trackChanged FINAL)
    Q_PROPERTY(bool showChannelWaveforms READ showChannelWaveforms WRITE setShowChannelWaveforms NOTIFY trackChanged FINAL)
    Q_PROPERTY(QObject *editor READ editor WRITE setEditor NOTIFY servicesChanged FINAL)
    Q_PROPERTY(QObject *assets READ assets WRITE setAssets NOTIFY servicesChanged FINAL)
    Q_PROPERTY(QObject *haptics READ haptics WRITE setHaptics NOTIFY servicesChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *activeClips READ activeClips CONSTANT FINAL)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged FINAL)
    Q_PROPERTY(bool slipTool READ slipTool WRITE setSlipTool NOTIFY slipToolChanged FINAL)
    // Touch only: a clip is picked up (held, or being dragged). The panel stops panning for it.
    Q_PROPERTY(bool lifted READ lifted NOTIFY draggingChanged FINAL)
    Q_PROPERTY(bool lastPressTouch READ lastPressTouch NOTIFY lastPressTouchChanged FINAL)
    Q_PROPERTY(QPointF dragPointer READ dragPointer NOTIFY dragPointerChanged FINAL)
    Q_PROPERTY(QString hoverToolTip READ hoverToolTip NOTIFY hoverToolTipChanged FINAL)
    Q_PROPERTY(QRectF hoverToolTipRect READ hoverToolTipRect NOTIFY hoverToolTipChanged FINAL)

public:
    explicit TimelineTrackItem(QQuickItem *parent = nullptr);
    ~TimelineTrackItem() override;

    TimelineViewState *viewState() const { return m_viewState; }
    void setViewState(TimelineViewState *state);
    QObject *clipsModel() const;
    void setClipsModel(QObject *model);
    int trackIndex() const { return m_trackIndex; }
    void setTrackIndex(int index);
    QString trackType() const { return m_trackType; }
    void setTrackType(const QString &type);
    int clipDisplay() const { return m_clipDisplay; }
    void setClipDisplay(int display);
    bool trackDimmed() const { return m_trackDimmed; }
    void setTrackDimmed(bool dimmed);
    bool showChannelWaveforms() const { return m_showChannelWaveforms; }
    void setShowChannelWaveforms(bool show);
    QObject *editor() const;
    void setEditor(QObject *editor);
    QObject *assets() const;
    void setAssets(QObject *assets);
    QObject *haptics() const;
    void setHaptics(QObject *haptics);
    QAbstractItemModel *activeClips() const { return m_activeClips; }
    bool dragging() const { return m_drag.moving; }
    bool slipTool() const { return m_slipTool; }
    void setSlipTool(bool on);
    bool lifted() const;
    bool lastPressTouch() const { return m_lastPressTouch; }
    QPointF dragPointer() const { return m_drag.pointer; }
    QString hoverToolTip() const { return m_hoverToolTip; }
    QRectF hoverToolTipRect() const { return m_hoverToolTipRect; }

    // The overlay's trim preview. Trims never touch the project until release, so the body has to
    // be told where the edge currently is.
    Q_INVOKABLE void setLivePreview(const QString &clipId, bool active, double start,
                                    double duration, double inPoint, double outPoint);
    // Re-applies the drag at the last pointer position, after the view scrolled under it.
    Q_INVOKABLE void refreshDrag();
    // Top of the row the panel resolved the dragged clip onto, in this item's coordinates, so the
    // clip draws seated in that row instead of floating with the pointer. NaN lets it float.
    Q_INVOKABLE void setDragRowTop(double top);
    // What the panel's drop rules need about a clip: id, start, duration, kind.
    Q_INVOKABLE TimelineClipInfo clipInfo(int index) const;

    // The volume line a pointer can drag over a clip's waveform, in the clip's own coordinates (the
    // overlay item sits exactly over the drawn clip). All of them are false or 0 for a clip that
    // draws no full waveform.
    // True when (x, y) is within a few pixels of the line.
    Q_INVOKABLE bool volumeLineHit(const QString &clipId, double x, double y) const;
    // The clip's linear gain at local x.
    Q_INVOKABLE double volumeLineGain(const QString &clipId, double x) const;
    // The dB to shift the whole curve by so the line passes through pointer y, given the gain it
    // had at the press.
    Q_INVOKABLE double volumeDragDeltaDb(const QString &clipId, double pressGain, double y) const;
    // What the pointer's height means as a level, for the drag read-out.
    Q_INVOKABLE QString volumeDragLabel(const QString &clipId, double y) const;

    // Exposes the drawn clips to assistive technology as children of the track item.
    static void installAccessibility();

signals:
    void viewStateChanged();
    void clipsModelChanged();
    void trackChanged();
    void servicesChanged();
    void draggingChanged();
    void dragPointerChanged();
    void lastPressTouchChanged();
    void hoverToolTipChanged();
    void slipToolChanged();

    // The slip tool's drag (also Alt+drag on a selected clip): the media slides under the clip.
    // dxPixels is the pointer's x minus the press x, in item pixels.
    void slipStarted(int clipIndex);
    void slipUpdated(int clipIndex, qreal dxPixels);
    void slipFinished(int clipIndex, qreal dxPixels, bool moved);
    void slipCanceled(int clipIndex);

    // Body gestures that need the panel's policy (landing preview, cross-track drop rules).
    // Rects are the dragged clip's, in this item's coordinates.
    void moveStarted(int clipIndex);
    void moveUpdated(int clipIndex, const QRectF &rect, qreal dx, qreal dy);
    void moveFinished(int clipIndex, const QRectF &rect);
    void moveCanceled();
    void contextMenuRequested(int clipIndex);
    // A right-click that landed on one of the clip's keyframe markers, with the key's time in
    // timeline seconds. The clip's own menu is not opened for it.
    void keyframeMenuRequested(int clipIndex, double seconds);
    void toggleSelectionRequested(int clipIndex);

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void releaseResources() override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    bool contains(const QPointF &point) const override;

    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

public:
    struct Label
    {
        QString text;
        QPointF origin; // top-left of the layout, relative to the node origin
        double pixelSize = 10.0;
        QColor color;
        bool bold = false;
    };
    struct Tile
    {
        QString key;
        QImage image;
        QRectF target;
        QRectF source;
        // The rounded clip outline, set only on tiles that reach a clip end.
        QVector<QPointF> clip;
    };

private:
    friend class TimelineTrackAccessible;
    friend class TimelineClipAccessible;

    struct ClipVisual
    {
        int index = -1;
        QString id;
        QRectF rect;
        bool selected = false;
        QList<QPair<QRectF, QString>> toolTips;
        // Keyframe markers: the hit rect of each one and the key's time in timeline seconds.
        QList<QPair<QRectF, double>> keys;
    };

    struct DragState
    {
        bool pressed = false;
        bool moving = false;
        bool armed = false;
        bool didDrag = false;
        bool rightButton = false;
        bool touch = false; // this press came from a finger (or the touch-only Android timeline)
        bool menuOpened = false;
        bool slipping = false; // a slip drag owns this press
        int clipIndex = -1;
        QString clipId;
        QRectF pressRect;
        QPointF pressItemPos;
        double pressSceneY = 0.0;
        QPointF liftItemPos; // where the finger was when the long-press picked the clip up
        QPointF lastScenePos;
        QPointF pointer;
        QRectF rect;
        double minX = 0.0;
        double minY = 0.0;
        double maxY = 0.0;
        bool wasSelected = false;
        // The clip keeps to its own row until the pointer has clearly left it; after that it
        // follows vertically for the rest of the gesture.
        bool yUnlocked = false;
        double rowTop = qQNaN();
    };

    struct LivePreview
    {
        double start = 0.0;
        double duration = 0.0;
        double inPoint = 0.0;
        double outPoint = 0.0;
    };

    struct WaveCacheEntry
    {
        QString key;
        QVector<float> peaks;       // merged lane
        QList<QVector<float>> lanes; // per channel, when split
        QStringList names;
    };

    void scheduleRebuild();
    void onViewChanged();
    void onMoveFollowChanged();
    void onTrimFollowChanged();
    void updateActiveSet();
    void build();
    void appendClip(int index, const QRectF &rect, bool selected, bool lit, bool lifted);
    void buildWaveform(int index, const QRectF &area, double clipX, double clipWidth,
                       double inPoint, double outPoint, bool bar, const QString &cacheId,
                       double fullX, double fullWidth, const QRectF &clipRect, double clipRadius,
                       int clipCorners);
    void buildVolumeLine(int index, const QRectF &area, const QRectF &clipRect, double clipRadius,
                         int clipCorners);
    // The index of the clip with this id when it draws a full waveform, else -1, with the area the volume line spans.
    int volumeLineRow(const QString &clipId, QRectF *area, QRectF *rect) const;
    void buildFilmstrip(int index, const QRectF &body, const QRectF &clipRect, double clipRadius,
                        int clipCorners, double inPoint, double outPoint);
    void appendTile(const QString &key, const QImage &image, const QRectF &target,
                    const QRectF &source, const QRectF &clipRect, double clipRadius,
                    int clipCorners);
    void appendKeyframeMarkers(int index, const QRectF &rect, double centerY, double keySize,
                               ClipVisual *visual);
    // The key marker under `point` on the clip drawn at `index`, in timeline seconds, or -1.
    double keyframeAt(int index, const QPointF &point) const;
    QRectF effectiveRect(int index, double *inPoint = nullptr, double *outPoint = nullptr) const;
    int clipAt(const QPointF &point, timelinelayout::Zone *zone = nullptr) const;
    double edgeMargin(double clipWidth) const;
    double hotspotExtra() const;
    bool isSelected(int index) const;
    QSet<int> m_selectedClips;
    void setHovered(const QString &clipId, bool body, const QPointF &point);
    void beginMove();
    void applyDrag(const QPointF &scenePos);
    void finishPress(bool canceled);
    void setToolTip(const QString &text, const QRectF &rect);
    void callHaptic(const char *method);

    QPointer<TimelineViewState> m_viewState;
    QPointer<TimelineClipsModel> m_clips;
    QPointer<AppController> m_editor;
    QPointer<AssetLibrary> m_assets;
    QPointer<QObject> m_haptics;
    bool m_slipTool = false;
    ActiveClipsModel *m_activeClips = nullptr;
    int m_trackIndex = -1;
    QString m_trackType;
    int m_clipDisplay = 1;
    bool m_showChannelWaveforms = false;
    bool m_trackDimmed = false;

    timelinelayout::Window m_window;
    double m_builtPxPerSecond = 0.0;
    QHash<QString, LivePreview> m_livePreviews;
    bool m_rippleShiftDrawn = false;
    QHash<QString, WaveCacheEntry> m_waveCache;
    QString m_hoverId;
    bool m_hoverBody = false;
    QString m_hoverToolTip;
    QRectF m_hoverToolTipRect;
    DragState m_drag;
    QTimer m_longPress;
    bool m_lastPressTouch = false;

    // Built on the GUI thread in updatePolish, consumed by updatePaintNode. Coordinates are
    // relative to m_originX so vertices stay small on a long timeline.
    double m_originX = 0.0;
    QVector<QSGGeometry::ColoredPoint2D> m_under;
    QVector<QSGGeometry::ColoredPoint2D> m_over;
    QVector<Tile> m_tiles;
    QVector<Label> m_labels;
    QList<ClipVisual> m_visible;
    QString m_fontFamily;
    int m_frameCounter = 0;
};
