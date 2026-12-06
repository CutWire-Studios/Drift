#pragma once

#include <QColor>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// Per-panel state every track's clip renderer reads: the viewport, the zoom, the theme, and the
// panel's live gesture mirrors (a multi-clip move, a linked trim, an effect drag).
//
// One of these per timeline panel, bound once to the panel's own properties. The per-clip QML
// delegates each held a dozen bindings to the same values, which on a scroll or a zoom meant
// re-evaluating all of them for every clip in the project; here a change is one signal per track.
class TimelineViewState : public QObject
{
    Q_OBJECT

    Q_PROPERTY(double viewX READ viewX WRITE setViewX NOTIFY viewChanged FINAL)
    Q_PROPERTY(double viewW READ viewW WRITE setViewW NOTIFY viewChanged FINAL)
    Q_PROPERTY(double pxPerSecond READ pxPerSecond WRITE setPxPerSecond NOTIFY viewChanged FINAL)
    Q_PROPERTY(bool touchMode READ touchMode WRITE setTouchMode NOTIFY viewChanged FINAL)
    Q_PROPERTY(bool multiSelectActive MEMBER m_multiSelectActive NOTIFY gestureChanged FINAL)
    Q_PROPERTY(double totalTracksHeight MEMBER m_totalTracksHeight NOTIFY gestureChanged FINAL)

    Q_PROPERTY(bool moveFollowActive MEMBER m_moveFollowActive NOTIFY gestureChanged FINAL)
    Q_PROPERTY(int moveLeaderTrack MEMBER m_moveLeaderTrack NOTIFY gestureChanged FINAL)
    Q_PROPERTY(int moveLeaderClip MEMBER m_moveLeaderClip NOTIFY gestureChanged FINAL)
    // Written on every move of a drag. Only tracks holding a follower need to redraw for them, so
    // they notify separately from the rest of the gesture state.
    Q_PROPERTY(double moveFollowDeltaX MEMBER m_moveFollowDeltaX NOTIFY moveFollowChanged FINAL)
    Q_PROPERTY(double moveFollowDeltaY MEMBER m_moveFollowDeltaY NOTIFY moveFollowChanged FINAL)

    Q_PROPERTY(bool trimFollowActive MEMBER m_trimFollowActive NOTIFY gestureChanged FINAL)
    Q_PROPERTY(QString trimFollowLinkId MEMBER m_trimFollowLinkId NOTIFY gestureChanged FINAL)
    Q_PROPERTY(QString trimFollowClipId MEMBER m_trimFollowClipId NOTIFY gestureChanged FINAL)
    // Same for the linked trim: per move, and only the partner's track cares.
    Q_PROPERTY(double trimFollowStart MEMBER m_trimFollowStart NOTIFY trimFollowChanged FINAL)
    Q_PROPERTY(double trimFollowDuration MEMBER m_trimFollowDuration NOTIFY trimFollowChanged FINAL)
    Q_PROPERTY(double trimFollowIn MEMBER m_trimFollowIn NOTIFY trimFollowChanged FINAL)
    Q_PROPERTY(double trimFollowOut MEMBER m_trimFollowOut NOTIFY trimFollowChanged FINAL)
    // The clips a rippling trim will push along, and by how much, while the drag is live.
    Q_PROPERTY(QStringList rippleShiftIds READ rippleShiftIdList WRITE setRippleShiftIds NOTIFY trimFollowChanged FINAL)
    Q_PROPERTY(double rippleShiftDelta MEMBER m_rippleShiftDelta NOTIFY trimFollowChanged FINAL)

    Q_PROPERTY(int effectDropTrack MEMBER m_effectDropTrack NOTIFY gestureChanged FINAL)
    Q_PROPERTY(int effectDropClip MEMBER m_effectDropClip NOTIFY gestureChanged FINAL)

