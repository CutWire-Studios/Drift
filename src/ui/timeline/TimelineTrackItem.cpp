#include "ui/timeline/TimelineTrackItem.h"

#include "ui/timeline/ClipThumbnailStore.h"
#include "ui/timeline/TimelineCursors.h"
#include "ui/timeline/TimelineViewState.h"
#include "app/editor/AppController.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/TimelineClipsModel.h"
#include "app/editor/sessions/MaskingController.h"
#include "playback/stats/PerfLog.h"
#include "playback/PlaybackEngine.h"

#include <QAccessible>
#include <QAccessibleObject>
#include <QFont>
#include <QFontMetricsF>
#include <QCursor>
#include <QGuiApplication>
#include <QMatrix4x4>
#include <QPointingDevice>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGTextNode>
#include <QSGTransformNode>
#include <QSGVertexColorMaterial>
#include <QStyleHints>
#include <QTextLayout>

#include <algorithm>
#include <cmath>
#include <limits>

using timelinelayout::Zone;

namespace {

using Vertex = QSGGeometry::ColoredPoint2D;

constexpr int kCornerSegments = 5;
constexpr double kWaveformWindowMax = 4096.0;
constexpr double kFilmstripTileWidth = 120.0;
constexpr int kFilmstripFrameCount = 8;
constexpr int kMaxCachedTextures = 160;
constexpr qsizetype kMaxCachedTextureBytes = 64ll * 1024 * 1024;
constexpr double kVerticalUnlockMinPx = 24.0;
constexpr double kVerticalUnlockRowFraction = 0.6;

Vertex vertex(double x, double y, const QColor &c, double alphaScale = 1.0)
{
    const double a = c.alphaF() * alphaScale;
    Vertex v;
    v.set(float(x), float(y), uchar(std::lround(c.redF() * a * 255.0)),
          uchar(std::lround(c.greenF() * a * 255.0)), uchar(std::lround(c.blueF() * a * 255.0)),
          uchar(std::lround(a * 255.0)));
    return v;
}

void appendTriangle(QVector<Vertex> &out, const Vertex &a, const Vertex &b, const Vertex &c)
{
    out.append(a);
    out.append(b);
    out.append(c);
}

void appendQuad(QVector<Vertex> &out, const Vertex &tl, const Vertex &tr, const Vertex &br,
                const Vertex &bl)
{
    appendTriangle(out, tl, tr, br);
    appendTriangle(out, tl, br, bl);
}

void appendRect(QVector<Vertex> &out, const QRectF &r, const QColor &c, double ox)
{
    if (r.width() <= 0.0 || r.height() <= 0.0 || c.alpha() == 0)
        return;
    const double l = r.left() - ox;
    const double rr = r.right() - ox;
    appendQuad(out, vertex(l, r.top(), c), vertex(rr, r.top(), c), vertex(rr, r.bottom(), c),
               vertex(l, r.bottom(), c));
}

enum Corner { TopRight = 1, BottomRight = 2, BottomLeft = 4, TopLeft = 8, AllCorners = 15 };

// Clockwise outline of a rounded rect; corners outside `corners` stay square.
QVector<QPointF> roundedPolygon(const QRectF &r, double radius, int corners = AllCorners)
{
    radius = std::clamp(radius, 0.0, std::min(r.width(), r.height()) / 2.0);
    QVector<QPointF> pts;
    if (radius < 0.5 || corners == 0) {
        pts = {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
        return pts;
    }
    const QPointF squareCorners[4] = {r.topRight(), r.bottomRight(), r.bottomLeft(), r.topLeft()};
    const QPointF centers[4] = {
        {r.right() - radius, r.top() + radius},
        {r.right() - radius, r.bottom() - radius},
        {r.left() + radius, r.bottom() - radius},
        {r.left() + radius, r.top() + radius},
    };
    // Start angles, clockwise in screen space (y down): top-right corner sweeps from -90 to 0.
    const double starts[4] = {-M_PI / 2.0, 0.0, M_PI / 2.0, M_PI};
    pts.reserve(4 * (kCornerSegments + 1));
    for (int c = 0; c < 4; ++c) {
        if (!(corners & (1 << c))) {
            pts.append(squareCorners[c]);
            continue;
        }
        for (int i = 0; i <= kCornerSegments; ++i) {
            const double a = starts[c] + (M_PI / 2.0) * i / kCornerSegments;
            pts.append({centers[c].x() + radius * std::cos(a), centers[c].y() + radius * std::sin(a)});
        }
    }
    return pts;
}

// Convex fill with a half-pixel feathered edge, which is all the antialiasing a clip corner needs.
void appendConvex(QVector<Vertex> &out, const QVector<QPointF> &pts, const QColor &c, double ox)
{
    const int n = pts.size();
    if (n < 3 || c.alpha() == 0)
        return;
    QPointF center;
    for (const QPointF &p : pts)
        center += p;
    center /= n;

    QVector<QPointF> inner(n);
    QVector<QPointF> outer(n);
    for (int i = 0; i < n; ++i) {
        QPointF d = pts[i] - center;
        const double len = std::hypot(d.x(), d.y());
        if (len > 1e-6)
            d /= len;
        inner[i] = pts[i] - d * 0.5;
        outer[i] = pts[i] + d * 0.5;
    }
    const Vertex vc = vertex(center.x() - ox, center.y(), c);
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const Vertex ai = vertex(inner[i].x() - ox, inner[i].y(), c);
        const Vertex aj = vertex(inner[j].x() - ox, inner[j].y(), c);
        appendTriangle(out, vc, ai, aj);
        const Vertex bi = vertex(outer[i].x() - ox, outer[i].y(), c, 0.0);
        const Vertex bj = vertex(outer[j].x() - ox, outer[j].y(), c, 0.0);
        appendQuad(out, ai, aj, bj, bi);
    }
}

void appendRoundedRect(QVector<Vertex> &out, const QRectF &r, double radius, const QColor &c,
                       double ox, int corners = AllCorners)
{
    if (r.width() <= 0.0 || r.height() <= 0.0)
        return;
    appendConvex(out, roundedPolygon(r, radius, corners), c, ox);
}

// Keeps the part of a convex polygon where a*x + b*y <= limit.
QVector<QPointF> clipHalfPlane(const QVector<QPointF> &poly, double a, double b, double limit)
{
    QVector<QPointF> out;
    const int n = poly.size();
    for (int i = 0; i < n; ++i) {
        const QPointF p = poly[i];
        const QPointF q = poly[(i + 1) % n];
        const double dp = a * p.x() + b * p.y() - limit;
        const double dq = a * q.x() + b * q.y() - limit;
        if (dp <= 0.0)
            out.append(p);
        if ((dp < 0.0 && dq > 0.0) || (dp > 0.0 && dq < 0.0))
            out.append(p + (q - p) * (dp / (dp - dq)));
    }
    return out;
}

// 45 degree stripes (rising to the right) over a rounded rect, each one the exact intersection of
// a diagonal band with the rect's outline. Anchored to the rect's top-left so they travel with the
// clip, and cut to [minX, maxX] so a long clip only pays for what is on screen.
void appendStripes(QVector<Vertex> &out, const QRectF &r, double radius, int corners, const QColor &c,
                   double ox, double minX, double maxX)
{
    constexpr double kSpacing = 8.0;
    constexpr double kWidth = 3.0;
    if (r.width() <= 0.0 || r.height() <= 0.0 || c.alpha() == 0)
        return;
    QVector<QPointF> poly = clipHalfPlane(roundedPolygon(r, radius, corners), -1.0, 0.0, -minX);
    poly = clipHalfPlane(poly, 1.0, 0.0, maxX);
    if (poly.size() < 3)
        return;
    double lo = poly[0].x() + poly[0].y();
    double hi = lo;
    for (const QPointF &p : std::as_const(poly)) {
        lo = std::min(lo, p.x() + p.y());
        hi = std::max(hi, p.x() + p.y());
    }
    const double period = kSpacing * M_SQRT2;
    const double band = kWidth * M_SQRT2;
    const double origin = r.left() + r.top();
    for (double k = std::floor((lo - origin) / period); origin + k * period < hi; k += 1.0) {
        const double c0 = origin + k * period;
        QVector<QPointF> piece = clipHalfPlane(poly, -1.0, -1.0, -c0);
        piece = clipHalfPlane(piece, 1.0, 1.0, c0 + band);
        if (piece.size() >= 3)
            appendConvex(out, piece, c, ox);
    }
}

// A border drawn inside the rect, like a QML Rectangle's.
void appendOutline(QVector<Vertex> &out, const QRectF &r, double radius, double width,
                   const QColor &c, double ox, int corners = AllCorners)
{
    if (width <= 0.0 || r.width() <= 2.0 * width || r.height() <= 2.0 * width)
        return;
    const QVector<QPointF> o = roundedPolygon(r, radius, corners);
    const QVector<QPointF> i = roundedPolygon(r.adjusted(width, width, -width, -width),
                                              std::max(0.0, radius - width), corners);
    if (o.size() != i.size())
        return;
    const int n = o.size();
    for (int k = 0; k < n; ++k) {
        const int j = (k + 1) % n;
        appendQuad(out, vertex(o[k].x() - ox, o[k].y(), c), vertex(o[j].x() - ox, o[j].y(), c),
                   vertex(i[j].x() - ox, i[j].y(), c), vertex(i[k].x() - ox, i[k].y(), c));
    }
}

// A keyframe marker: a filled diamond inside a darker rim, so it reads over a filmstrip, a
// waveform and a flat clip body alike.
void appendDiamond(QVector<Vertex> &out, const QPointF &c, double half, const QColor &fill,
                   const QColor &rim, double ox)
{
    const auto diamond = [&c](double h) {
        return QVector<QPointF>{{c.x(), c.y() - h}, {c.x() + h, c.y()},
                                {c.x(), c.y() + h}, {c.x() - h, c.y()}};
    };
    appendConvex(out, diamond(half), rim, ox);
    appendConvex(out, diamond(std::max(0.75, half - 1.25)), fill, ox);
}

// A polyline stroked as quads; GL line widths above 1 are not portable.
void appendStroke(QVector<Vertex> &out, const QVector<QPointF> &pts, double width,
                  const QColor &c, double ox)
{
    const double half = width / 2.0;
    for (int k = 0; k + 1 < pts.size(); ++k) {
        const QPointF a = pts[k];
        const QPointF b = pts[k + 1];
        QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-6)
            continue;
        const QPointF nrm(-d.y() / len * half, d.x() / len * half);
        appendQuad(out, vertex(a.x() + nrm.x() - ox, a.y() + nrm.y(), c),
                   vertex(b.x() + nrm.x() - ox, b.y() + nrm.y(), c),
                   vertex(b.x() - nrm.x() - ox, b.y() - nrm.y(), c),
                   vertex(a.x() - nrm.x() - ox, a.y() - nrm.y(), c));
    }
}

// A dashed rectangle outline, cut to [minX, maxX] so a long clip only pays for what is on screen.
void appendDashedOutline(QVector<Vertex> &out, const QRectF &r, double width, const QColor &c,
                         double ox, double minX, double maxX)
{
    constexpr double kDash = 6.0;
    constexpr double kGap = 4.0;
    if (r.width() <= 2.0 * width || r.height() <= 2.0 * width)
        return;
    const QRectF in = r.adjusted(width / 2.0, width / 2.0, -width / 2.0, -width / 2.0);
    const auto horizontal = [&](double y) {
        const double from = std::max(in.left(), minX);
        const double to = std::min(in.right(), maxX);
        double x = in.left() + std::floor((from - in.left()) / (kDash + kGap)) * (kDash + kGap);
        for (; x < to; x += kDash + kGap) {
            const double a = std::max(x, from);
            const double b = std::min(x + kDash, to);
            if (b > a)
                appendStroke(out, {QPointF(a, y), QPointF(b, y)}, width, c, ox);
        }
    };
    horizontal(in.top());
    horizontal(in.bottom());
    for (const double x : {in.left(), in.right()}) {
        if (x < minX || x > maxX)
            continue;
        for (double y = in.top(); y < in.bottom(); y += kDash + kGap)
            appendStroke(out, {QPointF(x, y), QPointF(x, std::min(y + kDash, in.bottom()))}, width, c, ox);
    }
}

// Repeating ">" chevrons, the pattern for a gap between clips: "\" down to the middle, "/" back.
void appendChevrons(QVector<Vertex> &out, const QRectF &r, double width, const QColor &c, double ox,
                    double minX, double maxX)
{
    const double from = std::max(r.left(), minX);
    const double to = std::min(r.right(), maxX);
    const double depth = r.height() / 2.0;
    if (to <= from || depth < 2.0)
        return;
    constexpr double kStep = 8.0;
    const double mid = r.center().y();
    // Keeps the part of a segment that lies within [from, to].
    const auto clipped = [&](QPointF a, QPointF b) {
        const double lo = std::max(std::min(a.x(), b.x()), from);
        const double hi = std::min(std::max(a.x(), b.x()), to);
        if (hi <= lo)
            return;
        const auto at = [&](double x) { return QPointF(x, a.y() + (b.y() - a.y()) * (x - a.x()) / (b.x() - a.x())); };
        appendStroke(out, {at(lo), at(hi)}, width, c, ox);
    };
    for (double x = std::floor((from - depth) / kStep) * kStep; x < to; x += kStep) {
        const QPointF top(x, r.top());
        const QPointF tip(x + depth, mid);
        const QPointF bottom(x, r.bottom());
        if (x >= from && x + depth <= to) {
            appendStroke(out, {top, tip, bottom}, width, c, ox);
        } else {
            clipped(top, tip);
            clipped(tip, bottom);
        }
    }
}

