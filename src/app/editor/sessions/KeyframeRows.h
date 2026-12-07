#pragma once

#include "app/editor/sessions/drift::KeyframePointView.h"
#include "app/editor/sessions/KeyframeViews.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

// The Keyframes panel's row tree and the maths on it: grouping, per-row key unions, lane dots,
// hit-testing and marquee collection. Pure data in, plain values out, so it needs no project.
namespace KeyframeRows {

constexpr double kTimeEps = 1e-4;

struct Options
{
    QString scaleLabel;
    bool sizeLinked = false;
    bool animatedOnly = false;
    QSet<QString> collapsed;
    double clipStart = 0;
    std::function<QList<drift::KeyframePointView>(const QString &)> keysFor;
};

struct Axis
{
    double pxPerSecond = 100;
    double contentX = 0;

    double xFor(double seconds) const { return seconds * pxPerSecond - contentX; }
    double secondsFor(double x) const { return (x + contentX) / pxPerSecond; }
};

// The lane or group under the pointer. `row` is -1 below the last lane; `hasDot` is false when
// the row has no key near the pointer, and then `seconds` is the time under the pointer.
struct Hit
{
    int row = -1;
    bool hasDot = false;
    drift::KeyframeLaneDot dot;
    QList<drift::KeyframeRef> refs;
    double seconds = 0;
};

double secondsOf(const drift::KeyframePointView &key);
drift::KeyframeRef makeRef(const QString &prop, double seconds);

QList<drift::KeyframeRow> build(const QList<drift::KeyframePropEntry> &entries, const Options &opts);
QList<drift::KeyframePointView> unionKeys(const QList<QList<drift::KeyframePointView>> &lists);

QList<drift::KeyframeRef> refsForRowAt(const drift::KeyframeRow &row, double seconds, double tolerance = kTimeEps);
QList<drift::KeyframeLaneDot> laneDots(const QList<drift::KeyframeRow> &rows, int index);
QList<double> allKeyTimes(const QList<drift::KeyframeRow> &rows);
// -1 when there is no such key.
double prevKeyTime(const QList<double> &times, double t);
double nextKeyTime(const QList<double> &times, double t);

Hit hitTest(const QList<drift::KeyframeRow> &rows, const Axis &axis, double x, double y, double contentY,
            double rowHeight, double slop);
QList<drift::KeyframeRef> marqueeRefs(const QList<drift::KeyframeRow> &rows, const Axis &axis, double x0, double x1,
                               double y0, double y1, double contentY, double rowHeight,
                               const QList<drift::KeyframeRef> &base);

} // namespace KeyframeRows
