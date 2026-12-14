#include "ui/preview/ToolCursor.h"

#include <QCursor>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QQuickWindow>

#include <cmath>
#include <functional>

namespace {
constexpr int kSize = 32;
constexpr double kCenter = kSize / 2.0;

QPolygonF ngon(const QPointF &c, double r, int n)
{
    QPolygonF poly;
    for (int i = 0; i < n; ++i) {
        const double a = -M_PI / 2 + i * 2 * M_PI / n;
        poly << QPointF(c.x() + std::cos(a) * r, c.y() + std::sin(a) * r);
    }
    return poly;
}

void strokeTwice(QPainter &p, const std::function<void()> &draw)
{
    p.setPen(QPen(QColor(0, 0, 0, 200), 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    draw();
    p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    draw();
}

void drawCrosshair(QPainter &p, double gap)
{
    constexpr double arm = 8;
    strokeTwice(p, [&] {
        p.drawLine(QPointF(kCenter - arm, kCenter), QPointF(kCenter - gap, kCenter));
        p.drawLine(QPointF(kCenter + gap, kCenter), QPointF(kCenter + arm, kCenter));
        p.drawLine(QPointF(kCenter, kCenter - arm), QPointF(kCenter, kCenter - gap));
        p.drawLine(QPointF(kCenter, kCenter + gap), QPointF(kCenter, kCenter + arm));
    });
}

void fillTwice(QPainter &p, const QPainterPath &path, double outline = 2.5)
{
    p.setPen(QPen(QColor(0, 0, 0, 200), outline, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::white);
    p.drawPath(path);
}

// Resize shapes carry an angle in degrees; anything unparsable reads as 0.
double angleOf(const QString &shape)
{
    const int colon = shape.indexOf(QLatin1Char(':'));
    return colon < 0 ? 0.0 : shape.mid(colon + 1).toDouble();
}

// A double-headed arrow along the angle, 0 = horizontal.
void drawResizeArrow(QPainter &p, double degrees)
{
    constexpr double half = 11.0;
    constexpr double head = 4.5;
    constexpr double wing = 3.5;
    QPainterPath path;
    path.moveTo(-half, 0);
    path.lineTo(-half + head, -wing);
    path.lineTo(-half + head, -1.2);
    path.lineTo(half - head, -1.2);
    path.lineTo(half - head, -wing);
    path.lineTo(half, 0);
    path.lineTo(half - head, wing);
    path.lineTo(half - head, 1.2);
    path.lineTo(-half + head, 1.2);
    path.lineTo(-half + head, wing);
    path.closeSubpath();
    p.save();
    p.translate(kCenter, kCenter);
    p.rotate(degrees);
    fillTwice(p, path);
    p.restore();
}

void drawRotateArrow(QPainter &p)
{
    constexpr double outer = 8.5;
    constexpr double inner = 5.25;
    constexpr double start = 10.0;
    constexpr double sweep = -280.0;
    constexpr double headY = kCenter - (outer + inner) / 2.0;
    const QRectF outerRect(kCenter - outer, kCenter - outer, 2 * outer, 2 * outer);
    const QRectF innerRect(kCenter - inner, kCenter - inner, 2 * inner, 2 * inner);
    QPainterPath path;
    path.arcMoveTo(outerRect, start);
    path.arcTo(outerRect, start, sweep);
    path.lineTo(kCenter, headY - 3.5);
    path.lineTo(kCenter + 6.0, headY);
    path.lineTo(kCenter, headY + 3.5);
    path.lineTo(kCenter, kCenter - inner);
    path.arcTo(innerRect, start + sweep, -sweep);
    path.closeSubpath();
    fillTwice(p, path, 1.5);
}

void drawShape(QPainter &p, const QString &shape)
{
    const QPointF b(kCenter + 10, kCenter + 10);
    p.setBrush(Qt::NoBrush);

    if (shape.startsWith(QLatin1String("resize"))) {
        drawResizeArrow(p, angleOf(shape));
        return;
    }
    if (shape == QLatin1String("rotate")) {
        drawRotateArrow(p);
        return;
    }
    if (shape == "move") {
        constexpr double r = 11.0;
        constexpr double h = 3.5;
        strokeTwice(p, [&] {
            p.drawLine(QPointF(kCenter - r, kCenter), QPointF(kCenter + r, kCenter));
            p.drawLine(QPointF(kCenter, kCenter - r), QPointF(kCenter, kCenter + r));
            for (int i = 0; i < 4; ++i) {
                const QPointF tip = i == 0   ? QPointF(kCenter + r, kCenter)
                                    : i == 1 ? QPointF(kCenter - r, kCenter)
                                    : i == 2 ? QPointF(kCenter, kCenter - r)
                                             : QPointF(kCenter, kCenter + r);
                const QPointF back = (QPointF(kCenter, kCenter) - tip) / r * h;
                const QPointF side(-back.y(), back.x());
                p.drawLine(tip, tip + back + side);
                p.drawLine(tip, tip + back - side);
            }
        });
        return;
    }
    if (shape == "anchor") {
        drawCrosshair(p, 5);
        strokeTwice(p, [&] { p.drawEllipse(QPointF(kCenter, kCenter), 4.0, 4.0); });
        return;
    }
    if (shape == "penPlus" || shape == "penClose" || shape == "convert") {
        drawCrosshair(p, 2);
        strokeTwice(p, [&] {
            QPolygonF nib;
            nib << QPointF(b.x() - 3.5, b.y() + 4) << QPointF(b.x() - 3.5, b.y() - 1)
                << QPointF(b.x(), b.y() - 4.5) << QPointF(b.x() + 3.5, b.y() - 1)
                << QPointF(b.x() + 3.5, b.y() + 4);
            p.drawPolygon(nib);
            if (shape == "penPlus") {
                p.drawLine(QPointF(b.x() + 6, b.y() + 2), QPointF(b.x() + 10, b.y() + 2));
                p.drawLine(QPointF(b.x() + 8, b.y()), QPointF(b.x() + 8, b.y() + 4));
            } else if (shape == "penClose") {
                p.drawEllipse(QPointF(b.x() + 8, b.y() + 2), 2.0, 2.0);
            } else {
                p.drawLine(QPointF(b.x() + 5.5, b.y() + 4), QPointF(b.x() + 8, b.y()));
                p.drawLine(QPointF(b.x() + 8, b.y()), QPointF(b.x() + 10.5, b.y() + 4));
            }
        });
        return;
    }

    if (shape == "brush") {
        drawCrosshair(p, 2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 200));
        p.drawEllipse(QPointF(kCenter, kCenter), 2.2, 2.2);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(kCenter, kCenter), 1.2, 1.2);
        return;
    }
    if (shape == "trackPoint") {
        drawCrosshair(p, 4);
        strokeTwice(p, [&] { p.drawEllipse(QPointF(kCenter, kCenter), 5.0, 5.0); });
        return;
    }

    drawCrosshair(p, 2);
    if (shape == "rect") {
        strokeTwice(p, [&] { p.drawRect(QRectF(b.x() - 3.5, b.y() - 3.5, 7, 7)); });
    } else if (shape == "ellipse") {
        strokeTwice(p, [&] { p.drawEllipse(b, 4.0, 4.0); });
    } else if (shape == "polygon" || shape == "polygonClose") {
        strokeTwice(p, [&] { p.drawPolygon(ngon(b, 4.5, 5)); });
        if (shape == "polygonClose") {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 200));
            p.drawEllipse(b, 2.6, 2.6);
            p.setBrush(Qt::white);
            p.drawEllipse(b, 1.6, 1.6);
        }
    } else if (shape == "aiInclude" || shape == "aiExclude") {
        strokeTwice(p, [&] {
            p.drawLine(QPointF(b.x() - 3.5, b.y()), QPointF(b.x() + 3.5, b.y()));
            if (shape == "aiInclude")
                p.drawLine(QPointF(b.x(), b.y() - 3.5), QPointF(b.x(), b.y() + 3.5));
        });
    } else if (shape == "trackPlanar") {
        QPolygonF quad;
        quad << QPointF(b.x() - 2, b.y() - 3.5) << QPointF(b.x() + 4.5, b.y() - 3.5)
             << QPointF(b.x() + 2, b.y() + 3.5) << QPointF(b.x() - 4.5, b.y() + 3.5);
        strokeTwice(p, [&] { p.drawPolygon(quad); });
    }
}

