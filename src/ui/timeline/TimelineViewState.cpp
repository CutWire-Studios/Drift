#include "ui/timeline/TimelineViewState.h"

TimelineViewState::TimelineViewState(QObject *parent)
    : QObject(parent)
{
}

void TimelineViewState::setViewX(double x)
{
    if (qFuzzyCompare(m_viewX, x))
        return;
    m_viewX = x;
    emit viewChanged();
}

void TimelineViewState::setViewW(double w)
{
    if (qFuzzyCompare(m_viewW, w))
        return;
    m_viewW = w;
    emit viewChanged();
}

void TimelineViewState::setPxPerSecond(double pps)
{
    if (pps <= 0.0 || qFuzzyCompare(m_pxPerSecond, pps))
        return;
    m_pxPerSecond = pps;
    emit viewChanged();
}

void TimelineViewState::setTouchMode(bool touch)
{
    if (m_touchMode == touch)
        return;
    m_touchMode = touch;
    emit viewChanged();
}

void TimelineViewState::setStyle(const TimelineViewStyle &style)
{
    if (m_style == style)
        return;
    m_style = style;
    emit styleChanged();
}

#include "moc_TimelineViewState.cpp"
