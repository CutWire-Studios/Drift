#include "ui/timeline/TimelineViewState.h"

#include <algorithm>

TimelineViewState::TimelineViewState(QObject *parent)
    : QObject(parent)
{
}

int TimelineViewState::clipMoveTargetAtY(double y, const QVariantList &rowHeights, double gap) const
{
    if (y < 0.0)
        return -2;
    double top = 0.0;
    double previousHeight = 0.0;
    for (int i = 0; i < rowHeights.size(); ++i) {
        const double height = rowHeights.at(i).toDouble();
        if (height <= 0.0)
            continue;
        // Leave most of each row available for ordinary placement, even for very short rows.
        if (previousHeight > 0.0) {
            const double edge = std::min({8.0, previousHeight / 4.0, height / 4.0});
            if (y < top + edge)
                return -2 - i;
        }
        if (y < top + height - std::min(8.0, height / 4.0))
            return i;
        previousHeight = height;
        top += height + gap;
    }
    return -2 - int(rowHeights.size());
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

void TimelineViewState::setStyle(const QVariantMap &style)
{
    if (m_styleMap == style)
        return;
    m_styleMap = style;

    const auto color = [&style](const char *key, QColor &out) {
        const QVariant v = style.value(QLatin1String(key));
        if (v.isValid())
            out = v.value<QColor>();
    };
    const auto real = [&style](const char *key, double &out) {
        const QVariant v = style.value(QLatin1String(key));
        if (v.isValid())
            out = v.toDouble();
    };
    const auto text = [&style](const char *key, QString &out) {
        const QVariant v = style.value(QLatin1String(key));
        if (v.isValid())
            out = v.toString();
    };

    color("clipVideo", m_style.clipVideo);
    color("clipAudio", m_style.clipAudio);
    color("clipText", m_style.clipText);
    color("clipSubtitle", m_style.clipSubtitle);
    color("clipGraphic", m_style.clipGraphic);
    color("clipEffect", m_style.clipEffect);
    color("clipComposite", m_style.clipComposite);
    color("adjustmentVideo", m_style.adjustmentVideo);
    color("adjustmentAudio", m_style.adjustmentAudio);
    color("adjustmentMask", m_style.adjustmentMask);
    color("adjustmentTransform", m_style.adjustmentTransform);
    color("primary", m_style.primary);
    color("scrim", m_style.scrim);
    color("proxyBand", m_style.proxyBand);
    color("onMedia", m_style.onMedia);
    color("waveform", m_style.waveform);
    color("mutedForeground", m_style.mutedForeground);
    color("panelBorder", m_style.panelBorder);
    color("proxyPill", m_style.proxyPill);
    color("proxyPillForeground", m_style.proxyPillForeground);
    color("editFriendlyPill", m_style.editFriendlyPill);
    color("editFriendlyPillForeground", m_style.editFriendlyPillForeground);
    color("warning", m_style.warning);
    color("missing", m_style.missing);
    color("loopMarker", m_style.loopMarker);
    color("disabledScrim", m_style.disabledScrim);
    color("disabledStripe", m_style.disabledStripe);
    color("gapOutline", m_style.gapOutline);
    color("keyframeMarker", m_style.keyframeMarker);
    color("keyframeMarkerRim", m_style.keyframeMarkerRim);
    color("waveformBarBackground", m_style.waveformBarBackground);
    color("fadeFill", m_style.fadeFill);
    color("fadeStroke", m_style.fadeStroke);
    real("disabledChipForegroundOpacity", m_style.disabledChipForegroundOpacity);
    real("clipEdgeOpacity", m_style.clipEdgeOpacity);
    real("effectDropTintOpacity", m_style.effectDropTintOpacity);
    real("rippleTintOpacity", m_style.rippleTintOpacity);
    real("rippleOutlineOpacity", m_style.rippleOutlineOpacity);
    real("waveformDividerOpacity", m_style.waveformDividerOpacity);
    real("clipEdgeWidth", m_style.clipEdgeWidth);
    real("rippleOutlineWidth", m_style.rippleOutlineWidth);
    real("fadeStrokeWidth", m_style.fadeStrokeWidth);
    text("fontFamily", m_style.fontFamily);
    real("fontSizeTiny", m_style.fontSizeTiny);
    real("fontSizeXs", m_style.fontSizeXs);
    real("radiusSm", m_style.radiusSm);
    real("radiusXs", m_style.radiusXs);
    real("ringWidth", m_style.ringWidth);
    real("borderWidthFocus", m_style.borderWidthFocus);
    real("headerBandHeight", m_style.headerBandHeight);
    real("clipMinWidth", m_style.clipMinWidth);
    real("iconSizeSm", m_style.iconSizeSm);
    real("spacingLg", m_style.spacingLg);
    real("spacingMd", m_style.spacingMd);
    real("edgeMarginDesktop", m_style.edgeMarginDesktop);
    real("edgeMarginTouch", m_style.edgeMarginTouch);
    real("clipControlsMinWidth", m_style.clipControlsMinWidth);
    real("trimHotspotExtraDesktop", m_style.trimHotspotExtraDesktop);
    real("trimHotspotExtraTouch", m_style.trimHotspotExtraTouch);
    text("proxyLabel", m_style.proxyLabel);
    text("proxyTooltip", m_style.proxyTooltip);
    text("editFriendlyLabel", m_style.editFriendlyLabel);
    text("editFriendlyTooltip", m_style.editFriendlyTooltip);
    text("vfrTooltip", m_style.vfrTooltip);
    text("missingTooltip", m_style.missingTooltip);
    text("spanToolTip", m_style.spanToolTip);
    text("keyframeToolTip", m_style.keyframeToolTip);
    emit styleChanged();
}

#include "moc_TimelineViewState.cpp"
