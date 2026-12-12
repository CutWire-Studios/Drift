#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace drift {

// A named span of one source asset, marked in Source Lab. Independent of the asset's single
// non-destructive trim: an asset can hold many ranges.
struct SourceRange
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(double in READ inSeconds FINAL)
    Q_PROPERTY(double out READ outSeconds FINAL)
    Q_PROPERTY(int rating MEMBER rating FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString note MEMBER note FINAL)
public:
    QString id;
    TimeUs inUs = 0;
    TimeUs outUs = 0;
    // -1 reject, 0 none, 1 favorite.
    int rating = 0;
    QString name;
    QString note;

    double inSeconds() const { return usToSeconds(inUs); }
    double outSeconds() const { return usToSeconds(outUs); }
    bool operator==(const SourceRange &) const = default;
};
static_assert(std::is_aggregate_v<SourceRange>);

struct SourceMarker
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(double time READ timeSeconds FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString note MEMBER note FINAL)
public:
    QString id;
    TimeUs timeUs = 0;
    QString name;
    QString note;

    double timeSeconds() const { return usToSeconds(timeUs); }
    bool operator==(const SourceMarker &) const = default;
};
static_assert(std::is_aggregate_v<SourceMarker>);

// Defined in Transcript.cpp, which holds their Glaze meta until the project switch-over.
QJsonObject toJson(const SourceRange &range);
[[nodiscard]] Expected<SourceRange> sourceRangeFromJson(const QJsonObject &object);
QJsonObject toJson(const SourceMarker &marker);
[[nodiscard]] Expected<SourceMarker> sourceMarkerFromJson(const QJsonObject &object);

// Where source time `t` of a file lands in a render of [trimIn, ...) played at `speed`, clamped
// to the render's length.
inline TimeUs rebaseSourceTime(TimeUs t, TimeUs trimIn, double speed, TimeUs newDuration)
{
    const double rebased = static_cast<double>(t - trimIn) / (speed > 0.0 ? speed : 1.0);
    return std::clamp<TimeUs>(static_cast<TimeUs>(std::llround(rebased)), 0, newDuration);
}

// Ranges carried onto a render; those left empty once clamped (fully outside the kept span) are
// dropped.
inline QList<SourceRange> rebaseRanges(const QList<SourceRange> &ranges, TimeUs trimIn, double speed,
                                       TimeUs newDuration)
{
    QList<SourceRange> out;
    for (SourceRange range : ranges) {
        range.inUs = rebaseSourceTime(range.inUs, trimIn, speed, newDuration);
        range.outUs = rebaseSourceTime(range.outUs, trimIn, speed, newDuration);
        if (range.outUs > range.inUs)
            out.append(range);
    }
    return out;
}

// Markers outside the kept span are dropped rather than pinned to its ends.
inline QList<SourceMarker> rebaseMarkers(const QList<SourceMarker> &markers, TimeUs trimIn,
                                         double speed, TimeUs newDuration)
{
    QList<SourceMarker> out;
    for (SourceMarker marker : markers) {
        const double rebased =
            static_cast<double>(marker.timeUs - trimIn) / (speed > 0.0 ? speed : 1.0);
        if (rebased < 0.0 || rebased > static_cast<double>(newDuration))
            continue;
        marker.timeUs = rebaseSourceTime(marker.timeUs, trimIn, speed, newDuration);
        out.append(marker);
    }
    return out;
}

} // namespace drift
