#include "ui/manip/ManipQml.h"

#include "ui/manip/SnapService.h"

namespace drift::manip {

ClipFrameMapperItem::ClipFrameMapperItem(QObject *parent) : QObject(parent) {}

template <typename T> void ClipFrameMapperItem::assign(T &field, const T &value)
{
    if (field == value)
        return;
    field = value;
    rebuild();
}

void ClipFrameMapperItem::rebuild()
{
    ClipFrameMapper next;
    next.setViewport(m_canvas, m_viewport);
    next.setClip(m_layout, m_rotation);
    if (m_hasPivot)
        next.setPivot(m_pivot);
    if (m_hasPose)
        next.setPose(m_pose);
    if (m_hasParent)
        next.setParent(m_parent);
    m_mapper = next;
    ++m_revision;
    emit changed();
}

void ClipFrameMapperItem::setCanvasSize(const QSizeF &v) { assign(m_canvas, v); }
void ClipFrameMapperItem::setViewportRect(const QRectF &v) { assign(m_viewport, v); }
void ClipFrameMapperItem::setLayoutRect(const QRectF &v) { assign(m_layout, v); }
void ClipFrameMapperItem::setRotation(double v) { assign(m_rotation, v); }
void ClipFrameMapperItem::setPivot(const QPointF &v) { assign(m_pivot, v); }
void ClipFrameMapperItem::setHasPivot(bool v) { assign(m_hasPivot, v); }
void ClipFrameMapperItem::setPose(const QMatrix4x4 &v) { assign(m_pose, v); }
void ClipFrameMapperItem::setHasPose(bool v) { assign(m_hasPose, v); }
void ClipFrameMapperItem::setParentMatrix(const QMatrix4x4 &v) { assign(m_parent, v); }
void ClipFrameMapperItem::setHasParent(bool v) { assign(m_hasParent, v); }

ManipService::ManipService(QObject *parent) : QObject(parent) {}

double ManipService::snapTolerancePx() const
{
    return drift::manip::snapTolerancePx();
}

ManipModifiers ManipService::fromQtFlags(int modifiers) const
{
    return ManipModifiers::fromQtFlags(modifiers);
}

SnapValueResult ManipService::snapValue(double value, const QList<double> &targets, double screenPerUnit,
                                        bool noSnap) const
{
    if (noSnap)
        return {value, false, -1.0};
    const AxisHit hit = drift::manip::snapAxis({value}, targets, toleranceInUnits(screenPerUnit));
    if (!hit.snapped)
        return {value, false, -1.0};
    return {value + hit.delta, true, hit.target};
}

double ManipService::constrainAngle(double degrees, double stepDeg) const
{
    return drift::manip::constrainAngle(degrees, stepDeg);
}

double ManipService::rotationTurns(double degrees) const
{
    return drift::manip::rotationTurns(degrees);
}

} // namespace drift::manip