    // Theme values, as one value so the panel can hand over the lot in one binding.
    Q_PROPERTY(Style style READ style WRITE setStyle NOTIFY styleChanged FINAL)

public:
    struct Style
    {
        Q_GADGET
        Q_PROPERTY(QColor clipVideo MEMBER clipVideo FINAL)
        Q_PROPERTY(QColor clipAudio MEMBER clipAudio FINAL)
        Q_PROPERTY(QColor clipText MEMBER clipText FINAL)
        Q_PROPERTY(QColor clipSubtitle MEMBER clipSubtitle FINAL)
        Q_PROPERTY(QColor clipGraphic MEMBER clipGraphic FINAL)
        Q_PROPERTY(QColor clipEffect MEMBER clipEffect FINAL)
        Q_PROPERTY(QColor clipComposite MEMBER clipComposite FINAL)
        Q_PROPERTY(QColor adjustmentVideo MEMBER adjustmentVideo FINAL)
        Q_PROPERTY(QColor adjustmentAudio MEMBER adjustmentAudio FINAL)
        Q_PROPERTY(QColor adjustmentMask MEMBER adjustmentMask FINAL)
        Q_PROPERTY(QColor adjustmentTransform MEMBER adjustmentTransform FINAL)
        Q_PROPERTY(QColor primary MEMBER primary FINAL)
        Q_PROPERTY(QColor scrim MEMBER scrim FINAL)
        Q_PROPERTY(QColor proxyBand MEMBER proxyBand FINAL)
        Q_PROPERTY(QColor onMedia MEMBER onMedia FINAL)
        Q_PROPERTY(QColor waveform MEMBER waveform FINAL)
        Q_PROPERTY(QColor mutedForeground MEMBER mutedForeground FINAL)
        Q_PROPERTY(QColor panelBorder MEMBER panelBorder FINAL)
        Q_PROPERTY(QColor proxyPill MEMBER proxyPill FINAL)
        Q_PROPERTY(QColor proxyPillForeground MEMBER proxyPillForeground FINAL)
        Q_PROPERTY(QColor editFriendlyPill MEMBER editFriendlyPill FINAL)
        Q_PROPERTY(QColor editFriendlyPillForeground MEMBER editFriendlyPillForeground FINAL)
        Q_PROPERTY(QColor warning MEMBER warning FINAL)
        Q_PROPERTY(QColor missing MEMBER missing FINAL)
        Q_PROPERTY(QColor loopMarker MEMBER loopMarker FINAL)
        Q_PROPERTY(QColor disabledScrim MEMBER disabledScrim FINAL)
        Q_PROPERTY(QColor disabledStripe MEMBER disabledStripe FINAL)
        Q_PROPERTY(QColor gapOutline MEMBER gapOutline FINAL)
        Q_PROPERTY(QColor keyframeMarker MEMBER keyframeMarker FINAL)
        Q_PROPERTY(QColor keyframeMarkerRim MEMBER keyframeMarkerRim FINAL)
        Q_PROPERTY(QColor waveformBarBackground MEMBER waveformBarBackground FINAL)
        Q_PROPERTY(QColor fadeFill MEMBER fadeFill FINAL)
        Q_PROPERTY(QColor fadeStroke MEMBER fadeStroke FINAL)
        Q_PROPERTY(double disabledChipForegroundOpacity MEMBER disabledChipForegroundOpacity FINAL)
        Q_PROPERTY(double clipEdgeOpacity MEMBER clipEdgeOpacity FINAL)
        Q_PROPERTY(double effectDropTintOpacity MEMBER effectDropTintOpacity FINAL)
        Q_PROPERTY(double rippleTintOpacity MEMBER rippleTintOpacity FINAL)
        Q_PROPERTY(double rippleOutlineOpacity MEMBER rippleOutlineOpacity FINAL)
        Q_PROPERTY(double waveformDividerOpacity MEMBER waveformDividerOpacity FINAL)
        Q_PROPERTY(double clipEdgeWidth MEMBER clipEdgeWidth FINAL)
        Q_PROPERTY(double rippleOutlineWidth MEMBER rippleOutlineWidth FINAL)
        Q_PROPERTY(double fadeStrokeWidth MEMBER fadeStrokeWidth FINAL)
        Q_PROPERTY(QString fontFamily MEMBER fontFamily FINAL)
        Q_PROPERTY(double fontSizeTiny MEMBER fontSizeTiny FINAL)
        Q_PROPERTY(double fontSizeXs MEMBER fontSizeXs FINAL)
        Q_PROPERTY(double radiusSm MEMBER radiusSm FINAL)
        Q_PROPERTY(double radiusXs MEMBER radiusXs FINAL)
        Q_PROPERTY(double ringWidth MEMBER ringWidth FINAL)
        Q_PROPERTY(double borderWidthFocus MEMBER borderWidthFocus FINAL)
        Q_PROPERTY(double headerBandHeight MEMBER headerBandHeight FINAL)
        Q_PROPERTY(double clipMinWidth MEMBER clipMinWidth FINAL)
        Q_PROPERTY(double iconSizeSm MEMBER iconSizeSm FINAL)
        Q_PROPERTY(double spacingLg MEMBER spacingLg FINAL)
        Q_PROPERTY(double spacingMd MEMBER spacingMd FINAL)
        Q_PROPERTY(double edgeMarginDesktop MEMBER edgeMarginDesktop FINAL)
        Q_PROPERTY(double edgeMarginTouch MEMBER edgeMarginTouch FINAL)
        Q_PROPERTY(double clipControlsMinWidth MEMBER clipControlsMinWidth FINAL)
        Q_PROPERTY(double trimHotspotExtraDesktop MEMBER trimHotspotExtraDesktop FINAL)
        Q_PROPERTY(double trimHotspotExtraTouch MEMBER trimHotspotExtraTouch FINAL)
        Q_PROPERTY(QString proxyLabel MEMBER proxyLabel FINAL)
        Q_PROPERTY(QString proxyTooltip MEMBER proxyTooltip FINAL)
        Q_PROPERTY(QString editFriendlyLabel MEMBER editFriendlyLabel FINAL)
        Q_PROPERTY(QString editFriendlyTooltip MEMBER editFriendlyTooltip FINAL)
        Q_PROPERTY(QString vfrTooltip MEMBER vfrTooltip FINAL)
        Q_PROPERTY(QString missingTooltip MEMBER missingTooltip FINAL)
        Q_PROPERTY(QString spanToolTip MEMBER spanToolTip FINAL)
        Q_PROPERTY(QString keyframeToolTip MEMBER keyframeToolTip FINAL)
    public:
        QColor clipVideo{"#2b2b2b"};
        QColor clipAudio{"#8F5DBA"};
        QColor clipText{"#5DBAA0"};
        QColor clipSubtitle{"#4A9FD4"};
        QColor clipGraphic{"#BA5D7A"};
        QColor clipEffect{"#5d93ba"};
        QColor clipComposite{"#BA8F5D"};
        QColor adjustmentVideo{"#5d93ba"};
        QColor adjustmentAudio{"#9B6BC9"};
        QColor adjustmentMask{"#BA9B5D"};
        QColor adjustmentTransform{"#8FBA5D"};
        QColor primary{"#F8B81C"};
        QColor scrim{0, 0, 0, 102};
        QColor proxyBand{0x17, 0x4A, 0x36, 0xD9};
        QColor onMedia{Qt::white};
        QColor waveform{255, 255, 255, 179};
        QColor mutedForeground{Qt::gray};
        QColor panelBorder{Qt::darkGray};
        QColor proxyPill{"#3DBE8B"};
        QColor proxyPillForeground{"#06261A"};
        QColor editFriendlyPill{"#5AA9E6"};
        QColor editFriendlyPillForeground{"#06203A"};
        QColor warning{"#f97316"};
        // The only colour here that a theme had been able to leave unset; an unset QColor reports
        // alpha 255 and channel 0, so the missing-media badge drew opaque black rather than simply
        // not drawing. Defaults to $palette.destructive, like the themes supply.
        QColor missing{"#e91616"};
        QColor loopMarker{255, 255, 255, 128};
        QColor disabledScrim{32, 32, 32, 153};
        QColor disabledStripe{255, 255, 255, 71};
        QColor gapOutline{255, 255, 255, 56};
        QColor keyframeMarker{Qt::white};
        QColor keyframeMarkerRim{0, 0, 0, 170};
        QColor waveformBarBackground{0, 0, 0, 89};
        QColor fadeFill{0, 0, 0, 97};
        QColor fadeStroke{255, 255, 255, 230};
        double disabledChipForegroundOpacity = 0.55;
        double clipEdgeOpacity = 0.7255;
        double effectDropTintOpacity = 0.28;
        double rippleTintOpacity = 0.2;
        double rippleOutlineOpacity = 0.9;
        double waveformDividerOpacity = 0.5;
        double clipEdgeWidth = 1.25;
        double rippleOutlineWidth = 1.5;
        double fadeStrokeWidth = 1.5;
        QString fontFamily;
        double fontSizeTiny = 9.6;
        double fontSizeXs = 11.52;
        double radiusSm = 5.6;
        double radiusXs = 3.0;
        double ringWidth = 1.5;
        double borderWidthFocus = 2.0;
        double headerBandHeight = 20.0;
        double clipMinWidth = 2.0;
        double iconSizeSm = 12.0;
        double spacingLg = 8.0;
        double spacingMd = 6.0;
        double edgeMarginDesktop = 14.0;
        double edgeMarginTouch = 22.0;
        double clipControlsMinWidth = 28.0;
        double trimHotspotExtraDesktop = 10.0;
        double trimHotspotExtraTouch = 14.0;
        QString proxyLabel;
        QString proxyTooltip;
        QString editFriendlyLabel;
        QString editFriendlyTooltip;
        QString vfrTooltip;
        QString missingTooltip;
        // Hovering a transform clip: what it does to the tracks under it.
        QString spanToolTip;
        // Hovering a keyframe marker on a clip. Empty leaves the markers untipped, which is
        // what the touch timeline wants: no pointer to hover with, no right-click to advertise.
        QString keyframeToolTip;
        bool operator==(const Style &) const = default;
    };

