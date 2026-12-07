#pragma once

#include "app/editor/sessions/KeyframeCurves.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "ui/keyframes/KeyframeDot.h"
#include "ui/theme/ThemeComponentGroups1.h"
#include "ui/theme/ThemeComponentGroups5.h"

#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class KeyframeController;

// Draws keyframe curves: one polyline per series of a KeyframeCurvesModel, sampled with the engine's
// own evaluation so easing overshoot and handles read as playback does, and optionally the key dots
// with selection, the collision ring and hover. A model that shows handles has the focused curve's
// bezier handles drawn under the key dots.
class KeyframeCurvesItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(KeyframeCurvesModel *model READ model WRITE setModel NOTIFY modelChanged FINAL)
    Q_PROPERTY(bool curveEditing MEMBER m_curveEditing NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal pxPerSecond MEMBER m_pxPerSecond NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal originX MEMBER m_originX NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal graphMargin MEMBER m_graphMargin NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal clipStart MEMBER m_clipStart NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal clipDuration MEMBER m_clipDuration NOTIFY viewChanged FINAL)
    Q_PROPERTY(qreal lineWidth MEMBER m_lineWidth NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal lineWidthMuted MEMBER m_lineWidthMuted NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal opacityContext MEMBER m_opacityContext NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal opacityDisabled MEMBER m_opacityDisabled NOTIFY styleChanged FINAL)
    Q_PROPERTY(bool showKeys MEMBER m_showKeys NOTIFY keysChanged FINAL)
    Q_PROPERTY(KeyframeSelection *selection READ selection WRITE setSelection NOTIFY selectionSourceChanged FINAL)
    Q_PROPERTY(QObject *controller READ controller WRITE setController NOTIFY controllerSourceChanged FINAL)
    Q_PROPERTY(QString hoverId MEMBER m_hoverId NOTIFY keysChanged FINAL)
    Q_PROPERTY(qreal keyOpacityContext MEMBER m_keyOpacityContext NOTIFY keysChanged FINAL)
    Q_PROPERTY(int animationDuration MEMBER m_animationDuration NOTIFY keysChanged FINAL)
    Q_PROPERTY(ThemeGroupKeyframesKeyDot *dotStyle READ dotStyle WRITE setDotStyle NOTIFY keysChanged FINAL)
    // The handles a model with showHandles draws.
    Q_PROPERTY(ThemeGroupKeyframeGraphTangentHandle *handleStyle READ handleStyle WRITE setHandleStyle NOTIFY keysChanged FINAL)

public:
    explicit KeyframeCurvesItem(QQuickItem *parent = nullptr);

    KeyframeCurvesModel *model() const { return m_model; }
    void setModel(KeyframeCurvesModel *model);
    KeyframeSelection *selection() const { return m_selection; }
    void setSelection(KeyframeSelection *selection);
    QObject *controller() const;
    void setController(QObject *controller);
    ThemeGroupKeyframesKeyDot *dotStyle() const { return m_dotStyle; }
    void setDotStyle(ThemeGroupKeyframesKeyDot *style);
    ThemeGroupKeyframeGraphTangentHandle *handleStyle() const { return m_handleStyle; }
    void setHandleStyle(ThemeGroupKeyframeGraphTangentHandle *style);

    void paint(QPainter *painter) override;

signals:
    void modelChanged();
    void viewChanged();
    void styleChanged();
    void keysChanged();
    void selectionSourceChanged();
    void controllerSourceChanged();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    bool focusedAt(int index) const;
    qreal graphHeight() const;
    void pullModel();
    void paintHandles(QPainter *painter, double gh) const;

    QPointer<KeyframeCurvesModel> m_model;
    QPointer<KeyframeSelection> m_selection;
    QPointer<KeyframeController> m_controller;
    QList<KeyframeCurves::Series> m_series;
    bool m_curveEditing = true;
    qreal m_pxPerSecond = 100;
    qreal m_originX = 0;
    qreal m_graphMargin = 0;
    qreal m_clipStart = 0;
    qreal m_clipDuration = 1;
    qreal m_lineWidth = 2;
    qreal m_lineWidthMuted = 1;
    qreal m_opacityContext = 0.35;
    qreal m_opacityDisabled = 0.45;
    bool m_showKeys = false;
    QString m_hoverId;
    qreal m_keyOpacityContext = 0.55;
    int m_animationDuration = 150;
    QPointer<ThemeGroupKeyframesKeyDot> m_dotStyle;
    QPointer<ThemeGroupKeyframeGraphTangentHandle> m_handleStyle;
    KeyframeDot::Tween m_tween;
    bool m_repaintScheduled = false;
};