// Transform edges use the closest native direction. Quantize drawn crop cursors
// separately so rotating a crop cannot grow the bitmap cache without bound.
QString canonicalShape(const QString &shape)
{
    const bool native = shape.startsWith(QLatin1String("resize-native:"));
    if (!native && !shape.startsWith(QLatin1String("resize:")))
        return shape;
    const int step = native ? 45 : 5;
    double angle = std::fmod(angleOf(shape), 180.0);
    if (angle < 0)
        angle += 180.0;
    const int rounded = int(std::lround(angle / step)) * step % 180;
    return QStringLiteral("resize:") + QString::number(rounded);
}

QPixmap cursorPixmap(const QString &shape, qreal dpr)
{
    static QHash<QString, QPixmap> cache;
    const QString key = shape + QLatin1Char('@') + QString::number(dpr);
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return it.value();

    QPixmap pm(qRound(kSize * dpr), qRound(kSize * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        drawShape(p, shape);
    }
    cache.insert(key, pm);
    return pm;
}
}

ToolCursor::ToolCursor(QObject *parent) : QObject(parent) {}

ToolCursor::~ToolCursor()
{
    if (m_target && m_applied)
        m_target->unsetCursor();
}

void ToolCursor::setTarget(QQuickItem *target)
{
    if (m_target == target)
        return;
    if (m_target) {
        disconnect(m_target, nullptr, this, nullptr);
        if (m_applied)
            m_target->unsetCursor();
    }
    m_applied = false;
    m_target = target;
    if (m_target)
        connect(m_target, &QQuickItem::windowChanged, this, &ToolCursor::apply);
    emit targetChanged();
    apply();
}