// A sparse dot grid, the pattern for the empty run before a track's first clip.
void appendDotGrid(QVector<Vertex> &out, const QRectF &r, const QColor &c, double ox, double minX,
                   double maxX)
{
    constexpr double kStep = 8.0;
    constexpr double kDot = 1.5;
    const double from = std::max(r.left(), minX);
    const double to = std::min(r.right(), maxX);
    if (to <= from || r.height() < kStep)
        return;
    const double top = r.top() + std::fmod(r.height() - kDot, kStep) / 2.0;
    int row = 0;
    for (double y = top; y + kDot <= r.bottom(); y += kStep, ++row) {
        const double shift = row % 2 ? kStep / 2.0 : 0.0;
        for (double x = std::floor((from - shift) / kStep) * kStep + shift; x + kDot <= to; x += kStep) {
            if (x >= from)
                appendRect(out, QRectF(x, y, kDot, kDot), c, ox);
        }
    }
}

QFont labelFont(const QString &family, double pixelSize, bool bold)
{
    QFont font(family);
    // QML's font.pixelSize is an int; the theme's fractional sizes truncate there too.
    font.setPixelSize(qMax(1, int(pixelSize)));
    if (bold)
        font.setWeight(QFont::DemiBold);
    return font;
}

// What the text looks like, not where it is: position lives on the label's transform, so a label
// that only moved (a dragged clip, a scroll into the next chunk) keeps its laid-out node.
QString labelKey(const TimelineTrackItem::Label &l)
{
    return QStringLiteral("%1|%2|%3|%4")
        .arg(l.text)
        .arg(l.pixelSize)
        .arg(l.color.rgba())
        .arg(l.bold);
}

// Crops `source` to the aspect of `target` about its centre, like Image.PreserveAspectCrop.
QRectF aspectCrop(const QRectF &source, const QSizeF &target)
{
    if (source.isEmpty() || target.isEmpty())
        return source;
    const double sa = source.width() / source.height();
    const double ta = target.width() / target.height();
    if (sa > ta) {
        const double w = source.height() * ta;
        return QRectF(source.center().x() - w / 2.0, source.top(), w, source.height());
    }
    const double h = source.width() / ta;
    return QRectF(source.left(), source.center().y() - h / 2.0, source.width(), h);
}

// Clips `target` to `bounds` and trims the matching share off `source`.
bool clipTile(QRectF &target, QRectF &source, const QRectF &bounds)
{
    const QRectF clipped = target.intersected(bounds);
    if (clipped.isEmpty())
        return false;
    const double sx = source.width() / target.width();
    const double sy = source.height() / target.height();
    source = QRectF(source.left() + (clipped.left() - target.left()) * sx,
                    source.top() + (clipped.top() - target.top()) * sy, clipped.width() * sx,
                    clipped.height() * sy);
    target = clipped;
    return true;
}

class TrackRootNode : public QSGTransformNode
{
public:
    TrackRootNode()
    {
        under = makeGeometryNode();
        appendChildNode(under);
        tiles = new QSGNode;
        appendChildNode(tiles);
        over = makeGeometryNode();
        appendChildNode(over);
        texts = new QSGNode;
        appendChildNode(texts);
    }
    ~TrackRootNode() override { qDeleteAll(textures); }

    static QSGGeometryNode *makeGeometryNode()
    {
        auto *node = new QSGGeometryNode;
        auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
        return node;
    }

    static void fill(QSGGeometryNode *node, const QVector<Vertex> &vertices)
    {
        QSGGeometry *g = node->geometry();
        g->allocate(vertices.size());
        if (!vertices.isEmpty())
            std::memcpy(g->vertexDataAsColoredPoint2D(), vertices.constData(),
                        size_t(vertices.size()) * sizeof(Vertex));
        node->markDirty(QSGNode::DirtyGeometry);
    }

    QSGGeometryNode *under = nullptr;
    QSGNode *tiles = nullptr;
    QSGGeometryNode *over = nullptr;
    QSGNode *texts = nullptr;
    QHash<QString, QSGTexture *> textures;
    QHash<QString, int> textureStamps;
    QHash<QString, qsizetype> textureBytes;
    qsizetype cachedTextureBytes = 0;
    QList<QSGImageNode *> images;
    QList<QSGClipNode *> clips;
    // Several clips can carry the same label (a split clip keeps its name), so each look maps to
    // a list of placed nodes. The transform owns its text node.
    QHash<QString, QList<QSGTransformNode *>> labels;
};

} // namespace

// --- ActiveClipsModel ----------------------------------------------------------------------------

ActiveClipsModel::ActiveClipsModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
}

void ActiveClipsModel::setSourceClips(TimelineClipsModel *model)
{
    if (sourceModel())
        disconnect(sourceModel(), nullptr, this, nullptr);
    setSourceModel(model);
    if (!model)
        return;
    // A clip inserted or removed ahead of an active one shifts its index without changing the
    // row the overlay is bound to, so say so explicitly.
    connect(model, &QAbstractItemModel::rowsInserted, this, &ActiveClipsModel::announceSourceIndexes);
    connect(model, &QAbstractItemModel::rowsRemoved, this, &ActiveClipsModel::announceSourceIndexes);
    connect(model, &QAbstractItemModel::rowsMoved, this, &ActiveClipsModel::announceSourceIndexes);
    connect(model, &QAbstractItemModel::modelReset, this, &ActiveClipsModel::announceSourceIndexes);
}

void ActiveClipsModel::setActiveIds(const QSet<QString> &ids)
{
    if (ids == m_ids)
        return;
    beginFilterChange();
    m_ids = ids;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

QVariant ActiveClipsModel::data(const QModelIndex &index, int role) const
{
    if (role == SourceIndexRole)
        return mapToSource(index).row();
    return QSortFilterProxyModel::data(index, role);
}

QHash<int, QByteArray> ActiveClipsModel::roleNames() const
{
    QHash<int, QByteArray> roles = QSortFilterProxyModel::roleNames();
    roles.insert(SourceIndexRole, "sourceIndex");
    return roles;
}

bool ActiveClipsModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    return m_ids.contains(idx.data(TimelineClipsModel::ClipIdRole).toString());
}

void ActiveClipsModel::announceSourceIndexes()
{
    if (rowCount() > 0)
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0), {SourceIndexRole});
}

// --- TimelineTrackItem ---------------------------------------------------------------------------

TimelineTrackItem::TimelineTrackItem(QQuickItem *parent)
    : QQuickItem(parent)
    , m_activeClips(new ActiveClipsModel(this))
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);

    m_longPress.setSingleShot(true);
    connect(&m_longPress, &QTimer::timeout, this, [this] {
        if (!m_drag.pressed || m_drag.moving || m_drag.didDrag || m_drag.rightButton)
            return;
        if (!m_drag.touch || !m_viewState || m_viewState->multiSelectActive())
            return;
        m_drag.armed = true;
        m_drag.liftItemPos = mapFromScene(m_drag.lastScenePos);
        // The Flickable may no longer steal this gesture: the clip is picked up.
        setKeepMouseGrab(true);
        setKeepTouchGrab(true);
        callHaptic("pickUp");
        if (m_editor && !isSelected(m_drag.clipIndex))
            m_editor->selectClip(m_trackIndex, m_drag.clipIndex);
        emit draggingChanged();
        scheduleRebuild();
    });

    connect(&ClipThumbnailStore::instance(), &ClipThumbnailStore::imageReady, this,
            [this](const QString &) { scheduleRebuild(); });
}

TimelineTrackItem::~TimelineTrackItem() = default;

void TimelineTrackItem::setViewState(TimelineViewState *state)
{
    if (m_viewState == state)
        return;
    if (m_viewState)
        disconnect(m_viewState, nullptr, this, nullptr);
    m_viewState = state;
    if (m_viewState) {
        connect(m_viewState, &TimelineViewState::viewChanged, this, &TimelineTrackItem::onViewChanged);
        connect(m_viewState, &TimelineViewState::gestureChanged, this,
                &TimelineTrackItem::scheduleRebuild);
        connect(m_viewState, &TimelineViewState::moveFollowChanged, this,
                &TimelineTrackItem::onMoveFollowChanged);
        connect(m_viewState, &TimelineViewState::trimFollowChanged, this,
                &TimelineTrackItem::onTrimFollowChanged);
        connect(m_viewState, &TimelineViewState::styleChanged, this,
                &TimelineTrackItem::scheduleRebuild);
        setAcceptHoverEvents(!m_viewState->touchMode());
    }
    emit viewStateChanged();
    scheduleRebuild();
}

QObject *TimelineTrackItem::clipsModel() const
{
    return m_clips.data();
}

void TimelineTrackItem::setClipsModel(QObject *model)
{
    auto *clips = qobject_cast<TimelineClipsModel *>(model);
    if (m_clips == clips)
        return;
    if (m_clips)
        disconnect(m_clips, nullptr, this, nullptr);
    m_clips = clips;
    m_activeClips->setSourceClips(clips);
    if (m_clips) {
        const auto rebuild = [this] {
            updateActiveSet();
            scheduleRebuild();
        };
        connect(m_clips, &QAbstractItemModel::dataChanged, this, rebuild);
        connect(m_clips, &QAbstractItemModel::rowsInserted, this, rebuild);
        connect(m_clips, &QAbstractItemModel::rowsRemoved, this, rebuild);
        connect(m_clips, &QAbstractItemModel::modelReset, this, rebuild);
    }
    emit clipsModelChanged();
    updateActiveSet();
    scheduleRebuild();
}

void TimelineTrackItem::setTrackIndex(int index)
{
    if (m_trackIndex == index)
        return;
    m_trackIndex = index;
    emit trackChanged();
    updateActiveSet();
    scheduleRebuild();
}

void TimelineTrackItem::setTrackType(const QString &type)
{
    if (m_trackType == type)
        return;
    m_trackType = type;
    emit trackChanged();
    scheduleRebuild();
}

void TimelineTrackItem::setClipDisplay(int display)
{
    if (m_clipDisplay == display)
        return;
    m_clipDisplay = display;
    emit trackChanged();
    scheduleRebuild();
}

void TimelineTrackItem::setTrackDimmed(bool dimmed)
{
    if (m_trackDimmed == dimmed)
        return;
    m_trackDimmed = dimmed;
    emit trackChanged();
    scheduleRebuild();
}

void TimelineTrackItem::setShowChannelWaveforms(bool show)
{
    if (m_showChannelWaveforms == show)
        return;
    m_showChannelWaveforms = show;
    emit trackChanged();
    scheduleRebuild();
}

QObject *TimelineTrackItem::editor() const
{
    return m_editor.data();
}

void TimelineTrackItem::setEditor(QObject *editor)
{
    auto *controller = qobject_cast<AppController *>(editor);
    if (m_editor == controller)
        return;
    if (m_editor)
        disconnect(m_editor, nullptr, this, nullptr);
    m_editor = controller;
    if (m_editor) {
        connect(m_editor, &AppController::selectionChanged, this, [this] {
            QSet<int> selected;
            if (m_clips) {
                const int rows = int(m_clips->rows().size());
                for (int i = 0; i < rows; ++i) {
                    if (isSelected(i))
                        selected.insert(i);
                }
            }
            if (selected == m_selectedClips)
                return;
            m_selectedClips = selected;
            updateActiveSet();
            scheduleRebuild();
        });
        connect(m_editor, &AppController::waveformRangeReady, this, [this](const QString &path) {
            for (auto it = m_waveCache.begin(); it != m_waveCache.end();) {
                if (it->key.startsWith(path + QLatin1Char('|')))
                    it = m_waveCache.erase(it);
                else
                    ++it;
            }
            scheduleRebuild();
        });
        connect(m_editor, &AppController::filmstripTileReady, this, &TimelineTrackItem::scheduleRebuild);
        if (PlaybackEngine *playback = m_editor->playback()) {
            connect(playback, &PlaybackEngine::useProxiesChanged, this,
                    &TimelineTrackItem::scheduleRebuild);
            connect(playback, &PlaybackEngine::proxySizeChanged, this,
                    &TimelineTrackItem::scheduleRebuild);
        }
    }
    emit servicesChanged();
    updateActiveSet();
    scheduleRebuild();
}

QObject *TimelineTrackItem::assets() const
{
    return m_assets.data();
}

void TimelineTrackItem::setAssets(QObject *assets)
{
    auto *library = qobject_cast<AssetLibrary *>(assets);
    if (m_assets == library)
        return;
    if (m_assets)
        disconnect(m_assets, nullptr, this, nullptr);
    m_assets = library;
    if (m_assets)
        connect(m_assets, &AssetLibrary::badgeRevisionChanged, this, &TimelineTrackItem::scheduleRebuild);
    emit servicesChanged();
    scheduleRebuild();
}

QObject *TimelineTrackItem::haptics() const
{
    return m_haptics.data();
}

void TimelineTrackItem::setHaptics(QObject *haptics)
{
    if (m_haptics == haptics)
        return;
    m_haptics = haptics;
    emit servicesChanged();
}

void TimelineTrackItem::setSlipTool(bool on)
{
    if (m_slipTool == on)
        return;
    m_slipTool = on;
    if (!on)
        unsetCursor();
    emit slipToolChanged();
}

bool TimelineTrackItem::lifted() const
{
    return (m_drag.moving || m_drag.armed) && m_drag.touch;
}

TimelineClipInfo TimelineTrackItem::clipInfo(int index) const
{
    if (!m_clips || index < 0 || index >= m_clips->rows().size())
        return {};
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    return {row.id, row.start, row.duration, row.kind, row.adjustmentKind};
}

namespace {

constexpr double kVolumeLineWidth = 1.5;
constexpr double kVolumeLineReach = 4.0;

// The volume keys are over the whole clip, so `x` is measured from its left edge and `width` is
// the whole clip's, whichever repeat it falls in.
double volumeGainAt(const TimelineClipsModel::Row &row, double x, double width)
{
    if (row.volumeTyped.isEmpty() || width <= 0.0)
        return 1.0;
    return std::clamp(row.volumeTyped.evaluateAt(drift::secondsToUs(x / width * row.duration)), 0.0,
                      2.0);
}

} // namespace

