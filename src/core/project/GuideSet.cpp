#include "core/project/sources/SourcesJson.h"
#include "core/tracking/TrackingJson.h"

#include <QDebug>
#include <QtGlobal>

namespace drift {

QString guideKindToString(GuideKind kind)
{
    return json::enumName(kind);
}

GuideKind guideKindFromString(const QString &kind)
{
    return json::enumFromName<GuideKind>(kind).value_or(GuideKind::Vertical);
}

namespace json::wire {

void guideItemFromWire(GuideItem &item, const GuideItemJson &in)
{
    item = GuideItem{};
    item.id = in.id;
    item.kind = in.kind;
    item.pos = qBound(0.0, in.pos.value_or(0.5), 1.0);
    item.left = qBound(0.0, in.left.value_or(0.0), 0.5);
    item.top = qBound(0.0, in.top.value_or(0.0), 0.5);
    item.right = qBound(0.0, in.right.value_or(0.0), 0.5);
    item.bottom = qBound(0.0, in.bottom.value_or(0.0), 0.5);
    item.aspectW = in.aspectW.value_or(16.0);
    item.aspectH = in.aspectH.value_or(9.0);
    if (item.aspectW <= 0 || item.aspectH <= 0) {
        item.aspectW = 16;
        item.aspectH = 9;
    }
    const QColor color(in.color);
    item.color = color.isValid() ? color : QColor(Qt::white);
    item.opacity = qBound(0.0, in.opacity, 1.0);
    item.locked = in.locked.value_or(false);
}

GuideItemJson guideItemToWire(const GuideItem &item)
{
    GuideItemJson out;
    out.id = item.id;
    out.kind = item.kind;
    out.color = item.color.name(QColor::HexRgb);
    out.opacity = item.opacity;
    if (item.locked)
        out.locked = true;
    switch (item.kind) {
    case GuideKind::Horizontal:
    case GuideKind::Vertical:
        out.pos = item.pos;
        break;
    case GuideKind::Rect:
        out.left = item.left;
        out.top = item.top;
        out.right = item.right;
        out.bottom = item.bottom;
        break;
    case GuideKind::Aspect:
        out.aspectW = item.aspectW;
        out.aspectH = item.aspectH;
        break;
    }
    return out;
}

} // namespace json::wire

QJsonObject guideSetToJson(const GuideSet &set)
{
    return QJsonDocument::fromJson(json::write(set)).object();
}

Expected<GuideSet> guideSetFromJson(const QJsonObject &object)
{
    if (object.isEmpty())
        return GuideSet{};
    Expected<GuideSet> set = json::readGeneric<GuideSet>(json::toGeneric(object));
    if (!set)
        qWarning().noquote() << "Unreadable guide set:" << set.error();
    return set;
}

QString motionTrackerKindToString(MotionTracker::Kind kind)
{
    return json::enumName(kind);
}

MotionTracker::Kind motionTrackerKindFromString(const QString &kind)
{
    return json::enumFromName<MotionTracker::Kind>(kind).value_or(MotionTracker::Kind::Point);
}

QString motionTrackerSolveToString(MotionTracker::Solve solve)
{
    return json::enumName(solve);
}

MotionTracker::Solve motionTrackerSolveFromString(const QString &solve)
{
    return json::enumFromName<MotionTracker::Solve>(solve).value_or(MotionTracker::Solve::Translate);
}

QString trackerTargetModeToString(TrackerTarget::Mode mode)
{
    return json::enumName(mode);
}

TrackerTarget::Mode trackerTargetModeFromString(const QString &mode)
{
    return json::enumFromName<TrackerTarget::Mode>(mode).value_or(TrackerTarget::Mode::Mask);
}

QJsonObject toJson(const MotionTracker &tracker)
{
    return QJsonDocument::fromJson(json::write(tracker)).object();
}

Expected<MotionTracker> motionTrackerFromJson(const QJsonObject &object)
{
    if (object.isEmpty())
        return MotionTracker{};
    Expected<MotionTracker> tracker = json::readGeneric<MotionTracker>(json::toGeneric(object));
    if (!tracker)
        qWarning().noquote() << "Unreadable motion tracker:" << tracker.error();
    return tracker;
}

// Opacities match Theme.guideMedium (0x80) and Theme.guideWeak (0x66), which drew these before.
static constexpr double kMedium = 128.0 / 255.0;
static constexpr double kWeak = 102.0 / 255.0;

static GuideItem line(const char *id, GuideKind kind, double pos)
{
    GuideItem item;
    item.id = QString::fromLatin1(id);
    item.kind = kind;
    item.pos = pos;
    item.opacity = kMedium;
    return item;
}

static GuideItem inset(const char *id, double amount, double opacity)
{
    GuideItem item;
    item.id = QString::fromLatin1(id);
    item.kind = GuideKind::Rect;
    item.left = item.top = item.right = item.bottom = amount;
    item.opacity = opacity;
    return item;
}

static GuideItem frame(const char *id, double w, double h)
{
    GuideItem item;
    item.id = QString::fromLatin1(id);
    item.kind = GuideKind::Aspect;
    item.aspectW = w;
    item.aspectH = h;
    item.opacity = kMedium;
    return item;
}

const QList<GuideSet> &builtInGuideSets()
{
    static const QList<GuideSet> sets = {
        {QStringLiteral("thirds"), QT_TRANSLATE_NOOP("GuideSet", "Rule of thirds"), true,
         {line("v1", GuideKind::Vertical, 1.0 / 3), line("v2", GuideKind::Vertical, 2.0 / 3),
          line("h1", GuideKind::Horizontal, 1.0 / 3), line("h2", GuideKind::Horizontal, 2.0 / 3)}},
        {QStringLiteral("crosshair"), QT_TRANSLATE_NOOP("GuideSet", "Center cross"), true,
         {line("v", GuideKind::Vertical, 0.5), line("h", GuideKind::Horizontal, 0.5)}},
        {QStringLiteral("safe"), QT_TRANSLATE_NOOP("GuideSet", "Safe margins"), true,
         {inset("inner", 0.05, kMedium), inset("outer", 0.025, kWeak)}},
        {QStringLiteral("aspect-9x16"), QT_TRANSLATE_NOOP("GuideSet", "9:16 frame"), true,
         {frame("frame", 9, 16)}},
        {QStringLiteral("aspect-4x5"), QT_TRANSLATE_NOOP("GuideSet", "4:5 frame"), true,
         {frame("frame", 4, 5)}},
        {QStringLiteral("aspect-1x1"), QT_TRANSLATE_NOOP("GuideSet", "1:1 frame"), true,
         {frame("frame", 1, 1)}},
    };
    return sets;
}

} // namespace drift
