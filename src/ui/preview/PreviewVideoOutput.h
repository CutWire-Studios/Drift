#pragma once

#include "playback/preview/PreviewMediaFrame.h"

#include <QQuickItem>
#include <QSize>

// Draws the latest picture a PreviewMediaPlayer decoded. Stands in for QtMultimedia's VideoOutput,
// which Drift no longer ships, so the QML that used it keeps its shape.
class PreviewVideoOutput : public QQuickItem
{
    Q_OBJECT

    Q_PROPERTY(FillMode fillMode READ fillMode WRITE setFillMode NOTIFY fillModeChanged FINAL)
    // The decoded picture's size in pixels; invalid until the first picture arrives.
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameSizeChanged FINAL)

public:
    enum FillMode { Stretch, PreserveAspectFit, PreserveAspectCrop };
    Q_ENUM(FillMode)

    explicit PreviewVideoOutput(QQuickItem *parent = nullptr);

    FillMode fillMode() const { return m_fillMode; }
    void setFillMode(FillMode mode);
    QSize frameSize() const { return m_frameSize; }

    // GUI thread. Null clears the picture.
    void setFrame(PreviewMediaFramePtr frame);

signals:
    void fillModeChanged();
    void frameSizeChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    FillMode m_fillMode = PreserveAspectFit;
    QSize m_frameSize;
    // The frame the scene graph has not seen yet, and the one its current texture was made from.
    // The texture shares that frame's pixels and uploads them on the render thread, after this
    // thread has moved on, so the frame must stay referenced (and so out of the decoder's reuse
    // pool) until the next sync has replaced the texture.
    PreviewMediaFramePtr m_pending;
    PreviewMediaFramePtr m_shown;
    bool m_cleared = false;
};