int TimelineTrackItem::volumeLineRow(const QString &clipId, QRectF *area, QRectF *rect) const
{
    if (!m_clips || !m_viewState || !m_editor)
        return -1;
    const bool audio = m_trackType == QLatin1String("audio");
    if (!audio && !(m_trackType == QLatin1String("video") && m_clipDisplay == 2))
        return -1;
    const auto &rows = m_clips->rows();
    for (int i = 0; i < rows.size(); ++i) {
        const TimelineClipsModel::Row &row = rows.at(i);
        if (row.id != clipId)
            continue;
        if (row.path.isEmpty() || (!audio && !row.hasEmbeddedAudio))
            return -1;
        *rect = effectiveRect(i);
        const double band = std::min(m_viewState->styleValues().headerBandHeight,
                                     std::max(0.0, rect->height() * 0.5));
        *area = QRectF(rect->left(), rect->top() + band, rect->width(),
                       std::max(0.0, rect->height() - band));
        return area->height() > 0.0 ? i : -1;
    }
    return -1;
}

bool TimelineTrackItem::volumeLineHit(const QString &clipId, double x, double y) const
{
    QRectF area;
    QRectF rect;
    const int index = volumeLineRow(clipId, &area, &rect);
    if (index < 0 || x < 0.0 || x > rect.width())
        return false;
    const double lineY = area.bottom() - rect.top()
                         - timelinelayout::volumeLineFraction(volumeGainAt(m_clips->rows().at(index), x, rect.width()))
                               * area.height();
    return std::abs(y - lineY) <= kVolumeLineReach;
}

double TimelineTrackItem::volumeLineGain(const QString &clipId, double x) const
{
    QRectF area;
    QRectF rect;
    const int index = volumeLineRow(clipId, &area, &rect);
    return index >= 0 ? volumeGainAt(m_clips->rows().at(index), x, rect.width()) : 0.0;
}

double TimelineTrackItem::volumeDragDeltaDb(const QString &clipId, double pressGain, double y) const
{
    QRectF area;
    QRectF rect;
    if (volumeLineRow(clipId, &area, &rect) < 0)
        return 0.0;
    const double newGain = timelinelayout::volumeFromLineFraction(
        (area.bottom() - rect.top() - y) / area.height());
    if (newGain <= 0.0)
        return -200.0;
    // A muted clip has no level to scale from, so it comes back up from the bottom of the line.
    const double refGain = pressGain > 0.0 ? pressGain : timelinelayout::volumeFromLineFraction(1e-9);
    return 20.0 * std::log10(newGain / refGain);
}

QString TimelineTrackItem::volumeDragLabel(const QString &clipId, double y) const
{
    QRectF area;
    QRectF rect;
    if (volumeLineRow(clipId, &area, &rect) < 0)
        return {};
    const double gain = timelinelayout::volumeFromLineFraction(
        (area.bottom() - rect.top() - y) / area.height());
    if (gain <= 0.0)
        return tr("Muted");
    return tr("%1 dB").arg(20.0 * std::log10(gain), 0, 'f', 1);
}

void TimelineTrackItem::setLivePreview(const QString &clipId, bool active, double start,
                                       double duration, double inPoint, double outPoint)
{
    if (active)
        m_livePreviews.insert(clipId, {start, duration, inPoint, outPoint});
    else if (!m_livePreviews.remove(clipId))
        return;
    scheduleRebuild();
}

void TimelineTrackItem::scheduleRebuild()
{
    polish();
}

// A drag writes the follow offset on every move; redrawing every track for it was most of the
// per-move cost on a phone. Only a track with a selected clip other than the one being dragged has
// anything that moves.
void TimelineTrackItem::onMoveFollowChanged()
{
    if (!m_viewState || !m_clips || !m_viewState->moveFollowActive())
        return;
    const bool leaderTrack = m_viewState->moveLeaderTrack() == m_trackIndex;
    const int rows = int(m_clips->rows().size());
    for (int i = 0; i < rows; ++i) {
        if ((!leaderTrack || i != m_viewState->moveLeaderClip()) && isSelected(i)) {
            scheduleRebuild();
            return;
        }
    }
}

void TimelineTrackItem::onTrimFollowChanged()
{
    if (!m_viewState || !m_clips)
        return;
    const QSet<QString> &rippleIds = m_viewState->rippleShiftIds();
    // A track that held ripple followers has to redraw when the set empties, to put them back.
    const bool hadRipple = m_rippleShiftDrawn;
    m_rippleShiftDrawn = false;
    const bool follow = m_viewState->trimFollowActive();
    const QString &linkId = m_viewState->trimFollowLinkId();
    bool rebuild = hadRipple;
    for (const TimelineClipsModel::Row &row : m_clips->rows()) {
        if (rippleIds.contains(row.id)) {
            m_rippleShiftDrawn = true;
            rebuild = true;
            break;
        }
        if (follow && !row.linkId.isEmpty() && row.linkId == linkId
            && row.id != m_viewState->trimFollowClipId())
            rebuild = true;
    }
    if (rebuild)
        scheduleRebuild();
}

void TimelineTrackItem::onViewChanged()
{
    if (!m_viewState)
        return;
    setAcceptHoverEvents(!m_viewState->touchMode());
    const timelinelayout::Window window =
        timelinelayout::contentWindow(m_viewState->viewX(), m_viewState->viewW());
    // Scrolling inside the built chunk moves nothing: the nodes ride along with the Flickable.
    if (window == m_window && qFuzzyCompare(m_builtPxPerSecond, m_viewState->pxPerSecond()))
        return;
    scheduleRebuild();
}

void TimelineTrackItem::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemSceneChange) {
        // Textures belong to the window's scene graph; a new window needs new ones.
        m_frameCounter = 0;
        scheduleRebuild();
    }
    QQuickItem::itemChange(change, value);
}

void TimelineTrackItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        scheduleRebuild();
}

void TimelineTrackItem::releaseResources()
{
    // The root node owns the textures and is torn down with the scene graph.
    m_frameCounter = 0;
}

bool TimelineTrackItem::isSelected(int index) const
{
    return m_editor && m_editor->selectionContains(m_trackIndex, index);
}

double TimelineTrackItem::edgeMargin(double clipWidth) const
{
    if (!m_viewState)
        return 14.0;
    const TimelineViewStyle &s = m_viewState->styleValues();
    if (clipWidth < s.clipControlsMinWidth)
        return 0.0;
    return m_viewState->touchMode() ? std::min(s.edgeMarginTouch, clipWidth / 4.0)
                                    : s.edgeMarginDesktop;
}

double TimelineTrackItem::hotspotExtra() const
{
    if (!m_viewState)
        return 10.0;
    const TimelineViewStyle &s = m_viewState->styleValues();
    return m_viewState->touchMode() ? s.trimHotspotExtraTouch : s.trimHotspotExtraDesktop;
}

QRectF TimelineTrackItem::effectiveRect(int index, double *inPoint, double *outPoint) const
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    const TimelineViewStyle &s = m_viewState->styleValues();
    const double pps = m_viewState->pxPerSecond();

    double start = row.start;
    double duration = row.duration;
    double in = row.inPoint;
    double out = row.outPoint;
    if (const auto live = m_livePreviews.constFind(row.id); live != m_livePreviews.constEnd()) {
        start = live->start;
        duration = live->duration;
        in = live->inPoint;
        out = live->outPoint;
    } else if (m_viewState->trimFollowActive() && !row.linkId.isEmpty()
               && row.linkId == m_viewState->trimFollowLinkId()
               && row.id != m_viewState->trimFollowClipId()) {
        // The A/V partner of the clip being trimmed takes the same live timing.
        start = m_viewState->trimFollowStart();
        duration = m_viewState->trimFollowDuration();
        in = m_viewState->trimFollowIn();
        out = m_viewState->trimFollowOut();
    } else if (m_viewState->rippleShiftIds().contains(row.id)) {
        start += m_viewState->rippleShiftDelta();
    }
    if (inPoint)
        *inPoint = in;
    if (outPoint)
        *outPoint = out;

    double offsetX = 0.0;
    double offsetY = 0.0;
    const bool leader = m_viewState->moveLeaderTrack() == m_trackIndex
                        && m_viewState->moveLeaderClip() == index;
    if (m_viewState->moveFollowActive() && !leader && isSelected(index)) {
        offsetX = m_viewState->moveFollowDeltaX();
        if (m_trackIndex == m_viewState->moveLeaderTrack())
            offsetY = m_viewState->moveFollowDeltaY();
    }
    return timelinelayout::clipRect(start, duration, pps, height(), s.ringWidth, s.clipMinWidth,
                                     offsetX, offsetY);
}

void TimelineTrackItem::updateActiveSet()
{
    QSet<QString> ids;
    if (m_clips && m_editor) {
        const QList<TimelineClipsModel::Row> &rows = m_clips->rows();
        for (int i = 0; i < rows.size(); ++i) {
            if (isSelected(i))
                ids.insert(rows.at(i).id);
        }
    }
    if (!m_hoverId.isEmpty())
        ids.insert(m_hoverId);
    for (auto it = m_livePreviews.cbegin(); it != m_livePreviews.cend(); ++it)
        ids.insert(it.key());
    m_activeClips->setActiveIds(ids);
}

void TimelineTrackItem::updatePolish()
{
    const drift::perf::Scope perfScope("track.polish");
    const bool accessible = QAccessible::isActive();
    QStringList shownIds;
    if (accessible) {
        for (const ClipVisual &visual : std::as_const(m_visible))
            shownIds.append(visual.id);
    }
    build();
    if (accessible) {
        QStringList ids;
        for (const ClipVisual &visual : std::as_const(m_visible))
            ids.append(visual.id);
        if (ids != shownIds) {
            QAccessibleEvent event(this, QAccessible::ObjectReorder);
            QAccessible::updateAccessibility(&event);
        }
    }
    update();
}

void TimelineTrackItem::build()
{
    m_under.clear();
    m_over.clear();
    m_tiles.clear();
    m_labels.clear();
    m_visible.clear();
    if (!m_viewState || !m_clips || width() <= 0.0 || height() <= 0.0)
        return;

    m_window = timelinelayout::contentWindow(m_viewState->viewX(), m_viewState->viewW());
    m_builtPxPerSecond = m_viewState->pxPerSecond();
    m_originX = m_window.left;
    m_fontFamily = m_viewState->styleValues().fontFamily;

    const QList<TimelineClipsModel::Row> &rows = m_clips->rows();
    const bool touch = m_viewState->touchMode();
    if (m_waveCache.size() > rows.size()) {
        QSet<QString> ids;
        for (const TimelineClipsModel::Row &row : rows)
            ids.insert(row.id);
        // A looping clip keeps one entry per repeat, keyed "<id>#<repeat>".
        for (auto it = m_waveCache.begin(); it != m_waveCache.end();)
            it = ids.contains(it.key().section(QLatin1Char('#'), 0, 0)) ? std::next(it) : m_waveCache.erase(it);
    }
    // Gaps get chevrons and the run before the first clip a dot grid, never diagonal stripes:
    // those mean "disabled".
    if (m_trackType != QLatin1String("adjustment")) {
        QList<QRectF> spans;
        for (int i = 0; i < rows.size(); ++i) {
            if ((m_drag.moving && i == m_drag.clipIndex) || rows.at(i).kind == QLatin1String("adjustment"))
                continue;
            spans.append(effectiveRect(i));
        }
        std::sort(spans.begin(), spans.end(),
                  [](const QRectF &a, const QRectF &b) { return a.left() < b.left(); });
        const TimelineViewStyle &gapStyle = m_viewState->styleValues();
        if (!spans.isEmpty() && spans.first().left() >= 8.0) {
            const QRectF lead(0.0, spans.first().top(), spans.first().left(), spans.first().height());
            appendDotGrid(m_under, lead.adjusted(3.0, 3.0, -3.0, -3.0), gapStyle.gapOutline, m_originX,
                          m_window.left, m_window.right);
        }
        for (int i = 0; i + 1 < spans.size(); ++i) {
            const QRectF gap = QRectF(spans.at(i).right(), spans.at(i).top(),
                                      spans.at(i + 1).left() - spans.at(i).right(), spans.at(i).height())
                                   .adjusted(3.0, 3.0, -3.0, -3.0);
            if (gap.width() >= 8.0 && m_window.contains(gap.left(), gap.right()))
                appendChevrons(m_under, gap, 1.2, gapStyle.gapOutline, m_originX, m_window.left,
                               m_window.right);
        }
    }
    for (int i = 0; i < rows.size(); ++i) {
        if (m_drag.moving && i == m_drag.clipIndex)
            continue;
        const QRectF rect = effectiveRect(i);
        const bool selected = isSelected(i);
        const bool follower = m_viewState->moveFollowActive() && selected;
        if (!follower && !m_window.contains(rect.left(), rect.right()))
            continue;
        const bool lit = !touch && m_hoverBody && rows.at(i).id == m_hoverId;
        appendClip(i, rect, selected, lit, false);
    }
    // The dragged clip draws last, over its neighbours.
    if (m_drag.moving && m_drag.clipIndex >= 0 && m_drag.clipIndex < rows.size()) {
        QRectF drawn = m_drag.rect;
        if (!qIsNaN(m_drag.rowTop))
            drawn.moveTop(m_drag.rowTop);
        appendClip(m_drag.clipIndex, drawn, isSelected(m_drag.clipIndex), true, m_drag.touch);
    } else if (m_drag.armed && m_drag.clipIndex >= 0 && m_drag.clipIndex < rows.size())
        appendClip(m_drag.clipIndex, effectiveRect(m_drag.clipIndex), true, true, true);
}

