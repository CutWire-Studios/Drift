#pragma once

#include "app/editor/sessions/EqCurveModel.h"

#include <QColor>
#include <QFont>
#include <QPointer>
#include <QPolygonF>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

// Draws an EqCurveModel: the grid, the clip's sound while it plays, and the response curve, which
// is eqResponseDb() itself. The dots are QML items on top.
class EqCurveItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(EqCurveModel *model READ model WRITE setModel NOTIFY modelChanged FINAL)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor zeroColor MEMBER m_zeroColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor labelColor MEMBER m_labelColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor curveColor MEMBER m_curveColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor fillColor MEMBER m_fillColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(QColor spectrumColor MEMBER m_spectrumColor NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal gridWidth MEMBER m_gridWidth NOTIFY styleChanged FINAL)
    Q_PROPERTY(qreal curveWidth MEMBER m_curveWidth NOTIFY styleChanged FINAL)
    Q_PROPERTY(QFont font MEMBER m_font NOTIFY styleChanged FINAL)

public:
    explicit EqCurveItem(QQuickItem *parent = nullptr);

    EqCurveModel *model() const { return m_model; }
    void setModel(EqCurveModel *model);

    void paint(QPainter *painter) override;

signals:
    void modelChanged();
    void styleChanged();

private:
    void rebuildCurve();

    QPointer<EqCurveModel> m_model;
    QPolygonF m_curve;
    QColor m_gridColor;
    QColor m_zeroColor;
    QColor m_labelColor;
    QColor m_curveColor;
    QColor m_fillColor;
    QColor m_spectrumColor;
    qreal m_gridWidth = 1;
    qreal m_curveWidth = 2;
    QFont m_font;
};
