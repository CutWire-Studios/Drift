#include "ui/keyframes/KeyframeLanesItem.h"

#include "app/editor/sessions/KeyframeController.h"
#include "app/editor/sessions/KeyframeRows.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "app/editor/sessions/KeyframeTimeView.h"

#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>

KeyframeLanesItem::KeyframeLanesItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    for (const auto signal : {&KeyframeLanesItem::viewChanged, &KeyframeLanesItem::styleChanged})
        connect(this, signal, this, [this] { update(); }); // clazy:exclude=connect-non-signal (signal pointer from a loop variable)
}

void KeyframeLanesItem::setRows(KeyframeRowsModel *rows)
{
    if (m_rows == rows)
        return;
    if (m_rows)
        m_rows->disconnect(this);
    m_rows = rows;
    if (m_rows) {
        connect(m_rows, &KeyframeRowsModel::rowsChanged, this, [this] {
            reloadLanes();
            update();
        });
        connect(m_rows, &KeyframeRowsModel::styleChanged, this, [this] { update(); });
    }
    reloadLanes();
    update();
    emit rowsSourceChanged();
}

void KeyframeLanesItem::setSelection(KeyframeSelection *selection)
{
    if (m_selection == selection)
        return;
    if (m_selection)
        m_selection->disconnect(this);
    m_selection = selection;
    if (m_selection)
        connect(m_selection, &KeyframeSelection::revisionChanged, this, [this] { update(); });
    update();
    emit selectionSourceChanged();
}

void KeyframeLanesItem::setTimeView(KeyframeTimeView *view)
{
    if (m_timeView == view)
        return;
    if (m_timeView)
        m_timeView->disconnect(this);
    m_timeView = view;
    if (m_timeView) {
        for (const auto signal : {&KeyframeTimeView::pxPerSecondChanged, &KeyframeTimeView::contentXChanged,
                                  &KeyframeTimeView::clipStartChanged, &KeyframeTimeView::clipDurationChanged})
            connect(m_timeView, signal, this, [this] { update(); }); // clazy:exclude=connect-non-signal (signal pointer from a loop variable)
    }
    update();
    emit timeViewSourceChanged();
}

QObject *KeyframeLanesItem::controller() const
{
    return m_controller;
}

void KeyframeLanesItem::setController(QObject *controller)
{
    KeyframeController *typed = qobject_cast<KeyframeController *>(controller);
    if (m_controller == typed)
        return;
    if (m_controller)
        m_controller->disconnect(this);
    m_controller = typed;
    if (m_controller)
        connect(m_controller, &KeyframeController::collisionsChanged, this, [this] { update(); });
    update();
    emit controllerSourceChanged();
}

void KeyframeLanesItem::setLaneStyle(ThemeGroupKeyframesLane *style)
{
    if (m_laneStyle == style)
        return;
    if (m_laneStyle)
        m_laneStyle->disconnect(this);
    m_laneStyle = style;
    if (m_laneStyle)
        connect(m_laneStyle, &ThemeGroupKeyframesLane::changed, this, [this] { update(); });
    emit styleChanged();
}

void KeyframeLanesItem::setDotStyle(ThemeGroupKeyframesKeyDot *style)
{
    if (m_dotStyle == style)
        return;
    if (m_dotStyle)
        m_dotStyle->disconnect(this);
    m_dotStyle = style;
    if (m_dotStyle)
        connect(m_dotStyle, &ThemeGroupKeyframesKeyDot::changed, this, [this] { update(); });
    emit styleChanged();
}

void KeyframeLanesItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    update();
}

void KeyframeLanesItem::reloadLanes()
{
    m_lanes.clear();
    if (!m_rows)
        return;
    const QList<drift::KeyframeRow> &rows = m_rows->list();
    m_lanes.reserve(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const drift::KeyframeRow &row = rows.at(i);
        Lane lane;
        lane.group = row.isGroup();
        lane.enabled = row.enabled;
        lane.keyProp = row.keyProp;
        for (const drift::KeyframeLaneDot &d : KeyframeRows::laneDots(rows, i)) {
            Dot dot;
            dot.seconds = d.seconds;
            dot.hold = d.hold;
            dot.refs = d.refs;
            lane.dots.append(dot);
        }
        m_lanes.append(lane);
    }
}

