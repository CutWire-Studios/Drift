#include "core/animation/FadeShape.h"

#include "core/base/Bezier.h"
#include "core/base/Json.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>
#include <vector>

namespace drift::json::wire {

struct FadePointJson
{
    double g = 0.0;
    double t = 0.0;
};

// Only a shape that has been given handles is written as an object, and then only for that one
// field; one without handles stays the bare point array every older build expects.
struct FadeShapeHandlesJson
{
    std::optional<QPointF> c1;
    std::optional<QPointF> c2;
    std::vector<FadePointJson> points;
};

using FadeShapeJson = std::variant<std::vector<FadePointJson>, FadeShapeHandlesJson>;

} // namespace drift::json::wire

template <>
struct glz::meta<drift::FadeShape>
{
    using Wire = drift::json::wire::FadeShapeJson;
    static constexpr auto value = glz::custom<
        [](drift::FadeShape &shape, const Wire &in) {
            const auto *handles = std::get_if<drift::json::wire::FadeShapeHandlesJson>(&in);
            const auto &array = handles ? handles->points : std::get<0>(in);
            QList<QPointF> points;
            points.reserve(qsizetype(array.size()));
            for (const drift::json::wire::FadePointJson &p : array)
                points.append(QPointF(p.t, p.g));
            shape = drift::FadeShape{};
            // Called even for an empty array, which becomes the default diagonal, as it always has.
            shape.setPoints(points);
            if (handles && handles->c1 && handles->c2)
                shape.setHandles(*handles->c1, *handles->c2);
        },
        [](const drift::FadeShape &shape) -> Wire {
            std::vector<drift::json::wire::FadePointJson> points;
            points.reserve(size_t(shape.points().size()));
            for (const QPointF &p : shape.points())
                points.push_back({.g = p.y(), .t = p.x()});
            if (!shape.hasHandles())
                return points;
            return drift::json::wire::FadeShapeHandlesJson{shape.handle1(), shape.handle2(), std::move(points)};
        }>;
};

