#pragma once

#include "app/bin/MediaRepairController.h"
#include "ui/theme/ThemeComponentGroups2.h"

#include <QList>
#include <QPointer>
#include <QQuickItem>
#include <QRectF>
#include <QtQml/qqmlregistration.h>

#include <memory>

// The Media Repair block map: the current file's bytes as a wrapped grid of equal cells, read
// left to right and top to bottom, each coloured by what most of its bytes are (keyframe, audio,
// container box, recovered frame, ...) with the worst decode health along its bottom edge and a
// corner mark for a cut-short frame or an index pointing past the end of the file. The grid fills
// the item, so the cell count follows its size; the cells are re-read only when the report, the
// layout or the size changes. Hover and press report a byte offset, which QML hands to
// MediaRepairController::spanAt for the detail.
class BlockMapItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject *controller READ controller WRITE setController NOTIFY controllerChanged FINAL)
    // Read the carved layout (report.hasRecoveredLayout) instead of the indexed one.
    Q_PROPERTY(bool recovered READ recovered WRITE setRecovered NOTIFY recoveredChanged FINAL)
    Q_PROPERTY(qreal cellSize READ cellSize WRITE setCellSize NOTIFY cellSizeChanged FINAL)
    Q_PROPERTY(qreal cellGap READ cellGap WRITE setCellGap NOTIFY cellSizeChanged FINAL)
    Q_PROPERTY(ThemeGroupMediaRepair *colors READ colors WRITE setColors NOTIFY colorsChanged FINAL)
    // The grid as laid out; cellCount is 0 while there is nothing to show.
    Q_PROPERTY(int columns READ columns NOTIFY cellsChanged FINAL)
    Q_PROPERTY(int rows READ rows NOTIFY cellsChanged FINAL)
    Q_PROPERTY(int cellCount READ cellCount NOTIFY cellsChanged FINAL)
    Q_PROPERTY(double bytesPerCell READ bytesPerCell NOTIFY cellsChanged FINAL)
    // The kinds (kindNames indexes) some cell shows, for the legend.
    Q_PROPERTY(QList<int> presentKinds READ presentKinds NOTIFY cellsChanged FINAL)
    // The cell under the pointer (-1 for none), the byte in its middle and its rectangle.
    Q_PROPERTY(int hoveredCell READ hoveredCell NOTIFY hoverChanged FINAL)
    Q_PROPERTY(double hoveredOffset READ hoveredOffset NOTIFY hoverChanged FINAL)
    Q_PROPERTY(QRectF hoveredRect READ hoveredRect NOTIFY hoverChanged FINAL)
    // The byte range outlined as selected; a negative offset clears it.
    Q_PROPERTY(double selectionOffset READ selectionOffset WRITE setSelectionOffset NOTIFY selectionChanged FINAL)
    Q_PROPERTY(double selectionSize READ selectionSize WRITE setSelectionSize NOTIFY selectionChanged FINAL)

public:
    explicit BlockMapItem(QQuickItem *parent = nullptr);

    QObject *controller() const;
    void setController(QObject *controller);
    bool recovered() const { return m_recovered; }
    void setRecovered(bool recovered);
    qreal cellSize() const { return m_cellSize; }
    void setCellSize(qreal size);
    qreal cellGap() const { return m_cellGap; }
    void setCellGap(qreal gap);
    ThemeGroupMediaRepair *colors() const { return m_colors; }
    void setColors(ThemeGroupMediaRepair *colors);

    int columns() const { return m_columns; }
    int rows() const { return m_rows; }
    int cellCount() const { return int(m_cells.size()); }
    double bytesPerCell() const;
    QList<int> presentKinds() const { return m_presentKinds; }
    int hoveredCell() const { return m_hovered; }
    double hoveredOffset() const { return offsetOfCell(m_hovered); }
    QRectF hoveredRect() const { return cellRect(m_hovered); }
    double selectionOffset() const { return m_selectionOffset; }
    void setSelectionOffset(double offset);
    double selectionSize() const { return m_selectionSize; }
    void setSelectionSize(double size);

    // The byte in the middle of `cell`, -1 outside the grid.
    Q_INVOKABLE double offsetOfCell(int cell) const;
    Q_INVOKABLE QRectF cellRect(int cell) const;

signals:
    void controllerChanged();
    void recoveredChanged();
    void cellSizeChanged();
    void colorsChanged();
    void cellsChanged();
    void hoverChanged();
    void selectionChanged();
    // A cell was pressed (mouse or touch); offset as offsetOfCell.
    void cellActivated(double offset);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    int cellAt(QPointF pos) const;
    void setHovered(int cell);
    // Re-reads the cells when the report, layout or grid size changed.
    void refresh(bool force = false);

    QPointer<MediaRepairController> m_controller;
    QPointer<ThemeGroupMediaRepair> m_colors;
    bool m_recovered = false;
    qreal m_cellSize = 8;
    qreal m_cellGap = 1;

    // What m_cells was read from, so a progress tick that keeps the same report reads nothing.
    std::shared_ptr<const drift::repair::FileReport> m_report;
    QList<int> m_cells;
    QList<int> m_presentKinds;
    double m_fileSize = 0;
    int m_columns = 0;
    int m_rows = 0;
    int m_hovered = -1;
    double m_selectionOffset = -1;
    double m_selectionSize = 0;
    bool m_cellsDirty = true;
};