void TimelineTrackItem::appendClip(int index, const QRectF &baseRect, bool selected, bool lit,
                                   bool lifted)
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    const TimelineViewStyle &s = m_viewState->styleValues();
    const double pps = m_viewState->pxPerSecond();
    const double ox = m_originX;

    QRectF rect = baseRect;
    if (lifted) {
        // The touch lift: the held clip grows a little, from its centre.
        const QPointF c = rect.center();
        rect = QRectF(c.x() - rect.width() * 0.515, c.y() - rect.height() * 0.515,
                      rect.width() * 1.03, rect.height() * 1.03);
    }

    // A layer pinned to a clip hangs off it: squared top, reaching up to the top of its lane so it
    // sits flush under the clip (or the pinned layer above). A free one keeps its own rounded block.
    const bool attached = row.kind == QLatin1String("adjustment") && !row.linkedClipId.isEmpty()
                          && !lifted && !(m_drag.moving && index == m_drag.clipIndex);
    const int clipCorners = attached ? BottomLeft | BottomRight : AllCorners;
    if (attached)
        rect.setTop(std::min(rect.top(), 0.0));

    double inPoint = row.inPoint;
    double outPoint = row.outPoint;
    effectiveRect(index, &inPoint, &outPoint);

    // A looping clip shows its range once per repeat. A live left-edge drag moves the clip's start
    // but not its repeats, so the phase is carried along by however far the edge has moved.
    struct Pass
    {
        double left = 0.0;
        double width = 0.0;
        double in = 0.0;
        double out = 0.0;
        int number = 0;
    };
    QList<Pass> passes;
    if (row.loop && row.loopPeriod > 0.0 && row.loopPeriod * pps >= 4.0 && outPoint > inPoint) {
        double liveStart = row.start;
        if (const auto live = m_livePreviews.constFind(row.id); live != m_livePreviews.constEnd())
            liveStart = live->start;
        else if (m_viewState->trimFollowActive() && !row.linkId.isEmpty()
                 && row.linkId == m_viewState->trimFollowLinkId())
            liveStart = m_viewState->trimFollowStart();
        const double period = row.loopPeriod;
        double phase = std::fmod(row.loopPhase + (liveStart - row.start), period);
        if (phase < 0.0)
            phase += period;
        const double length = rect.width() / pps;
        const double srcPerSec = (outPoint - inPoint) / period;
        const double viewLeft = (m_window.left - rect.left()) / pps;
        const double viewRight = (m_window.right - rect.left()) / pps;
        for (double k = std::max(0.0, std::floor((viewLeft + phase) / period));; k += 1.0) {
            const double passStart = k * period - phase;
            const double a = std::max(0.0, passStart);
            const double b = std::min(length, passStart + period);
            if (a >= b || a > viewRight)
                break;
            passes.append({rect.left() + a * pps, (b - a) * pps, inPoint + (a - passStart) * srcPerSec,
                           inPoint + (b - passStart) * srcPerSec, int(k)});
        }
    } else {
        passes.append({rect.left(), rect.width(), inPoint, outPoint, 0});
    }
    const bool looping = row.loop && passes.size() != 1;

    ClipVisual visual;
    visual.index = index;
    visual.id = row.id;
    visual.rect = rect;
    visual.selected = selected;

    // --- body --------------------------------------------------------------------------------
    const bool isAdjustment = row.kind == QLatin1String("adjustment");
    QColor base;
    if (isAdjustment) {
        base = row.adjustmentKind == QLatin1String("audioEffects") ? s.adjustmentAudio
               : row.adjustmentKind == QLatin1String("mask")       ? s.adjustmentMask
               : row.adjustmentKind == QLatin1String("transform")  ? s.adjustmentTransform
                                                                   : s.adjustmentVideo;
    } else {
        const QString type = row.kind == QLatin1String("composite") ? QStringLiteral("composite")
                             : m_trackType == QLatin1String("shape") ? QStringLiteral("graphic")
                                                                     : m_trackType;
        base = type == QLatin1String("text")        ? s.clipText
               : type == QLatin1String("subtitle")  ? s.clipSubtitle
               : type == QLatin1String("audio")     ? s.clipAudio
               : type == QLatin1String("graphic")   ? s.clipGraphic
               : type == QLatin1String("effect")    ? s.clipEffect
               : type == QLatin1String("adjustment") ? s.clipEffect
               : type == QLatin1String("composite") ? s.clipComposite
                                                    : s.clipVideo;
    }
    if (lit)
        base = base.lighter(115);
    appendRoundedRect(m_under, rect, s.radiusSm, base, ox, clipCorners);
    const double clipRadius = std::min(s.radiusSm, std::min(rect.width(), rect.height()) / 2.0);

    const bool bandTrack = m_trackType == QLatin1String("video")
                           || m_trackType == QLatin1String("audio")
                           || m_trackType == QLatin1String("shape");
    const double band = std::min(s.headerBandHeight, std::max(0.0, rect.height() * 0.5));
    const bool showWaveform = m_clipDisplay == 2;
    const bool showWaveformBar = m_trackType == QLatin1String("video") && m_clipDisplay == 1
                                 && row.hasEmbeddedAudio && rect.height() - band >= 30.0;
    const double barHeight = std::max(12.0, std::round((rect.height() - band) * 0.3));

    // --- keyframe markers: where to put them ---------------------------------------------------
    // One diamond per time this clip has a key at, so a glance says where the animation turns
    // without opening the Keyframes tab. Drawn in a strip along the bottom edge, which the chip
    // and label row below gives its height back for (contentRect) — except on a clip too short to
    // spare it, such as a nested adjustment lane at 11 px, where the diamonds go down the middle
    // instead: at that height the name is a sliver anyway, and where the key is in time is what
    // the marker is there for.
    const double keySize = row.keyTimes.isEmpty() || rect.height() < 9.0 || rect.width() < 9.0
                               ? 0.0
                               : std::clamp(std::floor(rect.height() * 0.38), 5.0, 8.0);
    // 14 px is what the chip and label row needs to stay legible; below that the strip would take
    // the text rather than share with it.
    const bool keyStripFits = keySize > 0.0 && rect.height() - (keySize + 2.0) >= 14.0;
    const double keyStrip = keyStripFits ? keySize + 2.0 : 0.0;
    const double keyCenterY = keyStripFits ? rect.bottom() - keyStrip / 2.0 : rect.center().y();
    const QRectF contentRect = rect.adjusted(0.0, 0.0, 0.0, -keyStrip);

    // --- filmstrip ---------------------------------------------------------------------------
    const bool filmstrip = !row.filmstripPath.isEmpty() && !showWaveform
                           && (m_trackType == QLatin1String("video")
                               || m_trackType == QLatin1String("shape")
                               || row.kind == QLatin1String("image"));
    if (filmstrip) {
        const QRectF body = rect.adjusted(0.0, bandTrack ? band : 0.0, 0.0,
                                          showWaveformBar ? -barHeight : 0.0);
        for (const Pass &p : std::as_const(passes)) {
            const QRectF passBody(p.left, body.top(), p.width, body.height());
            buildFilmstrip(index, passBody, rect, clipRadius, clipCorners, p.in, p.out);
        }
    }

    // --- waveform ----------------------------------------------------------------------------
    const bool waveform = m_trackType == QLatin1String("audio")
                          || (m_trackType == QLatin1String("video") && showWaveform)
                          || showWaveformBar;
    if (waveform) {
        const QRectF area(rect.left(), showWaveformBar ? rect.bottom() - barHeight : rect.top() + band,
                          rect.width(),
                          showWaveformBar ? barHeight : std::max(0.0, rect.height() - band));
        if (showWaveformBar)
            appendRoundedRect(m_over, area, clipRadius, s.waveformBarBackground, ox,
                              clipCorners & (BottomLeft | BottomRight));
        for (const Pass &p : std::as_const(passes)) {
            const QRectF passArea(p.left, area.top(), p.width, area.height());
            buildWaveform(index, passArea, p.left, p.width, p.in, p.out, showWaveformBar,
                          looping ? row.id + QLatin1Char('#') + QString::number(p.number) : row.id,
                          rect.left(), rect.width(), rect, clipRadius, clipCorners);
        }
        if (!showWaveformBar && m_editor && !row.path.isEmpty()
            && (m_trackType == QLatin1String("audio") || row.hasEmbeddedAudio))
            buildVolumeLine(index, area, rect, clipRadius, clipCorners);
    }

    // A hairline where each repeat starts over.
    if (looping) {
        for (int i = 1; i < passes.size(); ++i)
            appendRect(m_over, QRectF(std::round(passes.at(i).left), rect.top(), 1.0, rect.height()),
                       s.loopMarker, ox);
    }

    // --- header band and labels --------------------------------------------------------------
    const QFont tinyFont = labelFont(m_fontFamily, s.fontSizeTiny, false);
    const QFontMetricsF tinyMetrics(tinyFont);
    if (bandTrack && band > 0.0) {
        const bool proxy = m_assets && m_editor && m_editor->playback()
                           && m_editor->playback()->useProxies() && row.kind == QLatin1String("video")
                           && m_assets->hasProxyForPath(row.path);
        const QRectF bandRect(rect.left(), rect.top(), rect.width(), band);
        appendRoundedRect(m_over, bandRect, clipRadius, proxy ? s.proxyBand : s.scrim, ox,
                          clipCorners & (TopLeft | TopRight));

        QString assetId;
        if (m_assets && !row.path.isEmpty())
            assetId = m_assets->assetIdForPath(row.path);
        const bool missing = !assetId.isEmpty() && m_assets->isMissing(assetId);
        bool editFriendly = false;
        bool vfr = false;
        if (m_assets && row.kind == QLatin1String("video")) {
            editFriendly = !assetId.isEmpty() && m_assets->isEditFriendly(assetId);
            vfr = !assetId.isEmpty() && !editFriendly && !missing
                  && m_assets->isVariableFrameRate(assetId);
        }

        const double rowLeft = rect.left() + 6.0;
        const double centerY = rect.top() + band / 2.0;
        const double spacing = 4.0;
        const double volumeWidth = tinyMetrics.horizontalAdvance(row.volumeLabel);
        const bool showVolume = volumeWidth > 0.0 && rect.width() - 12.0 > volumeWidth * 3.0;
        const double volumeReserve = showVolume ? volumeWidth + spacing : 0.0;
        const double rowWidth = std::max(0.0, rect.width() - 12.0 - volumeReserve);

        const QFont pillFont = labelFont(m_fontFamily, s.fontSizeTiny, true);
        const QFontMetricsF pillMetrics(pillFont);
        const auto pillSize = [&](const QString &text) {
            return QSizeF(pillMetrics.horizontalAdvance(text) + s.spacingMd,
                          std::min(pillMetrics.height() + 2.0, band - 2.0));
        };
        const QSizeF proxySize = pillSize(s.proxyLabel);
        const QSizeF editSize = pillSize(s.editFriendlyLabel);
        const bool showProxyPill = proxy && rowWidth > proxySize.width() * 2.5;
        const bool showEditPill =
            editFriendly
            && rowWidth > editSize.width() * 2.5 + (showProxyPill ? proxySize.width() : 0.0);
        const double pillsWidth = (showProxyPill ? proxySize.width() + spacing : 0.0)
                                  + (showEditPill ? editSize.width() + spacing : 0.0);

        double x = rowLeft;
        const auto drawBadge = [&](const QColor &fill, const QString &tip) {
            const double size = std::min(s.iconSizeSm, band - 2.0);
            if (x + size > rect.right() - 6.0)
                return;
            const QRectF badge(x, centerY - size / 2.0, size, size);
            appendRoundedRect(m_over, badge, size / 2.0, fill, ox);
            const QFont bangFont = labelFont(m_fontFamily, size * 0.75, true);
            const QFontMetricsF bangMetrics(bangFont);
            m_labels.append({QStringLiteral("!"),
                             QPointF(badge.center().x() - bangMetrics.horizontalAdvance(QLatin1Char('!')) / 2.0 - ox,
                                     badge.center().y() - bangMetrics.height() / 2.0),
                             size * 0.75, s.onMedia, true});
            visual.toolTips.append({badge, tip});
            x += size + spacing;
        };
        if (vfr)
            drawBadge(s.warning, s.vfrTooltip);
        if (missing)
            drawBadge(s.missing, s.missingTooltip);
        if (row.packageMissing)
            drawBadge(s.missing, tr("3D scene package not found. The clip renders nothing until it is installed again."));
        if (row.codeWithheld)
            drawBadge(s.warning, tr("Waiting for permission to run this 3D scene’s code. Select the clip to allow it."));

        const double nameRoom = std::max(0.0, rowLeft + rowWidth - x - pillsWidth);
        const QString name = tinyMetrics.elidedText(row.name, Qt::ElideRight, nameRoom);
        if (!name.isEmpty()) {
            m_labels.append({name, QPointF(x - ox, centerY - tinyMetrics.height() / 2.0),
                             s.fontSizeTiny, s.onMedia, false});
            x += tinyMetrics.horizontalAdvance(name) + spacing;
        } else {
            x += spacing;
        }

        const auto appendPill = [&](const QString &text, const QSizeF &size, const QColor &fill,
                                    const QColor &fg, const QString &tip) {
            const QRectF pill(x, centerY - size.height() / 2.0, size.width(), size.height());
            appendRoundedRect(m_over, pill, s.radiusXs, fill, ox);
            m_labels.append({text,
                             QPointF(pill.center().x() - pillMetrics.horizontalAdvance(text) / 2.0 - ox,
                                     pill.center().y() - pillMetrics.height() / 2.0),
                             s.fontSizeTiny, fg, true});
            visual.toolTips.append({pill, tip});
            x += size.width() + spacing;
        };
        if (showProxyPill)
            appendPill(s.proxyLabel, proxySize, s.proxyPill, s.proxyPillForeground, s.proxyTooltip);
        if (showEditPill)
            appendPill(s.editFriendlyLabel, editSize, s.editFriendlyPill,
                       s.editFriendlyPillForeground, s.editFriendlyTooltip);
        if (showVolume) {
            m_labels.append({row.volumeLabel,
                             QPointF(rect.right() - 6.0 - volumeWidth - ox,
                                     centerY - tinyMetrics.height() / 2.0),
                             s.fontSizeTiny, s.onMedia, false});
        }
    }

    // An adjustment is its stack: one chip per effect it carries, as many as fit, and a "+N" for
    // the rest. Falls through to a plain label when it carries none or the lane is too short.
    const QList<EffectBadge> &stack = row.adjustmentKind == QLatin1String("audioEffects") ? row.audioEffects
                                                                                          : row.effects;
    const QFont chipFont = labelFont(m_fontFamily, s.fontSizeTiny, true);
    const QFontMetricsF chipMetrics(chipFont);
    const double chipH = std::min(contentRect.height() - 4.0, chipMetrics.height());
    bool drewChips = false;
    if (isAdjustment && row.adjustmentKind != QLatin1String("transform") && !stack.isEmpty()
        && chipH >= chipMetrics.height() * 0.75) {
        const double gap = 3.0;
        const double right = rect.right() - 4.0;
        const double chipTop = contentRect.center().y() - chipH / 2.0;
        const auto labelOf = [](const EffectBadge &fx) {
            const QString label = fx.label;
            return label.isEmpty() ? tr("Effect") : label;
        };
        const auto moreLabel = [](qsizetype count) { return QStringLiteral("+%1").arg(count); };
        double x = rect.left() + 4.0;
        int shown = 0;
        for (; shown < stack.size(); ++shown) {
            const qsizetype rest = stack.size() - shown - 1;
            const double reserve =
                rest > 0 ? chipMetrics.horizontalAdvance(moreLabel(rest)) + s.spacingMd + gap : 0.0;
            const double w = chipMetrics.horizontalAdvance(labelOf(stack.at(shown))) + s.spacingMd;
            if (x + w + reserve > right)
                break;
            x += w + gap;
        }
        if (shown > 0) {
            drewChips = true;
            x = rect.left() + 4.0;
            QStringList hidden;
            for (int i = 0; i < stack.size(); ++i) {
                const EffectBadge &fx = stack.at(i);
                const QString label = labelOf(fx);
                const bool enabled = fx.enabled;
                const QString tip = enabled ? label : tr("%1 (off)").arg(label);
                if (i >= shown) {
                    hidden.append(tip);
                    continue;
                }
                const QRectF chip(x, chipTop, chipMetrics.horizontalAdvance(label) + s.spacingMd, chipH);
                QColor fg = s.onMedia;
                if (enabled) {
                    appendRoundedRect(m_over, chip, s.radiusXs, s.scrim, ox);
                } else {
                    fg.setAlphaF(s.disabledChipForegroundOpacity);
                    appendStripes(m_over, chip, s.radiusXs, AllCorners, s.disabledStripe, ox, m_window.left,
                                  m_window.right);
                }
                m_labels.append({label,
                                 QPointF(chip.left() + s.spacingMd / 2.0 - ox,
                                         chip.center().y() - chipMetrics.height() / 2.0),
                                 s.fontSizeTiny, fg, true});
                visual.toolTips.append({chip, tip});
                x += chip.width() + gap;
            }
            if (!hidden.isEmpty()) {
                const QString more = moreLabel(hidden.size());
                const QRectF pill(x, chipTop, chipMetrics.horizontalAdvance(more) + s.spacingMd, chipH);
                m_labels.append({more,
                                 QPointF(pill.left() + s.spacingMd / 2.0 - ox,
                                         pill.center().y() - chipMetrics.height() / 2.0),
                                 s.fontSizeTiny, s.onMedia, true});
                visual.toolTips.append({pill, hidden.join(QLatin1Char('\n'))});
            }
        }
    }

    if (isAdjustment && !drewChips) {
        // Names its kind while it is still empty.
        QString text = row.effectsLabel;
        if (text.isEmpty())
            text = row.name;
        if (text.isEmpty()) {
            text = row.adjustmentKind == QLatin1String("audioEffects") ? tr("Audio adjustment")
                   : row.adjustmentKind == QLatin1String("mask")       ? tr("Mask")
                   : row.adjustmentKind == QLatin1String("transform")  ? tr("Transform")
                   : row.adjustmentKind == QLatin1String("light")      ? tr("Light")
                   : row.adjustmentKind == QLatin1String("environment") ? tr("Environment")
                                                                       : tr("Adjustment");
        }
        if (row.adjustmentKind == QLatin1String("transform") && !s.spanToolTip.isEmpty())
            visual.toolTips.append({rect, s.spanToolTip});
        const QString elided = tinyMetrics.elidedText(text, Qt::ElideRight,
                                                      std::max(0.0, rect.width() - 12.0));
        if (!elided.isEmpty())
            m_labels.append({elided,
                             QPointF(rect.left() + 6.0 - ox,
                                     contentRect.center().y() - tinyMetrics.height() / 2.0),
                             s.fontSizeTiny, s.onMedia, false});
    }

    if (m_trackType == QLatin1String("text") || m_trackType == QLatin1String("subtitle")) {
        const QString text = m_trackType == QLatin1String("subtitle")
                                 ? (row.name.isEmpty() ? tr("Subtitles") : row.name)
                                 : (row.textContent.isEmpty() ? row.name : row.textContent);
        const QFont xsFont = labelFont(m_fontFamily, s.fontSizeXs, false);
        const QFontMetricsF xsMetrics(xsFont);
        const double margin = std::min(s.spacingLg, rect.width() / 4.0);
        const QString elided = xsMetrics.elidedText(QString(text).replace(QLatin1Char('\n'), QLatin1Char(' ')),
                                                    Qt::ElideRight,
                                                    std::max(0.0, rect.width() - 2.0 * margin));
        if (!elided.isEmpty())
            m_labels.append({elided,
                             QPointF(rect.left() + margin - ox,
                                     contentRect.center().y() - xsMetrics.height() / 2.0),
                             s.fontSizeXs, s.onMedia, false});
    }

    // --- fades -------------------------------------------------------------------------------
    const auto gain = [&row](double t, bool out) {
        return out ? drift::shapedProgress(t, row.fadeOutCurveTyped, row.fadeOutShapeTyped)
                   : drift::shapedProgress(t, row.fadeInCurveTyped, row.fadeInShapeTyped);
    };
    const QColor &fadeFill = s.fadeFill;
    const QColor &fadeStroke = s.fadeStroke;
    const auto appendFade = [&](double left, double w, bool out) {
        if (w <= 0.5 || rect.height() <= 0.5)
            return;
        const int steps = std::clamp(int(std::ceil(w / 2.0)), 8, 64);
        // How far the rounded clip shape is inset from the top/bottom edge at x.
        const auto inset = [&](double x) {
            const double d = std::min(x - rect.left(), rect.right() - x);
            if (clipRadius < 0.5 || d >= clipRadius)
                return 0.0;
            const double dx = clipRadius - std::max(0.0, d);
            return clipRadius - std::sqrt(std::max(0.0, clipRadius * clipRadius - dx * dx));
        };
        QVector<QPointF> curve;
        curve.reserve(steps + 1);
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / steps;
            const double g = gain(out ? 1.0 - t : t, out);
            const double x = left + t * w;
            const double y = rect.top() + rect.height() * (1.0 - g);
            curve.append({x, std::clamp(y, rect.top() + inset(x), rect.bottom() - inset(x))});
        }
        for (int i = 0; i < steps; ++i) {
            const QPointF a = curve[i];
            const QPointF b = curve[i + 1];
            appendQuad(m_over, vertex(a.x() - ox, rect.top() + inset(a.x()), fadeFill),
                       vertex(b.x() - ox, rect.top() + inset(b.x()), fadeFill), vertex(b.x() - ox, b.y(), fadeFill),
                       vertex(a.x() - ox, a.y(), fadeFill));
        }
        appendStroke(m_over, curve, s.fadeStrokeWidth, fadeStroke, ox);
    };
    const double fadeInW = std::clamp(row.fadeIn * pps, 0.0, rect.width());
    const double fadeOutW = std::clamp(row.fadeOut * pps, 0.0, rect.width());
    appendFade(rect.left(), fadeInW, false);
    appendFade(rect.right() - fadeOutW, fadeOutW, true);

    if (keySize > 0.0)
        appendKeyframeMarkers(index, rect, keyCenterY, keySize, &visual);

    // A clip that is off — disabled itself, or on a hidden or muted track — stays visible but
    // reads as inert.
    if (!row.enabled || m_trackDimmed) {
        appendRoundedRect(m_over, rect, s.radiusSm, s.disabledScrim, ox, clipCorners);
        appendStripes(m_over, rect, s.radiusSm, clipCorners, s.disabledStripe, ox, m_window.left,
                      m_window.right);
    }

    // A clip a script made is locked: a dashed edge and a corner tab say so before an edit is refused.
    if (!row.generatedBy.isEmpty()) {
        appendDashedOutline(m_over, rect, s.rippleOutlineWidth, s.clipEffect, ox, m_window.left, m_window.right);
        const double side = std::min(10.0, rect.height() * 0.4);
        if (rect.width() > side * 3.0)
            appendRoundedRect(m_over, QRectF(rect.right() - side - 3.0, rect.top() + 3.0, side, side), s.radiusXs,
                              s.clipEffect, ox);
    }

    // Give adjacent clips a visible edge even when neither is selected.
    QColor clipEdge = s.scrim;
    clipEdge.setAlphaF(s.clipEdgeOpacity);
    appendOutline(m_over, rect, s.radiusSm, s.clipEdgeWidth, clipEdge, ox, clipCorners);

    // --- effect drop and selection -----------------------------------------------------------
    const bool dropTarget = m_viewState->effectDropTrack() == m_trackIndex
                            && m_viewState->effectDropClip() == index;
    if (dropTarget) {
        QColor tint = s.clipEffect;
        tint.setAlphaF(s.effectDropTintOpacity);
        appendRoundedRect(m_over, rect, s.radiusSm, tint, ox, clipCorners);
        appendOutline(m_over, rect, s.radiusSm, s.borderWidthFocus, s.clipEffect, ox, clipCorners);
    } else if (selected) {
        appendOutline(m_over, rect, s.radiusSm, s.ringWidth, s.primary, ox, clipCorners);
    }

    // A ripple trim in progress: this clip is about to be pushed along, and is already drawn at
    // where it will land.
    if (!attached && m_viewState->rippleShiftIds().contains(row.id)) {
        QColor tint = s.primary;
        tint.setAlphaF(s.rippleTintOpacity);
        appendRoundedRect(m_over, rect, s.radiusSm, tint, ox, clipCorners);
        QColor dash = s.primary;
        dash.setAlphaF(s.rippleOutlineOpacity);
        appendDashedOutline(m_over, rect, s.rippleOutlineWidth, dash, ox, m_window.left, m_window.right);
    }

    m_visible.append(visual);
}

