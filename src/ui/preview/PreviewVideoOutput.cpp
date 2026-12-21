#include "ui/preview/PreviewVideoOutput.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>

#include <algorithm>

PreviewVideoOutput::PreviewVideoOutput(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void PreviewVideoOutput::setFillMode(FillMode mode)
{
    if (mode == m_fillMode)
        return;
    m_fillMode = mode;
    emit fillModeChanged();
    update();
}

void PreviewVideoOutput::setFrame(PreviewMediaFramePtr frame)
{
    m_cleared = !frame;
    m_pending = std::move(frame);
    const QSize size = m_pending ? m_pending->image.size() : QSize();
    if (size != m_frameSize) {
        m_frameSize = size;
        emit frameSizeChanged();
    }
    update();
}

void PreviewVideoOutput::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    update();
}

QSGNode *PreviewVideoOutput::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(old);

    if (m_cleared || !window() || (!m_pending && !m_shown)) {
        delete node;
        m_pending.reset();
        m_shown.reset();
        return nullptr;
    }

    if (!node) {
        node = new QSGSimpleTextureNode;
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }

    if (m_pending || !node->texture()) {
        const PreviewMediaFramePtr next = m_pending ? m_pending : m_shown;
        QSGTexture *texture = window()->createTextureFromImage(next->image);
        QSGTexture *previous = node->texture();
        node->setTexture(texture);
        delete previous;
        m_shown = next;
        m_pending.reset();
    }

    const QSizeF image = m_shown->image.size();
    const qreal w = width();
    const qreal h = height();
    QRectF target(0, 0, w, h);
    QRectF source(QPointF(0, 0), image);
    if (m_fillMode != Stretch && w > 0 && h > 0) {
        const qreal fit = std::min(w / image.width(), h / image.height());
        const qreal fill = std::max(w / image.width(), h / image.height());
        if (m_fillMode == PreserveAspectFit) {
            const QSizeF size = image * fit;
            target = QRectF((w - size.width()) / 2, (h - size.height()) / 2, size.width(), size.height());
        } else {
            const QSizeF visible(w / fill, h / fill);
            source = QRectF((image.width() - visible.width()) / 2, (image.height() - visible.height()) / 2,
                            visible.width(), visible.height());
        }
    }
    node->setRect(target);
    node->setSourceRect(source);
    return node;
}

#include "moc_PreviewVideoOutput.cpp"
