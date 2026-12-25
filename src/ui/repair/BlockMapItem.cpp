#include "ui/repair/BlockMapItem.h"

#include "engine/repair/RepairTypes.h"

#include <QHoverEvent>
#include <QMouseEvent>
#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

using drift::repair::SpanFlag::PastEof;
using drift::repair::SpanFlag::Partial;
using drift::repair::SpanHealth;
using drift::repair::SpanKind;

// The colour slots one paint fills: a slot per span kind, then the overlays.
constexpr int kKindSlots = int(SpanKind::Unmapped) + 1;
enum OverlaySlot { Concealed = kKindSlots, Error, PartialMark, PastEofMark, Hover, Selection, SlotCount };

// The most cells blockMapFor packs.
constexpr int kMaxCells = 65536;

QColor slotColor(const ThemeGroupMediaRepair *c, int slot)
{
    switch (slot) {
    case int(SpanKind::Box): return c->kindBox();
    case int(SpanKind::VideoKey): return c->kindKeyframe();
    case int(SpanKind::VideoP): return c->kindPFrame();
    case int(SpanKind::VideoB): return c->kindBFrame();
    case int(SpanKind::Audio): return c->kindAudio();
    case int(SpanKind::OtherMedia): return c->kindOtherMedia();
    case int(SpanKind::CarvedKey): return c->kindRecoveredKeyframe();
    case int(SpanKind::CarvedFrame): return c->kindRecoveredFrame();
    case int(SpanKind::Gap): return c->kindGap();
    case int(SpanKind::Truncated): return c->kindTruncated();
    case int(SpanKind::Unmapped): return c->kindUnmapped();
    case Concealed: return c->healthConcealed();
    case Error: return c->healthError();
    case PartialMark: return c->flagPartial();
    case PastEofMark: return c->flagPastEof();
    case Hover: return c->hover();
    case Selection: return c->selection();
    default: return {};
    }
}

void addRect(QList<QSGGeometry::Point2D> &v, qreal x0, qreal y0, qreal x1, qreal y1)
{
    const float l = float(x0), t = float(y0), r = float(x1), b = float(y1);
    v.append({{l, t}, {r, t}, {r, b}, {l, t}, {r, b}, {l, b}});
}

void addTriangle(QList<QSGGeometry::Point2D> &v, QPointF a, QPointF b, QPointF c)
{
    v.append({{float(a.x()), float(a.y())}, {float(b.x()), float(b.y())}, {float(c.x()), float(c.y())}});
}

void addOutline(QList<QSGGeometry::Point2D> &v, const QRectF &r, qreal w)
{
    addRect(v, r.left() - w, r.top() - w, r.right() + w, r.top());
    addRect(v, r.left() - w, r.bottom(), r.right() + w, r.bottom() + w);
    addRect(v, r.left() - w, r.top(), r.left(), r.bottom());
    addRect(v, r.right(), r.top(), r.right() + w, r.bottom());
}

QSGGeometryNode *colorNode(const QList<QSGGeometry::Point2D> &verts, const QColor &color)
{
    auto *node = new QSGGeometryNode;
    auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), int(verts.size()));
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    std::copy(verts.cbegin(), verts.cend(), geometry->vertexDataAsPoint2D());
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    auto *material = new QSGFlatColorMaterial;
    material->setColor(color);
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

void clearChildren(QSGNode *node)
{
    while (QSGNode *child = node->firstChild()) {
        node->removeChildNode(child);
        delete child;
    }
}

} // namespace

BlockMapItem::BlockMapItem(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
}

QObject *BlockMapItem::controller() const
{
    return m_controller;
}

void BlockMapItem::setController(QObject *controller)
{
    auto *repair = qobject_cast<MediaRepairController *>(controller);
    if (repair == m_controller)
        return;
    if (m_controller)
        disconnect(m_controller, nullptr, this, nullptr);
    m_controller = repair;
    if (m_controller) {
        // reportChanged also fires for progress ticks; refresh() skips those by report identity.
        connect(m_controller, &MediaRepairController::reportChanged, this, [this] { refresh(); });
        connect(m_controller, &MediaRepairController::currentChanged, this, [this] { refresh(); });
    }
    emit controllerChanged();
    refresh(true);
}