void TimelineTrackItem::appendKeyframeMarkers(int index, const QRectF &rect, double centerY,
                                             double keySize, ClipVisual *visual)
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    const TimelineViewStyle &s = m_viewState->styleValues();
    const double pps = m_viewState->pxPerSecond();
    const double ox = m_originX;
    const double half = keySize / 2.0;
    // Pulled inside the clip so an edge key is a whole diamond on its own clip rather than half a
    // one over its neighbour. Costs a few px of position at the very ends, which is where a key
    // is least ambiguous anyway.
    const double lo = rect.left() + half;
    const double hi = rect.right() - half;
    // Keys closer together than a marker would smear into a bar, so a run of them draws as the
    // first one. The marker says "a key is here", not how many.
    double lastX = -std::numeric_limits<double>::max();
    for (const double seconds : row.keyTimes) {
        const double x = std::clamp(rect.left() + seconds * pps, lo, hi);
        if (x - lastX < keySize * 0.75)
            continue;
        lastX = x;
        if (x + half < m_window.left || x - half > m_window.right)
            continue;
        appendDiamond(m_over, QPointF(x, centerY), half, s.keyframeMarker, s.keyframeMarkerRim, ox);
        // A hit area a pointer can actually land on, which a 5 px diamond is not.
        const QRectF hit(x - half - 3.0, centerY - half - 3.0, keySize + 6.0, keySize + 6.0);
        visual->keys.append({hit, row.start + seconds});
        if (!s.keyframeToolTip.isEmpty())
            visual->toolTips.append({hit, s.keyframeToolTip});
    }
}

double TimelineTrackItem::keyframeAt(int index, const QPointF &point) const
{
    for (const ClipVisual &visual : std::as_const(m_visible)) {
        if (visual.index != index)
            continue;
        for (const auto &key : visual.keys) {
            if (key.first.contains(point))
                return key.second;
        }
    }
    return -1.0;
}