namespace drift {

QString fadeCurveToString(FadeCurve curve)
{
    switch (curve) {
    case FadeCurve::Linear:
        return QStringLiteral("linear");
    case FadeCurve::Smooth:
        return QStringLiteral("smooth");
    case FadeCurve::EqualPower:
        return QStringLiteral("equalPower");
    case FadeCurve::Custom:
        return QStringLiteral("custom");
    case FadeCurve::Bezier:
        return QStringLiteral("bezier");
    }
    return QStringLiteral("smooth");
}

FadeCurve fadeCurveFromString(const QString &curve)
{
    if (curve == QStringLiteral("linear"))
        return FadeCurve::Linear;
    if (curve == QStringLiteral("equalPower"))
        return FadeCurve::EqualPower;
    if (curve == QStringLiteral("custom"))
        return FadeCurve::Custom;
    if (curve == QStringLiteral("bezier"))
        return FadeCurve::Bezier;
    return FadeCurve::Smooth;
}

void FadeShape::setPoints(QList<QPointF> points)
{
    if (points.size() < 2) {
        m_points = {QPointF(0.0, 0.0), QPointF(1.0, 1.0)};
        return;
    }

    std::sort(points.begin(), points.end(),
              [](const QPointF &a, const QPointF &b) { return a.x() < b.x(); });

    QList<QPointF> cleaned;
    cleaned.reserve(points.size());
    for (QPointF p : points) {
        p.setX(qBound(0.0, p.x(), 1.0));
        p.setY(qBound(0.0, p.y(), 1.0));
        if (!cleaned.isEmpty() && qAbs(cleaned.last().x() - p.x()) < 1e-9)
            cleaned.last().setY(p.y());
        else
            cleaned.append(p);
    }

    if (cleaned.isEmpty() || cleaned.first().x() > 1e-9)
        cleaned.prepend(QPointF(0.0, 0.0));
    else
        cleaned.first() = QPointF(0.0, cleaned.first().y());

    if (cleaned.last().x() < 1.0 - 1e-9)
        cleaned.append(QPointF(1.0, 1.0));
    else
        cleaned.last() = QPointF(1.0, cleaned.last().y());

    // Ends stay silent → full: pin gain at the rails.
    cleaned.first().setY(0.0);
    cleaned.last().setY(1.0);

    if (cleaned.size() < 2)
        cleaned = {QPointF(0.0, 0.0), QPointF(1.0, 1.0)};

    m_points = cleaned;
}

void FadeShape::clear()
{
    m_points.clear();
    m_c1 = QPointF(0.42, 0.0);
    m_c2 = QPointF(0.58, 1.0);
    m_hasHandles = false;
}

void FadeShape::setHandles(QPointF c1, QPointF c2)
{
    // x is clamped to [0,1] and kept ordered so the cubic stays single-valued: bezierParameterForX
    // bisects on x and would not converge on a curve that folds back. y is clamped too, because a
    // handle above 1 would push a fade's gain past unity and a transition's progress past its end.
    c1.setX(qBound(0.0, c1.x(), 1.0));
    c2.setX(qBound(0.0, c2.x(), 1.0));
    c1.setY(qBound(0.0, c1.y(), 1.0));
    c2.setY(qBound(0.0, c2.y(), 1.0));
    m_c1 = c1;
    m_c2 = c2;
    m_hasHandles = true;
}

double FadeShape::bezierAt(double t) const
{
    t = qBound(0.0, t, 1.0);
    const double u = bezierParameterForX(0.0, m_c1.x(), m_c2.x(), 1.0, t);
    return qBound(0.0, cubicBezier(0.0, m_c1.y(), m_c2.y(), 1.0, u), 1.0);
}

double FadeShape::gainAt(double t) const
{
    t = qBound(0.0, t, 1.0);
    if (isEmpty())
        return t; // linear fallback

    if (t <= m_points.first().x())
        return m_points.first().y();
    if (t >= m_points.last().x())
        return m_points.last().y();

    for (int i = 0; i + 1 < m_points.size(); ++i) {
        const QPointF &a = m_points.at(i);
        const QPointF &b = m_points.at(i + 1);
        if (t < a.x() || t > b.x())
            continue;
        const double span = b.x() - a.x();
        if (span < 1e-12)
            return b.y();
        const double u = (t - a.x()) / span;
        return a.y() + (b.y() - a.y()) * u;
    }
    return m_points.last().y();
}

QJsonValue FadeShape::toJson() const
{
    const QJsonDocument doc = QJsonDocument::fromJson(json::write(*this));
    return doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
}

FadeShape FadeShape::fromJson(const QJsonValue &value)
{
    const QJsonDocument doc = value.isArray() ? QJsonDocument(value.toArray()) : QJsonDocument(value.toObject());
    const Expected<FadeShape> shape = json::read<FadeShape>(doc.toJson(QJsonDocument::Compact));
    if (!shape) {
        qWarning().noquote() << "Ignoring an unreadable fade shape:" << shape.error();
        FadeShape fallback;
        fallback.setPoints({});
        return fallback;
    }
    return *shape;
}

// The CSS keywords, which is what people reach for and what the presets in the editor offer.
FadeShape FadeShape::bezierPreset(const QString &name)
{
    FadeShape shape = FadeShape::linearPreset();
    if (name == QStringLiteral("linear"))
        shape.setHandles(QPointF(1.0 / 3.0, 1.0 / 3.0), QPointF(2.0 / 3.0, 2.0 / 3.0));
    else if (name == QStringLiteral("easeIn"))
        shape.setHandles(QPointF(0.42, 0.0), QPointF(1.0, 1.0));
    else if (name == QStringLiteral("easeOut"))
        shape.setHandles(QPointF(0.0, 0.0), QPointF(0.58, 1.0));
    else if (name == QStringLiteral("ease"))
        shape.setHandles(QPointF(0.25, 0.1), QPointF(0.25, 1.0));
    else // easeInOut
        shape.setHandles(QPointF(0.42, 0.0), QPointF(0.58, 1.0));
    return shape;
}

FadeShape FadeShape::linearPreset()
{
    FadeShape shape;
    // Keep a middle handle so the custom editor always has something to drag.
    shape.setPoints({QPointF(0.0, 0.0), QPointF(0.5, 0.5), QPointF(1.0, 1.0)});
    return shape;
}

FadeShape FadeShape::smoothPreset()
{
    QList<QPointF> points;
    constexpr int kSamples = 9;
    for (int i = 0; i < kSamples; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSamples - 1);
        const double g = t * t * (3.0 - 2.0 * t);
        points.append(QPointF(t, g));
    }
    FadeShape shape;
    shape.setPoints(points);
    return shape;
}

FadeShape FadeShape::equalPowerPreset()
{
    QList<QPointF> points;
    constexpr int kSamples = 9;
    constexpr double kHalfPi = 1.5707963267948966;
    for (int i = 0; i < kSamples; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kSamples - 1);
        points.append(QPointF(t, std::sin(t * kHalfPi)));
    }
    FadeShape shape;
    shape.setPoints(points);
    return shape;
}

} // namespace drift