void BlockMapItem::setRecovered(bool recovered)
{
    if (recovered == m_recovered)
        return;
    m_recovered = recovered;
    emit recoveredChanged();
    refresh(true);
}

void BlockMapItem::setCellSize(qreal size)
{
    size = std::max<qreal>(1, size);
    if (size == m_cellSize)
        return;
    m_cellSize = size;
    emit cellSizeChanged();
    refresh(true);
}

void BlockMapItem::setCellGap(qreal gap)
{
    gap = std::max<qreal>(0, gap);
    if (gap == m_cellGap)
        return;
    m_cellGap = gap;
    emit cellSizeChanged();
    refresh(true);
}

void BlockMapItem::setColors(ThemeGroupMediaRepair *colors)
{
    if (colors == m_colors)
        return;
    if (m_colors)
        disconnect(m_colors, nullptr, this, nullptr);
    m_colors = colors;
    if (m_colors) {
        connect(m_colors, &ThemeGroupMediaRepair::changed, this, [this] {
            m_cellsDirty = true;
            update();
        });
    }
    emit colorsChanged();
    m_cellsDirty = true;
    update();
}

double BlockMapItem::bytesPerCell() const
{
    return m_cells.isEmpty() ? 0.0 : m_fileSize / double(m_cells.size());
}

void BlockMapItem::setSelectionOffset(double offset)
{
    if (offset == m_selectionOffset)
        return;
    m_selectionOffset = offset;
    emit selectionChanged();
    update();
}

void BlockMapItem::setSelectionSize(double size)
{
    if (size == m_selectionSize)
        return;
    m_selectionSize = size;
    emit selectionChanged();
    update();
}

double BlockMapItem::offsetOfCell(int cell) const
{
    if (cell < 0 || cell >= m_cells.size() || m_fileSize <= 0)
        return -1;
    const double count = double(m_cells.size());
    return std::floor(m_fileSize * (cell + 0.5) / count);
}

QRectF BlockMapItem::cellRect(int cell) const
{
    if (cell < 0 || cell >= m_cells.size() || m_columns <= 0)
        return {};
    const qreal pitch = m_cellSize + m_cellGap;
    return {(cell % m_columns) * pitch, (cell / m_columns) * pitch, m_cellSize, m_cellSize};
}

int BlockMapItem::cellAt(QPointF pos) const
{
    if (m_columns <= 0 || pos.x() < 0 || pos.y() < 0)
        return -1;
    const qreal pitch = m_cellSize + m_cellGap;
    const int col = int(pos.x() / pitch);
    const int row = int(pos.y() / pitch);
    if (col >= m_columns)
        return -1;
    const int cell = row * m_columns + col;
    return cell < m_cells.size() ? cell : -1;
}

void BlockMapItem::setHovered(int cell)
{
    if (cell == m_hovered)
        return;
    m_hovered = cell;
    emit hoverChanged();
    update();
}

void BlockMapItem::refresh(bool force)
{
    const qreal pitch = m_cellSize + m_cellGap;
    const int columns = std::max(0, int((width() + m_cellGap) / pitch));
    const int rows = std::max(0, int((height() + m_cellGap) / pitch));
    const int count = std::min(kMaxCells, columns * rows);
    std::shared_ptr<const drift::repair::FileReport> report;
    if (m_controller)
        report = m_controller->fileReport(m_controller->currentFileId());

    if (!force && report == m_report && columns == m_columns && rows == m_rows)
        return;
    m_report = report;
    m_columns = columns;
    m_rows = rows;
    m_fileSize = report ? double(report->fileSize) : 0.0;
    m_cells = (m_controller && report && count > 0)
                  ? m_controller->blockMapFor(m_controller->currentFileId(), count, m_recovered)
                  : QList<int>{};
    std::array<bool, kKindSlots> seen{};
    for (const int packed : std::as_const(m_cells))
        seen[size_t(std::clamp(packed & 0xff, 0, kKindSlots - 1))] = true;
    m_presentKinds.clear();
    for (int k = 0; k < kKindSlots; ++k) {
        if (seen[size_t(k)])
            m_presentKinds.append(k);
    }
    m_cellsDirty = true;
    if (m_hovered >= m_cells.size())
        m_hovered = -1;
    emit cellsChanged();
    emit hoverChanged();
    update();
}

void BlockMapItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        refresh();
}

void BlockMapItem::hoverMoveEvent(QHoverEvent *event)
{
    setHovered(cellAt(event->position()));
}

void BlockMapItem::hoverLeaveEvent(QHoverEvent *)
{
    setHovered(-1);
}

void BlockMapItem::mousePressEvent(QMouseEvent *event)
{
    const int cell = cellAt(event->position());
    if (cell < 0) {
        event->ignore();
        return;
    }
    setHovered(cell);
    emit cellActivated(offsetOfCell(cell));
    event->accept();
}

// Two layers under the root: the cells, rebuilt only when the cells or colours change, and the
// hover and selection outlines, rebuilt on every update (a handful of rects).
QSGNode *BlockMapItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    QSGNode *root = old;
    if (!root) {
        root = new QSGNode;
        root->appendChildNode(new QSGNode);
        root->appendChildNode(new QSGNode);
        m_cellsDirty = true;
    }
    QSGNode *cellLayer = root->firstChild();
    QSGNode *outlineLayer = cellLayer->nextSibling();
    clearChildren(outlineLayer);
    if (!m_colors || m_cells.isEmpty() || m_columns <= 0) {
        clearChildren(cellLayer);
        return root;
    }

    const qreal s = m_cellSize;
    if (m_cellsDirty) {
        m_cellsDirty = false;
        clearChildren(cellLayer);
        std::array<QList<QSGGeometry::Point2D>, SlotCount> verts;
        // A health bar along the cell's bottom; corner marks only where cells are big enough to read.
        const qreal bar = std::max<qreal>(1, std::round(s * 0.35));
        const qreal mark = s >= 6 ? std::round(s * 0.5) : 0;
        for (int i = 0; i < m_cells.size(); ++i) {
            const int packed = m_cells[i];
            const int kind = std::clamp(packed & 0xff, 0, kKindSlots - 1);
            const int health = (packed >> 8) & 0xff;
            const int flags = (packed >> 16) & 0xff;
            const QRectF r = cellRect(i);
            addRect(verts[size_t(kind)], r.left(), r.top(), r.right(), r.bottom());
            if (health == int(SpanHealth::Error))
                addRect(verts[Error], r.left(), r.bottom() - bar, r.right(), r.bottom());
            else if (health == int(SpanHealth::Concealed))
                addRect(verts[Concealed], r.left(), r.bottom() - bar, r.right(), r.bottom());
            if (mark > 0 && (flags & Partial))
                addTriangle(verts[PartialMark], r.topRight(), r.topRight() - QPointF(mark, 0),
                            r.topRight() + QPointF(0, mark));
            if (mark > 0 && (flags & PastEof))
                addTriangle(verts[PastEofMark], r.topLeft(), r.topLeft() + QPointF(mark, 0),
                            r.topLeft() + QPointF(0, mark));
        }
        for (int slot = 0; slot < Hover; ++slot) {
            if (!verts[size_t(slot)].isEmpty())
                cellLayer->appendChildNode(colorNode(verts[size_t(slot)], slotColor(m_colors, slot)));
        }
    }

    QList<QSGGeometry::Point2D> selection;
    if (m_selectionOffset >= 0 && m_fileSize > 0) {
        const double count = double(m_cells.size());
        const double end = m_selectionOffset + std::max(1.0, m_selectionSize) - 1;
        const int first = std::clamp(int(m_selectionOffset * count / m_fileSize), 0, int(count) - 1);
        const int last = std::clamp(int(end * count / m_fileSize), first, int(count) - 1);
        const qreal w = std::max<qreal>(1, std::min<qreal>(2, s * 0.2));
        for (int i = first; i <= last; ++i)
            addOutline(selection, cellRect(i), w);
    }
    if (!selection.isEmpty())
        outlineLayer->appendChildNode(colorNode(selection, slotColor(m_colors, Selection)));
    if (m_hovered >= 0) {
        QList<QSGGeometry::Point2D> hover;
        addOutline(hover, cellRect(m_hovered), 1);
        outlineLayer->appendChildNode(colorNode(hover, slotColor(m_colors, Hover)));
    }
    return root;
}

#include "moc_BlockMapItem.cpp"