void KeyframeLanesItem::paint(QPainter *painter)
{
    const double w = width();
    const double h = height();
    if (w < 1 || h < 1 || m_rowHeight <= 0 || !m_laneStyle)
        return;
    painter->setRenderHint(QPainter::Antialiasing);

    const KeyframeDot::Style dotStyle = KeyframeDot::Style::fromTheme(m_dotStyle);
    m_tween.setDuration(m_animationDuration);
    const QColor groupBackground = m_laneStyle->groupBackground();
    QColor alt = m_laneStyle->backgroundAlt();
    alt.setAlphaF(m_laneStyle->opacityAlt());
    QColor hover = m_laneStyle->backgroundHover();
    hover.setAlphaF(m_laneStyle->opacityHover());
    QColor span = m_laneStyle->clipSpan();
    span.setAlphaF(m_laneStyle->opacityClipSpan());
    const QColor border = m_laneStyle->border();

    const double spanX0 = m_timeView ? m_timeView->xFor(m_timeView->clipStart()) : 0;
    const double spanX1 = m_timeView ? m_timeView->xFor(m_timeView->clipStart() + m_timeView->clipDuration()) : 0;
    const double spanLeft = std::max(0.0, spanX0);
    const double spanWidth = std::max(0.0, std::min(w, spanX1) - spanLeft);

    const int first = std::max(0, int(std::floor(m_contentY / m_rowHeight)));
    const int last = std::min(int(m_lanes.size()) - 1, int(std::floor((m_contentY + h) / m_rowHeight)));
    for (int i = first; i <= last; ++i) {
        const Lane &lane = m_lanes.at(i);
        const QRectF band(0, i * m_rowHeight - m_contentY, w, m_rowHeight);
        if (lane.group)
            painter->fillRect(band, groupBackground);
        else if (i % 2 == 1)
            painter->fillRect(band, alt);
        if (m_hoverRow == i)
            painter->fillRect(band, hover);
        if (!lane.group && spanWidth > 0)
            painter->fillRect(QRectF(spanLeft, band.top(), spanWidth, band.height()), span);
        painter->fillRect(QRectF(0, band.bottom() - m_borderWidth, w, m_borderWidth), border);
    }

    for (int i = first; i <= last; ++i) {
        const Lane &lane = m_lanes.at(i);
        const double cy = i * m_rowHeight - m_contentY + m_rowHeight / 2;
        const QColor fill = lane.group ? dotStyle.summary : (m_rows ? m_rows->colorFor(lane.keyProp) : QColor());
        for (const Dot &dot : lane.dots) {
            const double cx = m_timeView ? m_timeView->xFor(dot.seconds) : 0;
            if (cx <= -dotStyle.size || cx >= w + dotStyle.size)
                continue;
            KeyframeDot::State state;
            state.hold = dot.hold;
            state.disabled = !lane.group && !lane.enabled;
            state.selected = m_selection && !dot.refs.isEmpty()
                             && std::all_of(dot.refs.cbegin(), dot.refs.cend(), [this](const drift::KeyframeRef &r) {
                                    return m_selection->has(r.prop, r.seconds);
                                });
            state.collides = m_controller
                             && std::any_of(dot.refs.cbegin(), dot.refs.cend(), [this](const drift::KeyframeRef &r) {
                                    return m_controller->collides(r.prop, r.seconds);
                                });
            state.hovered = m_dotHoverRow == i && std::abs(m_dotHoverSeconds - dot.seconds) < KeyframeRows::kTimeEps;
            const QString key = QString::number(i) + QLatin1Char('@') + QString::number(qRound64(dot.seconds * 1e6));
            const qreal scale = m_tween.scaleFor(key, KeyframeDot::targetScale(dotStyle, state));
            KeyframeDot::paint(painter, QPointF(cx, cy), dotStyle, fill, state, scale);
        }
    }

    if (m_tween.finishPass() && !m_repaintScheduled) {
        m_repaintScheduled = true;
        QTimer::singleShot(16, this, [this] {
            m_repaintScheduled = false;
            update();
        });
    }
}

#include "moc_KeyframeLanesItem.cpp"
