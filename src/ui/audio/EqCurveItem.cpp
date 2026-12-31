#include "ui/audio/EqCurveItem.h"

#include <QFontMetricsF>
#include <QPainter>

#include <algorithm>

namespace {

// Only the shape near the top of the range depends on it, by a fraction of a decibel.
constexpr double kDrawnRate = 48000.0;
constexpr double kStepPx = 1.5;

} // namespace

EqCurveItem::EqCurveItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &EqCurveItem::styleChanged, this, [this] { update(); });
}

void EqCurveItem::setModel(EqCurveModel *model)
{
    if (m_model == model)
        return;
    if (m_model)
        m_model->disconnect(this);
    m_model = model;
    if (m_model) {
        connect(m_model, &EqCurveModel::changed, this, &EqCurveItem::rebuildCurve);
        connect(m_model, &EqCurveModel::plotChanged, this, &EqCurveItem::rebuildCurve);
        connect(m_model, &EqCurveModel::spectrumChanged, this, [this] { update(); });
    }
    rebuildCurve();
    emit modelChanged();
}

void EqCurveItem::rebuildCurve()
{
    QPolygonF curve;
    if (m_model) {
        const QRectF plot = m_model->plot();
        const int steps = std::max(2, static_cast<int>(plot.width() / kStepPx));
        curve.reserve(steps + 1);
        for (int i = 0; i <= steps; ++i) {
            const double x = plot.left() + plot.width() * i / steps;
            curve.append({x, m_model->yOfDb(drift::eqResponseDb(m_model->settings(), m_model->hzOfX(x), kDrawnRate))});
        }
    }
    if (curve == m_curve)
        return;
    m_curve = curve;
    update();
}

void EqCurveItem::paint(QPainter *painter)
{
    if (!m_model || m_curve.isEmpty())
        return;
    const QRectF plot = m_model->plot();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setFont(m_font);
    const QFontMetricsF metrics(m_font);

    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
        const double x = m_model->xOfHz(hz);
        painter->setPen(QPen(m_gridColor, m_gridWidth));
        painter->drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        if (hz != 100.0 && hz != 1000.0 && hz != 10000.0)
            continue;
        painter->setPen(m_labelColor);
        const QString text = hz < 1000.0 ? QString::number(hz) : QStringLiteral("%1k").arg(hz / 1000.0);
        painter->drawText(QPointF(x + 3, plot.bottom() - metrics.descent()), text);
    }
    for (const double db : {-12.0, -6.0, 0.0, 6.0, 12.0}) {
        const double y = m_model->yOfDb(db);
        painter->setPen(QPen(db == 0.0 ? m_zeroColor : m_gridColor, m_gridWidth));
        painter->drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        if (db != -12.0 && db != 12.0)
            continue;
        painter->setPen(m_labelColor);
        painter->drawText(QPointF(plot.left() + 2, y - metrics.descent()),
                          db > 0.0 ? QStringLiteral("+12 dB") : QStringLiteral("-12 dB"));
    }

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(plot);
    painter->setPen(Qt::NoPen);

    const std::vector<float> &spectrum = m_model->spectrum();
    if (!spectrum.empty()) {
        QPolygonF sound;
        sound.reserve(static_cast<qsizetype>(spectrum.size()) + 2);
        sound.append(plot.bottomLeft());
        for (std::size_t i = 0; i < spectrum.size(); ++i) {
            const double x = plot.left() + plot.width() * static_cast<double>(i) / static_cast<double>(spectrum.size() - 1);
            sound.append({x, plot.bottom() - plot.height() * static_cast<double>(spectrum[i])});
        }
        sound.append(plot.bottomRight());
        painter->setBrush(m_spectrumColor);
        painter->drawPolygon(sound);
    }

    QPolygonF area = m_curve;
    const double zero = m_model->yOfDb(0.0);
    area.append({plot.right(), zero});
    area.append({plot.left(), zero});
    painter->setBrush(m_fillColor);
    painter->drawPolygon(area);

    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(m_curveColor, m_curveWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawPolyline(m_curve);
}