void ToolCursor::setShape(const QString &shape)
{
    if (m_shape == shape)
        return;
    m_shape = shape;
    emit shapeChanged();
    apply();
}

void ToolCursor::apply()
{
    if (!m_target)
        return;
    if (m_shape.isEmpty()) {
        if (m_applied)
            m_target->unsetCursor();
        m_applied = false;
        return;
    }
    if (m_shape == QLatin1String("busy")) {
        m_target->setCursor(QCursor(Qt::BusyCursor));
        m_applied = true;
        return;
    }
    // Native cursors stay sharp when the operating system scales the desktop.
    const QString shape = canonicalShape(m_shape);
    Qt::CursorShape native = Qt::BitmapCursor;
    if (shape == QLatin1String("resize:0"))
        native = Qt::SizeHorCursor;
    else if (shape == QLatin1String("resize:45"))
        native = Qt::SizeFDiagCursor;
    else if (shape == QLatin1String("resize:90"))
        native = Qt::SizeVerCursor;
    else if (shape == QLatin1String("resize:135"))
        native = Qt::SizeBDiagCursor;

    if (native == Qt::BitmapCursor) {
        const qreal dpr = m_target->window() ? m_target->window()->devicePixelRatio() : 1.0;
        m_target->setCursor(QCursor(cursorPixmap(shape, dpr), int(kCenter), int(kCenter)));
    } else {
        m_target->setCursor(QCursor(native));
    }
    m_applied = true;
}

#include "moc_ToolCursor.cpp"