void TimelineTrackItem::buildWaveform(int index, const QRectF &area, double clipX,
                                      double clipWidth, double inPoint, double outPoint, bool bar,
                                      const QString &cacheId, double fullX, double fullWidth,
                                      const QRectF &clipRect, double clipRadius, int clipCorners)
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    if (!m_editor || row.path.isEmpty() || area.height() <= 0.0)
        return;
    const TimelineViewStyle &s = m_viewState->styleValues();
    const double ox = m_originX;

    const timelinelayout::Span span =
        timelinelayout::waveformSpan(clipX, clipWidth, m_window, kWaveformWindowMax);
    const double srcPerPx = clipWidth > 0.0 && outPoint > inPoint ? (outPoint - inPoint) / clipWidth : 0.0;
    if (span.width < 1.0 || srcPerPx <= 0.0)
        return;

    int channels = 0;
    if (m_showChannelWaveforms && !bar)
        channels = m_editor->waveformChannelCount(row.path, row.audioStreamIndex);
    const int laneCount = channels >= 2 && area.height() / channels >= 8.0 ? channels : 1;

    const int buckets = int(std::ceil(span.width));
    const double start = inPoint + span.left * srcPerPx;
    const double dur = span.width * srcPerPx;
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6")
                            .arg(row.path)
                            .arg(start, 0, 'g', 12)
                            .arg(dur, 0, 'g', 12)
                            .arg(buckets)
                            .arg(row.audioStreamIndex)
                            .arg(laneCount);
    WaveCacheEntry &cached = m_waveCache[cacheId];
    if (cached.key != key) {
        cached = WaveCacheEntry{};
        cached.key = key;
        if (laneCount > 1) {
            for (int c = 0; c < laneCount; ++c)
                cached.lanes.append(m_editor->waveformDisplayPeaks(row.path, start, dur, buckets,
                                                                  row.audioStreamIndex, c));
            cached.names = m_editor->waveformChannelNames(row.path, row.audioStreamIndex);
        } else {
            cached.peaks = m_editor->waveformDisplayPeaks(row.path, start, dur, buckets,
                                                          row.audioStreamIndex);
        }
        // Nothing decoded yet: do not remember the empty answer, rangeReady brings us back.
        const bool empty = laneCount > 1 ? std::any_of(cached.lanes.cbegin(), cached.lanes.cend(),
                                                       [](const QVector<float> &l) { return l.isEmpty(); })
                                         : cached.peaks.isEmpty();
        if (empty)
            cached.key.clear();
    }

    const double left = area.left() + span.left;
    const int w = std::max(1, int(std::floor(span.width)));
    const QColor color = s.waveform;
    const auto columnPeak = [w](const QVector<float> &values, int x) {
        const int n = values.size();
        int i0 = int(qint64(x) * n / w);
        int i1 = int(qint64(x + 1) * n / w);
        if (i1 <= i0)
            i1 = std::min(n, i0 + 1);
        float peak = 0.0f;
        for (int i = i0; i < i1; ++i)
            peak = std::max(peak, values[i]);
        return double(peak);
    };

    // Volume keys are over the whole clip; this area may be just one repeat of it.
    const auto volumeAt = [&row, clipX, fullX, fullWidth, &span](int x) {
        if (row.volumeTyped.isEmpty())
            return 1.0;
        const double seconds = (clipX - fullX + span.left + x + 0.5) / fullWidth * row.duration;
        return std::clamp(row.volumeTyped.evaluateAt(drift::secondsToUs(seconds)), 0.0, 2.0);
    };

    // Keeps a column inside the clip's rounded corners; a wider extent would paint past the body.
    const auto fitColumn = [&](int x, double *top, double *bottom) {
        const double xa = left + x + 0.5;
        const double dl = xa - clipRect.left();
        const double dr = clipRect.right() - xa;
        const bool leftSide = dl < dr;
        const double d = std::max(0.0, std::min(dl, dr));
        if (clipRadius < 0.5 || d >= clipRadius)
            return;
        const double dx = clipRadius - d;
        const double inset = clipRadius - std::sqrt(std::max(0.0, clipRadius * clipRadius - dx * dx));
        if (clipCorners & (leftSide ? TopLeft : TopRight))
            *top = std::max(*top, clipRect.top() + inset);
        if (clipCorners & (leftSide ? BottomLeft : BottomRight))
            *bottom = std::min(*bottom, clipRect.bottom() - inset);
    };

    // Separate bars rather than a solid fill: with a column per pixel, neighbouring peaks merge
    // into one block and pauses between words disappear. The grid is anchored to source time, so
    // bars stay with their audio while scrolling or trimming instead of shimmering.
    constexpr int kBarWidth = 2;
    constexpr int kBarPitch = 3;
    const qint64 gridOrigin = qint64(std::floor(inPoint / srcPerPx + span.left));
    const int firstBar = -int(((gridOrigin % kBarPitch) + kBarPitch) % kBarPitch);
    const auto drawBars = [&](const QVector<float> &values, double mid, double scale, double cap,
                              bool hairline) {
        for (int b = firstBar; b < w; b += kBarPitch) {
            const int c0 = std::max(0, b);
            const int c1 = std::min(w, b + kBarWidth);
            if (c1 <= c0)
                continue;
            double level = 0.0;
            for (int x = c0; x < c1; ++x)
                level = std::max(level, columnPeak(values, x));
            const int centre = (c0 + c1 - 1) / 2;
            double amp = std::min(level * scale * volumeAt(centre), cap);
            if (hairline)
                amp = std::max(0.5, amp);
            else if (amp <= 0.5)
                continue;
            const double x0 = left + c0 - ox;
            const double x1 = left + c1 - ox;
            double y0 = mid - amp;
            double y1 = mid + amp;
            fitColumn(centre, &y0, &y1);
            if (y1 <= y0)
                continue;
            appendQuad(m_over, vertex(x0, y0, color), vertex(x1, y0, color), vertex(x1, y1, color),
                       vertex(x0, y1, color));
        }
    };

    if (laneCount > 1 && cached.lanes.size() == laneCount) {
        const double laneH = area.height() / laneCount;
        for (int c = 0; c < laneCount; ++c) {
            const QVector<float> &values = cached.lanes.at(c);
            if (values.isEmpty())
                continue;
            const double mid = area.top() + c * laneH + laneH / 2.0;
            const double half = (laneH / 2.0) * 0.85;
            drawBars(values, mid, half, laneH / 2.0, true);
        }
        QColor divider = s.panelBorder;
        divider.setAlphaF(divider.alphaF() * s.waveformDividerOpacity);
        for (int d = 1; d < laneCount; ++d)
            appendRect(m_over, QRectF(left, area.top() + std::round(d * laneH), w, 1.0), divider, ox);
        if (laneH >= 14.0) {
            const QFontMetricsF metrics(labelFont(m_fontFamily, s.fontSizeTiny, false));
            for (int c = 0; c < laneCount; ++c) {
                const QString name = c < cached.names.size() && !cached.names.at(c).isEmpty()
                                         ? cached.names.at(c)
                                         : QString::number(c + 1);
                m_labels.append({name,
                                 QPointF(area.left() + 3.0 - ox,
                                         area.top() + c * laneH + (laneH - metrics.height()) / 2.0),
                                 s.fontSizeTiny, s.mutedForeground, false});
            }
        }
        return;
    }

    if (cached.peaks.isEmpty())
        return;
    const double halfHeight = area.height() / 2.0;
    drawBars(cached.peaks, area.top() + halfHeight, halfHeight * 0.9, halfHeight, false);
}

void TimelineTrackItem::buildVolumeLine(int index, const QRectF &area, const QRectF &clipRect,
                                        double clipRadius, int clipCorners)
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    if (area.height() <= 0.0)
        return;
    const double ox = m_originX;
    const QColor color = m_viewState->styleValues().volumeLine;
    const double half = kVolumeLineWidth / 2.0;

    const timelinelayout::Span span =
        timelinelayout::waveformSpan(clipRect.left(), clipRect.width(), m_window, kWaveformWindowMax);
    const int w = int(std::floor(span.width));
    if (w < 1)
        return;
    const double left = clipRect.left() + span.left;

    const auto yAt = [&](int x) {
        const double gain = volumeGainAt(row, span.left + x, clipRect.width());
        return area.bottom() - timelinelayout::volumeLineFraction(gain) * area.height();
    };
    // Keeps the line inside the clip's rounded corners, like the waveform columns.
    const auto fit = [&](double xa, double *top, double *bottom) {
        const double dl = xa - clipRect.left();
        const double dr = clipRect.right() - xa;
        const bool leftSide = dl < dr;
        const double d = std::max(0.0, std::min(dl, dr));
        if (clipRadius < 0.5 || d >= clipRadius)
            return;
        const double dx = clipRadius - d;
        const double inset = clipRadius - std::sqrt(std::max(0.0, clipRadius * clipRadius - dx * dx));
        if (clipCorners & (leftSide ? TopLeft : TopRight))
            *top = std::max(*top, clipRect.top() + inset);
        if (clipCorners & (leftSide ? BottomLeft : BottomRight))
            *bottom = std::min(*bottom, clipRect.bottom() - inset);
    };
    const auto nearCorner = [&](int x) {
        const double xa = left + x;
        return std::min(xa - clipRect.left(), clipRect.right() - xa) < clipRadius + 1.0;
    };
    const auto addSegment = [&](int xa, double ya, int xb, double yb) {
        double topA = ya - half;
        double botA = ya + half;
        double topB = yb - half;
        double botB = yb + half;
        fit(left + xa, &topA, &botA);
        fit(left + xb, &topB, &botB);
        if (botA <= topA || botB <= topB)
            return;
        appendQuad(m_over, vertex(left + xa - ox, topA, color), vertex(left + xb - ox, topB, color),
                   vertex(left + xb - ox, botB, color), vertex(left + xa - ox, botA, color));
    };

    // A flat stretch is one quad; only a changing level, or the rounded ends, cost one per column.
    double y0 = yAt(0);
    int runStart = 0;
    for (int x = 0; x < w; ++x) {
        const double y1 = yAt(x + 1);
        if (std::abs(y1 - y0) < 0.01 && !nearCorner(x) && !nearCorner(x + 1))
            continue;
        if (x > runStart)
            addSegment(runStart, y0, x, y0);
        addSegment(x, y0, x + 1, y1);
        y0 = y1;
        runStart = x + 1;
    }
    if (w > runStart)
        addSegment(runStart, y0, w, y0);
}

void TimelineTrackItem::buildFilmstrip(int index, const QRectF &body, const QRectF &clipRect,
                                       double clipRadius, int clipCorners,
                                       double inPoint, double outPoint)
{
    const TimelineClipsModel::Row &row = m_clips->rows().at(index);
    if (body.width() <= 0.0 || body.height() <= 0.0)
        return;

    const bool singleFrame = row.kind == QLatin1String("image") || row.kind == QLatin1String("vector")
                             || row.kind == QLatin1String("model3d")
                             || row.kind == QLatin1String("pdf") || row.kind == QLatin1String("procedural");
    const int frameCount = singleFrame ? 1 : kFilmstripFrameCount;
    const QString sourcePath = row.kind == QLatin1String("video") ? row.path : QString();
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const int decodeHeight = int(std::ceil(68.0 * dpr));

    const timelinelayout::TileGrid grid =
        timelinelayout::tileGrid(body.left(), body.width(), inPoint, outPoint, row.sourceDuration,
                                 m_window, kFilmstripTileWidth);
    if (grid.lastTile < grid.firstTile)
        return;

    const QImage strip = ClipThumbnailStore::instance().image(row.filmstripPath, decodeHeight);
    const bool tilesEnabled = !sourcePath.isEmpty() && grid.sourceMapped && grid.pxPerSourceSec > 0.0;
    const int level = tilesEnabled ? timelinelayout::tileLevel(grid) : 0;
    const double interval = std::pow(2.0, level);

    for (int t = grid.firstTile; t <= grid.lastTile; ++t) {
        const QRectF target(body.left() + grid.stripOriginX + t * grid.tileWidth, body.top(),
                            grid.tileWidth, body.height());

        // The tile's own frame, decoded on demand, replaces the coarse strip frame once it lands.
        if (tilesEnabled && m_editor) {
            const double srcSec = timelinelayout::tileSourceSeconds(grid, t);
            if (srcSec >= 0.0 && srcSec < row.sourceDuration) {
                const QString file = m_editor->filmstripTilePath(
                    sourcePath, level, qint64(std::floor(srcSec / interval)), row.rotationCorrection);
                if (!file.isEmpty()) {
                    const QImage image = ClipThumbnailStore::instance().image(file, decodeHeight);
                    if (!image.isNull()) {
                        QRectF tgt = target;
                        QRectF src = aspectCrop(QRectF(QPointF(0, 0), image.size()), tgt.size());
                        if (clipTile(tgt, src, body))
                            appendTile(file, image, tgt, src, clipRect, clipRadius, clipCorners);
                        continue;
                    }
                }
            }
        }

        if (strip.isNull() || strip.width() < frameCount)
            continue;
        const int frame = timelinelayout::frameForTile(grid, t, row.sourceDuration, frameCount);
        const double frameW = double(strip.width()) / frameCount;
        QRectF src = aspectCrop(QRectF(frame * frameW, 0, frameW, strip.height()), target.size());
        QRectF tgt = target;
        if (clipTile(tgt, src, body))
            appendTile(row.filmstripPath, strip, tgt, src, clipRect, clipRadius, clipCorners);
    }
}

void TimelineTrackItem::appendTile(const QString &key, const QImage &image, const QRectF &target,
                                   const QRectF &source, const QRectF &clipRect, double clipRadius,
                                   int clipCorners)
{
    Tile tile{key, image, target.translated(-m_originX, 0), source, {}};
    const bool atEnd = target.left() <= clipRect.left() + clipRadius
                       || target.right() >= clipRect.right() - clipRadius;
    if (atEnd && clipRadius >= 0.5) {
        tile.clip = roundedPolygon(clipRect.translated(-m_originX, 0), clipRadius, clipCorners);
    }
    m_tiles.append(tile);
}