    explicit TimelineViewState(QObject *parent = nullptr);

    double viewX() const { return m_viewX; }
    void setViewX(double x);
    double viewW() const { return m_viewW; }
    void setViewW(double w);
    double pxPerSecond() const { return m_pxPerSecond; }
    void setPxPerSecond(double pps);
    bool touchMode() const { return m_touchMode; }
    void setTouchMode(bool touch);

    const Style &style() const { return m_style; }
    void setStyle(const Style &style);
    const Style &styleValues() const { return m_style; }

    bool multiSelectActive() const { return m_multiSelectActive; }
    double totalTracksHeight() const { return m_totalTracksHeight; }
    bool moveFollowActive() const { return m_moveFollowActive; }
    int moveLeaderTrack() const { return m_moveLeaderTrack; }
    int moveLeaderClip() const { return m_moveLeaderClip; }
    double moveFollowDeltaX() const { return m_moveFollowDeltaX; }
    double moveFollowDeltaY() const { return m_moveFollowDeltaY; }
    bool trimFollowActive() const { return m_trimFollowActive; }
    const QString &trimFollowLinkId() const { return m_trimFollowLinkId; }
    const QString &trimFollowClipId() const { return m_trimFollowClipId; }
    double trimFollowStart() const { return m_trimFollowStart; }
    double trimFollowDuration() const { return m_trimFollowDuration; }
    double trimFollowIn() const { return m_trimFollowIn; }
    double trimFollowOut() const { return m_trimFollowOut; }
    QStringList rippleShiftIdList() const { return QStringList(m_rippleShiftIds.cbegin(), m_rippleShiftIds.cend()); }
    void setRippleShiftIds(const QStringList &ids)
    {
        QSet<QString> next(ids.cbegin(), ids.cend());
        if (next == m_rippleShiftIds)
            return;
        m_rippleShiftIds = std::move(next);
        emit trimFollowChanged();
    }
    const QSet<QString> &rippleShiftIds() const { return m_rippleShiftIds; }
    double rippleShiftDelta() const { return m_rippleShiftDelta; }
    int effectDropTrack() const { return m_effectDropTrack; }
    int effectDropClip() const { return m_effectDropClip; }

signals:
    void viewChanged();
    void gestureChanged();
    void moveFollowChanged();
    void trimFollowChanged();
    void styleChanged();

private:
    double m_viewX = 0.0;
    double m_viewW = 0.0;
    double m_pxPerSecond = 100.0;
    bool m_touchMode = false;
    bool m_multiSelectActive = false;
    double m_totalTracksHeight = 0.0;
    bool m_moveFollowActive = false;
    int m_moveLeaderTrack = -1;
    int m_moveLeaderClip = -1;
    double m_moveFollowDeltaX = 0.0;
    double m_moveFollowDeltaY = 0.0;
    bool m_trimFollowActive = false;
    QString m_trimFollowLinkId;
    QString m_trimFollowClipId;
    double m_trimFollowStart = 0.0;
    double m_trimFollowDuration = 0.0;
    double m_trimFollowIn = 0.0;
    double m_trimFollowOut = 0.0;
    QSet<QString> m_rippleShiftIds;
    double m_rippleShiftDelta = 0.0;
    int m_effectDropTrack = -1;
    int m_effectDropClip = -1;
    Style m_style;
};
