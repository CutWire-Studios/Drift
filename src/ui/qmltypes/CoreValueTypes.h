#pragma once

#include <QtQml/qqmlregistration.h>

#include "core/project/media/SourceLab.h"
#include "core/animation/SpeedCurve.h"
#include "core/project/GuideSet.h"
#include "core/project/Project.h"
#include "core/project/BinFolder.h"
#include "core/interchange/subtitles/SubtitleParse.h"

// QML value-type names for gadgets declared in driftcore. Core stays free of QML: the gadget lives
// in its core header and gets a QML_FOREIGN wrapper here, in the drift module, which reads core's
// extracted metatypes. Wrapper form:
//
//     struct GuideItemQml { Q_GADGET QML_FOREIGN(drift::GuideItem) QML_VALUE_TYPE(guideItem) };
//
// plus QML_STRUCTURED_VALUE when QML constructs the value (a setter argument, a preview fixture).
//
// Rules for a gadget in a core header:
// - include only QtCore (<QtCore/qobjectdefs.h> is enough for Q_GADGET);
// - write Q_GADGET, then the Q_PROPERTY lines (each FINAL), then `public:` before the members:
//   Q_GADGET ends in `private:`, so without it the struct stops being an aggregate;
// - give it `bool operator==(const T &) const = default;` (moc needs it for a QList<T> MEMBER);
// - where a .cpp aggregate-initialises the struct, add static_assert(std::is_aggregate_v<T>) there.

struct SourceRangeQml
{
    Q_GADGET
    QML_FOREIGN(drift::SourceRange)
    QML_VALUE_TYPE(sourceRange)
};

struct SourceMarkerQml
{
    Q_GADGET
    QML_FOREIGN(drift::SourceMarker)
    QML_VALUE_TYPE(sourceMarker)
};

struct SpeedPointQml
{
    Q_GADGET
    QML_FOREIGN(drift::SpeedPoint)
    QML_VALUE_TYPE(speedPoint)
    QML_STRUCTURED_VALUE
};

struct GuideItemQml
{
    Q_GADGET
    QML_FOREIGN(drift::GuideItem)
    QML_VALUE_TYPE(guideItem)
    QML_STRUCTURED_VALUE
};

struct BinFolderQml
{
    Q_GADGET
    QML_FOREIGN(drift::BinFolder)
    QML_VALUE_TYPE(binFolder)
};

struct SubtitleParseErrorQml
{
    Q_GADGET
    QML_FOREIGN(drift::SubtitleParseError)
    QML_VALUE_TYPE(subtitleParseError)
};

struct SubtitleParseResultQml
{
    Q_GADGET
    QML_FOREIGN(drift::SubtitleParseResult)
    QML_VALUE_TYPE(subtitleParseResult)
};

struct BookmarkQml
{
    Q_GADGET
    QML_FOREIGN(drift::Bookmark)
    QML_VALUE_TYPE(bookmark)
};