QSGNode *TimelineTrackItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    const drift::perf::Scope perfScope("track.paint");
    auto *root = static_cast<TrackRootNode *>(oldNode);
    if (!root)
        root = new TrackRootNode;
    ++m_frameCounter;

    QMatrix4x4 matrix;
    matrix.translate(float(m_originX), 0.0f);
    root->setMatrix(matrix);

    TrackRootNode::fill(root->under, m_under);
    TrackRootNode::fill(root->over, m_over);

    // Tiles: recycle image nodes, share one texture per decoded file.
    QQuickWindow *win = window();
    while (root->images.size() > m_tiles.size()) {
        QSGImageNode *node = root->images.takeLast();
        node->parent()->removeChildNode(node);
        delete node;
    }
    int clipsUsed = 0;
    for (int i = 0; i < m_tiles.size(); ++i) {
        const Tile &tile = m_tiles.at(i);
        QSGTexture *texture = root->textures.value(tile.key);
        if (!texture) {
            texture = win->createTextureFromImage(tile.image, QQuickWindow::TextureCanUseAtlas);
            if (!texture)
                continue;
            texture->setFiltering(QSGTexture::Linear);
            root->textures.insert(tile.key, texture);
            // Approximate the backing upload size using the source image. A count
            // alone keeps an excessive amount of texture memory for tall filmstrips.
            const qsizetype bytes = tile.image.sizeInBytes();
            root->textureBytes.insert(tile.key, bytes);
            root->cachedTextureBytes += bytes;
        }
        if (!texture)
            continue;
        root->textureStamps.insert(tile.key, m_frameCounter);
        QSGImageNode *node = nullptr;
        if (i < root->images.size()) {
            node = root->images.at(i);
        } else {
            node = win->createImageNode();
            node->setOwnsTexture(false);
            node->setFiltering(QSGTexture::Linear);
            root->tiles->appendChildNode(node);
            root->images.append(node);
        }
        node->setTexture(texture);
        node->setRect(tile.target);
        node->setSourceRect(tile.source);

        QSGNode *wanted = root->tiles;
        if (!tile.clip.isEmpty()) {
            QSGClipNode *clip = nullptr;
            if (clipsUsed < root->clips.size()) {
                clip = root->clips.at(clipsUsed);
            } else {
                clip = new QSGClipNode;
                clip->setIsRectangular(false);
                clip->setFlag(QSGNode::OwnsGeometry);
                clip->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 0));
                clip->geometry()->setDrawingMode(QSGGeometry::DrawTriangleFan);
                root->tiles->appendChildNode(clip);
                root->clips.append(clip);
            }
            ++clipsUsed;
            QSGGeometry *g = clip->geometry();
            g->allocate(tile.clip.size());
            QSGGeometry::Point2D *v = g->vertexDataAsPoint2D();
            for (int k = 0; k < tile.clip.size(); ++k)
                v[k].set(float(tile.clip[k].x()), float(tile.clip[k].y()));
            clip->setClipRect(tile.clip.isEmpty() ? QRectF() : QPolygonF(tile.clip).boundingRect());
            clip->markDirty(QSGNode::DirtyGeometry);
            wanted = clip;
        }
        if (node->parent() != wanted) {
            node->parent()->removeChildNode(node);
            wanted->appendChildNode(node);
        }
    }
    while (root->clips.size() > clipsUsed) {
        QSGClipNode *clip = root->clips.takeLast();
        while (QSGNode *child = clip->firstChild()) {
            clip->removeChildNode(child);
            root->tiles->appendChildNode(child);
        }
        root->tiles->removeChildNode(clip);
        delete clip;
    }
    if (root->textures.size() > kMaxCachedTextures
        || root->cachedTextureBytes > kMaxCachedTextureBytes) {
        for (auto it = root->textures.begin(); it != root->textures.end();) {
            if (root->textureStamps.value(it.key()) != m_frameCounter) {
                root->textureStamps.remove(it.key());
                root->cachedTextureBytes -= root->textureBytes.take(it.key());
                delete it.value();
                it = root->textures.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Labels: laid out once per look and moved by their transform, so only new text pays for
    // shaping.
    QHash<QString, QList<QSGTransformNode *>> pool;
    pool.swap(root->labels);
    for (const Label &label : std::as_const(m_labels)) {
        const QString key = labelKey(label);
        QSGTransformNode *placed = nullptr;
        if (auto it = pool.find(key); it != pool.end() && !it->isEmpty())
            placed = it->takeLast();
        if (!placed) {
            auto *node = win->createTextNode();
            node->setColor(label.color);
            node->setRenderType(QSGTextNode::QtRendering);
            QTextLayout layout(label.text, labelFont(m_fontFamily, label.pixelSize, label.bold));
            layout.beginLayout();
            QTextLine line = layout.createLine();
            if (line.isValid()) {
                line.setLineWidth(1e6);
                line.setPosition(QPointF(0, 0));
            }
            layout.endLayout();
            node->addTextLayout(QPointF(0, 0), &layout);
            placed = new QSGTransformNode;
            placed->appendChildNode(node);
            root->texts->appendChildNode(placed);
        }
        if (!placed)
            continue;
        QMatrix4x4 at;
        at.translate(float(label.origin.x()), float(label.origin.y()));
        if (placed->matrix() != at)
            placed->setMatrix(at);
        root->labels[key].append(placed);
    }
    for (const QList<QSGTransformNode *> &stale : std::as_const(pool)) {
        for (QSGTransformNode *node : stale) {
            root->texts->removeChildNode(node);
            delete node;
        }
    }

    return root;
}

// --- input ---------------------------------------------------------------------------------------

int TimelineTrackItem::clipAt(const QPointF &point, Zone *zone) const
{
    if (!m_clips)
        return -1;
    const QList<TimelineClipsModel::Row> &rows = m_clips->rows();
    for (auto it = m_visible.crbegin(); it != m_visible.crend(); ++it) {
        // m_visible is rebuilt at the next polish, but the model can change before that and an
        // input event can arrive in between: a cached index may then be past the end, or name
        // another clip. Such an entry is not hit until the rebuild catches up.
        if (it->index < 0 || it->index >= rows.size() || rows.at(it->index).id != it->id)
            continue;
        const Zone z = timelinelayout::hitZone(it->rect, point, edgeMargin(it->rect.width()),
                                               hotspotExtra());
        if (z == Zone::None)
            continue;
        if (zone)
            *zone = z;
        return it->index;
    }
    if (zone)
        *zone = Zone::None;
    return -1;
}

bool TimelineTrackItem::contains(const QPointF &point) const
{
    // Only where a clip is. Empty track space belongs to the row underneath (drops, the marquee,
    // deselecting), so it must not be claimed here.
    return m_drag.pressed || clipAt(point) >= 0;
}

void TimelineTrackItem::callHaptic(const char *method)
{
    if (m_haptics)
        QMetaObject::invokeMethod(m_haptics, method);
}

void TimelineTrackItem::mousePressEvent(QMouseEvent *event)
{
    Zone zone = Zone::None;
    const int index = clipAt(event->position(), &zone);
    // The device behind this press, not the timeline's mode: a finger on the desktop timeline
    // pans, lifts and taps like it does on Android.
    const QPointingDevice *device = event->pointingDevice();
    const bool touch = (m_viewState && m_viewState->touchMode())
                       || (device && device->type() == QInputDevice::DeviceType::TouchScreen)
                       || event->source() != Qt::MouseEventNotSynthesized;
    if (m_lastPressTouch != touch) {
        m_lastPressTouch = touch;
        emit lastPressTouchChanged();
    }
    // A right-click on a keyframe marker belongs to the key, not to the clip. Tested before the
    // zone guard below, because the first key of a curve usually sits at the clip's very start —
    // inside the edge band that the guard treats as the trim handles' own.
    if (event->button() == Qt::RightButton && index >= 0 && m_editor && m_viewState) {
        const double keySeconds = keyframeAt(index, event->position());
        if (keySeconds >= 0.0) {
            forceActiveFocus(Qt::MouseFocusReason);
            if (!isSelected(index))
                m_editor->selectClip(m_trackIndex, index);
            updateActiveSet();
            emit keyframeMenuRequested(index, keySeconds);
            event->accept();
            return;
        }
    }

    // On touch an unselected clip has no trim handles, so its edge band is just more of the clip:
    // treating it as dead left a finger-wide strip at each end of every clip that did nothing.
    const bool touchEdgeOfUnselected = touch && index >= 0
                                       && zone != Zone::None && !isSelected(index);
    const bool slipToolPress = m_slipTool && !touch && event->button() == Qt::LeftButton;
    if (index < 0 || (zone != Zone::Body && !touchEdgeOfUnselected && !slipToolPress) || !m_editor
        || !m_viewState) {
        event->ignore();
        return;
    }

    forceActiveFocus(Qt::MouseFocusReason);
    const bool wasSelected = isSelected(index);
    callHaptic("reset");

    m_drag = DragState{};
    m_drag.pressed = true;
    m_drag.clipIndex = index;
    m_drag.clipId = m_clips->rows().at(index).id;
    m_drag.pressRect = effectiveRect(index);
    m_drag.rect = m_drag.pressRect;
    m_drag.pressItemPos = event->position();
    m_drag.pressSceneY = event->scenePosition().y();
    m_drag.lastScenePos = event->scenePosition();
    m_drag.pointer = event->position();
    m_drag.wasSelected = wasSelected;
    m_drag.rightButton = event->button() == Qt::RightButton;
    m_drag.touch = touch;

    if (m_drag.rightButton) {
        if (!wasSelected)
            m_editor->selectClip(m_trackIndex, index);
        updateActiveSet();
        m_drag.pressed = false;
        emit contextMenuRequested(index);
        event->accept();
        return;
    }

    // The slip tool works on any clip; Alt+drag slips a clip that is already selected.
    const bool altSlip = !touch && event->button() == Qt::LeftButton && wasSelected
                         && (event->modifiers() & Qt::AltModifier);
    if (slipToolPress || altSlip) {
        // Like the select tool, leave the selection alone in multi-select mode.
        if (!wasSelected && !m_viewState->multiSelectActive())
            m_editor->selectClip(m_trackIndex, index);
        m_drag.slipping = true;
        setKeepMouseGrab(true);
        emit slipStarted(index);
        event->accept();
        return;
    }

    // On a pointer the clip owns the press outright; on touch the Flickable may still take it
    // for a pan until a press-and-hold picks the clip up. 400 ms is Android's own long-press.
    setKeepMouseGrab(!touch);
    m_longPress.start(touch ? 400 : 800);

    // Touch selects on release instead: a pan that happens to start on a clip is someone
    // scrolling, and selecting on touch-down made every such pan select whatever it began on.
    if (!touch && !m_viewState->multiSelectActive()) {
        if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))
            m_editor->addToSelection(m_trackIndex, index);
        else if (!wasSelected)
            m_editor->selectClip(m_trackIndex, index);
        if (!wasSelected)
            callHaptic("select");
    }
    event->accept();
}

void TimelineTrackItem::beginMove()
{
    const TimelineViewStyle &s = m_viewState->styleValues();
    const double pps = m_viewState->pxPerSecond();
    const TimelineClipsModel::Row &row = m_clips->rows().at(m_drag.clipIndex);

    m_drag.moving = true;
    m_drag.didDrag = true;
    m_drag.minX = s.ringWidth;
    if (isSelected(m_drag.clipIndex) && m_editor->selectionCount() > 1) {
        const double earliest = m_editor->selectionEarliestStartSeconds();
        m_drag.minX = std::max(0.0, row.start - earliest) * pps + s.ringWidth;
    }
    const double total = m_viewState->totalTracksHeight();
    m_drag.minY = -std::max(height(), total);
    m_drag.maxY = std::max(height() * 2.0, total);
    m_longPress.stop();
    setKeepMouseGrab(true);
    emit moveStarted(m_drag.clipIndex);
    emit draggingChanged();
}

void TimelineTrackItem::applyDrag(const QPointF &scenePos)
{
    m_drag.lastScenePos = scenePos;
    const QPointF pos = mapFromScene(scenePos);
    m_drag.pointer = pos;
    emit dragPointerChanged();
    if (!m_drag.moving)
        return;

    const TimelineViewStyle &s = m_viewState->styleValues();
    const QPointF delta = pos - m_drag.pressItemPos;
    // Measure deliberate motion in scene coordinates so scrolling the view cannot unlock the row.
    if (!m_drag.yUnlocked && !m_drag.touch
        && std::abs(scenePos.y() - m_drag.pressSceneY)
               >= std::max(kVerticalUnlockMinPx, height() * kVerticalUnlockRowFraction))
        m_drag.yUnlocked = true;
    const double dy = m_drag.touch || m_drag.yUnlocked ? delta.y() : 0.0;
    m_drag.rect.moveLeft(std::max(m_drag.minX, m_drag.pressRect.left() + delta.x()));
    m_drag.rect.moveTop(std::clamp(m_drag.pressRect.top() + dy, m_drag.minY, m_drag.maxY));

    const double originX = m_clips->rows().at(m_drag.clipIndex).start * m_viewState->pxPerSecond()
                           + s.ringWidth;
    emit moveUpdated(m_drag.clipIndex, m_drag.rect, m_drag.rect.left() - originX,
                     m_drag.rect.top() - s.ringWidth);
    scheduleRebuild();
}

void TimelineTrackItem::refreshDrag()
{
    if (m_drag.moving)
        applyDrag(m_drag.lastScenePos);
}

void TimelineTrackItem::setDragRowTop(double top)
{
    if (!m_drag.moving || (qIsNaN(top) && qIsNaN(m_drag.rowTop)) || top == m_drag.rowTop)
        return;
    m_drag.rowTop = top;
    scheduleRebuild();
}

void TimelineTrackItem::mouseMoveEvent(QMouseEvent *event)
{
    const drift::perf::Scope perfScope("drag.move");
    if (!m_drag.pressed || !m_clips || m_drag.clipIndex >= m_clips->rows().size()) {
        event->ignore();
        return;
    }
    if (m_drag.menuOpened) {
        event->accept();
        return;
    }
    if (m_drag.slipping) {
        const qreal dx = mapFromScene(event->scenePosition()).x() - m_drag.pressItemPos.x();
        if (!m_drag.didDrag && std::abs(dx) <= 2.0) {
            event->accept();
            return;
        }
        m_drag.didDrag = true;
        emit slipUpdated(m_drag.clipIndex, dx);
        event->accept();
        return;
    }
    const QPointF delta = mapFromScene(event->scenePosition()) - m_drag.pressItemPos;
    if (!m_drag.moving) {
        const bool pastThreshold = std::abs(delta.x()) > 2.0 || std::abs(delta.y()) > 2.0;
        if (m_drag.touch) {
            if (!m_drag.armed) {
                // Not picked up yet: this is someone panning. Let it go, and do not let the
                // long-press fire under a moving finger.
                if (delta.manhattanLength() > QGuiApplication::styleHints()->startDragDistance())
                    m_longPress.stop();
                event->ignore();
                return;
            }
            // Picked up. A finger never holds perfectly still, so the clip only starts to move
            // once it has clearly been dragged; letting go before that puts it back.
            const QPointF sinceLift = mapFromScene(event->scenePosition()) - m_drag.liftItemPos;
            if (sinceLift.manhattanLength() < QGuiApplication::styleHints()->startDragDistance()) {
                m_drag.lastScenePos = event->scenePosition();
                event->accept();
                return;
            }
        } else if (!pastThreshold || m_viewState->multiSelectActive()) {
            m_drag.lastScenePos = event->scenePosition();
            event->accept();
            return;
        }
        beginMove();
    }
    applyDrag(event->scenePosition());
    event->accept();
}

void TimelineTrackItem::finishPress(bool canceled)
{
    const DragState drag = m_drag;
    m_drag = DragState{};
    if (drag.slipping) {
        setKeepMouseGrab(false);
        if (canceled)
            emit slipCanceled(drag.clipIndex);
        scheduleRebuild();
        return;
    }
    m_longPress.stop();
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
    if (drag.moving || drag.armed)
        emit draggingChanged();

    if (drag.moving) {
        if (canceled) {
            emit moveCanceled();
            callHaptic("reset");
        } else {
            emit moveFinished(drag.clipIndex, drag.rect);
            callHaptic("drop");
        }
        scheduleRebuild();
        return;
    }
    scheduleRebuild();
    if (canceled || !m_editor || drag.menuOpened)
        return;

    // Picked up and put down where it was. Long-press only ever lifts; the clip's actions live
    // in the toolbar, so there is no menu to open here.
    if (drag.armed) {
        updateActiveSet();
        return;
    }

    if (m_viewState && m_viewState->multiSelectActive()) {
        emit toggleSelectionRequested(drag.clipIndex);
        callHaptic("select");
        return;
    }
    if (QGuiApplication::keyboardModifiers() & (Qt::ShiftModifier | Qt::ControlModifier))
        return; // the press already added it
    if (!drag.touch && !drag.wasSelected)
        return; // the press already selected it
    if (drag.touch) {
        if (drag.wasSelected) {
            // A tap on a clip that is already selected opens its menu on the desktop timeline.
            // On the touch-only timeline it keeps the selection as it is, so a multi-selection
            // is not lost to a stray tap on one of its members.
            if (m_viewState && !m_viewState->touchMode()) {
                updateActiveSet();
                emit contextMenuRequested(drag.clipIndex);
            }
            return;
        }
        callHaptic("select");
    }
    m_editor->selectClip(m_trackIndex, drag.clipIndex);
}

void TimelineTrackItem::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_drag.pressed) {
        event->ignore();
        return;
    }
    if (m_drag.slipping) {
        const qreal dx = mapFromScene(event->scenePosition()).x() - m_drag.pressItemPos.x();
        const DragState drag = m_drag;
        m_drag = DragState{};
        setKeepMouseGrab(false);
        emit slipFinished(drag.clipIndex, dx, drag.didDrag);
        scheduleRebuild();
        event->accept();
        return;
    }
    if (m_drag.moving)
        applyDrag(event->scenePosition());
    finishPress(false);
    event->accept();
}

void TimelineTrackItem::mouseUngrabEvent()
{
    if (m_drag.pressed)
        finishPress(true);
}

void TimelineTrackItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    Zone zone = Zone::None;
    const int index = clipAt(event->position(), &zone);
    if (index < 0 || zone != Zone::Body || event->button() != Qt::LeftButton || !m_editor) {
        event->ignore();
        return;
    }
    if (m_clips->rows().at(index).kind == QLatin1String("composite"))
        m_editor->openCompositeClip(m_trackIndex, index);
    else if (m_clips->rows().at(index).adjustmentKind == QLatin1String("mask")) {
        const QString sequenceId = m_editor->masking()->maskSequenceId(m_trackIndex, index);
        if (!sequenceId.isEmpty())
            m_editor->openSequence(sequenceId);
    }
    event->accept();
}

void TimelineTrackItem::setToolTip(const QString &text, const QRectF &rect)
{
    if (m_hoverToolTip == text && m_hoverToolTipRect == rect)
        return;
    m_hoverToolTip = text;
    m_hoverToolTipRect = rect;
    emit hoverToolTipChanged();
}

void TimelineTrackItem::setHovered(const QString &clipId, bool body, const QPointF &point)
{
    const bool changed = clipId != m_hoverId || body != m_hoverBody;
    m_hoverId = clipId;
    m_hoverBody = body;

    QString tip;
    QRectF tipRect;
    for (const ClipVisual &visual : std::as_const(m_visible)) {
        if (visual.id != clipId)
            continue;
        for (const auto &entry : visual.toolTips) {
            if (entry.first.contains(point) && !entry.second.isEmpty()) {
                tip = entry.second;
                tipRect = entry.first;
            }
        }
    }
    setToolTip(tip, tipRect);

    bool narrow = false;
    for (const ClipVisual &visual : std::as_const(m_visible)) {
        if (visual.id == clipId)
            narrow = m_viewState && visual.rect.width() < m_viewState->styleValues().clipControlsMinWidth;
    }
    const qreal dpr = window() ? window()->devicePixelRatio() : 1.0;
    if ((m_slipTool && !clipId.isEmpty()) || m_drag.slipping)
        setCursor(timelineCursor(TimelineCursorKind::Slip, 0, dpr));
    else if (body && !m_drag.pressed && !narrow)
        setCursor(timelineCursor(TimelineCursorKind::Move, 0, dpr));
    else if (m_drag.moving)
        setCursor(timelineCursor(TimelineCursorKind::MoveActive, 0, dpr));
    else
        unsetCursor();

    if (changed) {
        updateActiveSet();
        scheduleRebuild();
    }
}

void TimelineTrackItem::hoverEnterEvent(QHoverEvent *event)
{
    hoverMoveEvent(event);
}

void TimelineTrackItem::hoverMoveEvent(QHoverEvent *event)
{
    Zone zone = Zone::None;
    const int index = clipAt(event->position(), &zone);
    setHovered(index >= 0 ? m_clips->rows().at(index).id : QString(), zone == Zone::Body,
               event->position());
    event->ignore();
}

void TimelineTrackItem::hoverLeaveEvent(QHoverEvent *event)
{
    event->ignore();
    // A leave also arrives when the pointer moves onto the overlay's trim strip, which sits above
    // this item. Dropping the hover then would remove that very overlay out from under the
    // pointer, so ask where the pointer really is before letting go.
    QTimer::singleShot(0, this, [this] {
        const QPointF point = mapFromGlobal(QCursor::pos());
        Zone zone = Zone::None;
        const int index = clipAt(point, &zone);
        if (index >= 0 && m_clips && m_clips->rows().at(index).id == m_hoverId)
            setHovered(m_hoverId, false, point);
        else
            setHovered(QString(), false, QPointF());
    });
}

void TimelineTrackItem::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && m_editor
        && m_editor->selectionCount() > 0) {
        m_editor->deleteSelectedClip();
        event->accept();
        return;
    }
    event->ignore();
}

// --- accessibility -------------------------------------------------------------------------------

// One drawn clip. It has no QObject of its own, so it is addressed by clip id and reads the index
// fresh from the model, the same way the gestures do.
class TimelineClipAccessible : public QAccessibleInterface, public QAccessibleActionInterface
{
public:
    TimelineClipAccessible(TimelineTrackItem *item, const QString &clipId)
        : m_item(item)
        , m_clipId(clipId)
    {
    }

    const QString &clipId() const { return m_clipId; }

    bool isValid() const override { return rowIndex() >= 0; }
    QObject *object() const override { return nullptr; }
    QWindow *window() const override { return m_item ? m_item->window() : nullptr; }
    QAccessibleInterface *parent() const override
    {
        return m_item ? QAccessible::queryAccessibleInterface(m_item.data()) : nullptr;
    }
    QAccessibleInterface *child(int) const override { return nullptr; }
    int childCount() const override { return 0; }
    int indexOfChild(const QAccessibleInterface *) const override { return -1; }
    QAccessibleInterface *childAt(int, int) const override { return nullptr; }

    QString text(QAccessible::Text t) const override
    {
        const int index = rowIndex();
        if (t != QAccessible::Name || index < 0)
            return {};
        return TimelineTrackItem::tr("%1, track %2")
            .arg(m_item->m_clips->rows().at(index).name)
            .arg(m_item->m_trackIndex + 1);
    }
    void setText(QAccessible::Text, const QString &) override {}

    QRect rect() const override
    {
        if (!m_item)
            return {};
        for (const TimelineTrackItem::ClipVisual &visual : std::as_const(m_item->m_visible)) {
            if (visual.id == m_clipId)
                return QRectF(m_item->mapToGlobal(visual.rect.topLeft()), visual.rect.size())
                    .toAlignedRect();
        }
        return {};
    }
    QAccessible::Role role() const override { return QAccessible::Button; }
    QAccessible::State state() const override
    {
        QAccessible::State s;
        s.selectable = true;
        const int index = rowIndex();
        s.selected = index >= 0 && m_item->isSelected(index);
        return s;
    }

    void *interface_cast(QAccessible::InterfaceType type) override
    {
        return type == QAccessible::ActionInterface ? static_cast<QAccessibleActionInterface *>(this)
                                                     : nullptr;
    }

    QStringList actionNames() const override { return {pressAction()}; }
    void doAction(const QString &actionName) override
    {
        const int index = rowIndex();
        if (actionName == pressAction() && index >= 0 && m_item->m_editor)
            m_item->m_editor->selectClip(m_item->m_trackIndex, index);
    }
    QStringList keyBindingsForAction(const QString &) const override { return {}; }

private:
    int rowIndex() const
    {
        if (!m_item || !m_item->m_clips)
            return -1;
        const QList<TimelineClipsModel::Row> &rows = m_item->m_clips->rows();
        for (int i = 0; i < rows.size(); ++i) {
            if (rows.at(i).id == m_clipId)
                return i;
        }
        return -1;
    }

    QPointer<TimelineTrackItem> m_item;
    QString m_clipId;
};

// The track item, with the clips it currently draws as children. The Qt Quick factory would only
// see an item with no child items.
class TimelineTrackAccessible : public QAccessibleObject
{
public:
    explicit TimelineTrackAccessible(TimelineTrackItem *item)
        : QAccessibleObject(item)
    {
    }

    ~TimelineTrackAccessible() override
    {
        for (QAccessible::Id id : std::as_const(m_children))
            QAccessible::deleteAccessibleInterface(id);
    }

    QWindow *window() const override { return item()->window(); }

    QAccessibleInterface *parent() const override
    {
        // The nearest ancestor Qt Quick exposes; the factory answers null for the rest.
        for (QQuickItem *p = item()->parentItem(); p; p = p->parentItem()) {
            if (QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(p))
                return iface;
        }
        return item()->window() ? QAccessible::queryAccessibleInterface(item()->window()) : nullptr;
    }

    int childCount() const override { return int(item()->m_visible.size()); }

    QAccessibleInterface *child(int index) const override
    {
        if (index < 0 || index >= item()->m_visible.size())
            return nullptr;
        const QString &clipId = item()->m_visible.at(index).id;
        QAccessible::Id id = m_children.value(clipId);
        if (!id) {
            id = QAccessible::registerAccessibleInterface( // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): QAccessible owns registered interfaces
                new TimelineClipAccessible(item(), clipId));
            m_children.insert(clipId, id);
        }
        return QAccessible::accessibleInterface(id);
    }

    int indexOfChild(const QAccessibleInterface *child) const override
    {
        const auto *clip = dynamic_cast<const TimelineClipAccessible *>(child);
        if (!clip)
            return -1;
        const QList<TimelineTrackItem::ClipVisual> &visible = item()->m_visible;
        for (int i = 0; i < visible.size(); ++i) {
            if (visible.at(i).id == clip->clipId())
                return i;
        }
        return -1;
    }

    QAccessibleInterface *childAt(int x, int y) const override
    {
        for (int i = childCount() - 1; i >= 0; --i) {
            QAccessibleInterface *iface = child(i);
            if (iface && iface->rect().contains(x, y))
                return iface;
        }
        return nullptr;
    }

    QRect rect() const override
    {
        const QRectF local = item()->boundingRect();
        return QRectF(item()->mapToGlobal(local.topLeft()), local.size()).toAlignedRect();
    }

    QString text(QAccessible::Text) const override { return {}; }
    QAccessible::Role role() const override { return QAccessible::Grouping; }

    QAccessible::State state() const override
    {
        QAccessible::State s;
        s.invisible = !item()->isVisible();
        return s;
    }

private:
    TimelineTrackItem *item() const { return static_cast<TimelineTrackItem *>(object()); }

    mutable QHash<QString, QAccessible::Id> m_children;
};

void TimelineTrackItem::installAccessibility()
{
    QAccessible::installFactory([](const QString &className, QObject *object)
                                    -> QAccessibleInterface * {
        if (className == QLatin1String("TimelineTrackItem"))
            return new TimelineTrackAccessible(static_cast<TimelineTrackItem *>(object));
        return nullptr;
    });
}

#include "moc_TimelineTrackItem.cpp"
