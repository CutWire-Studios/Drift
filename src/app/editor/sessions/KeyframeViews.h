#pragma once

#include "app/editor/sessions/KeyframePointView.h"

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

namespace drift {

// Entries in place of maps keyed by group or property: QML reads them through the typed lookups on
// KeyframeRowsModel (isCollapsed, colorFor), never by key.
struct KeyframeCollapse
{
    Q_GADGET
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(bool collapsed MEMBER collapsed FINAL)
public:
    QString group;
    bool collapsed = false;
    bool operator==(const KeyframeCollapse &) const = default;
};

struct KeyframeLaneColor
{
    Q_GADGET
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QColor color MEMBER color FINAL)
public:
    QString prop;
    QColor color;
    bool operator==(const KeyframeLaneColor &) const = default;
};

// A key addressed by its property and timeline time: what the Keyframes panel selects and the
// KeyframeController ops take. Two refs are the same key when they share a property and round to
// the same microsecond. `dv` is the value offset of a key being dragged; 0 for a key only addressed.
struct KeyframeRef
{
    Q_GADGET
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(double dv MEMBER dv FINAL)
public:
    QString prop;
    double seconds = 0;
    double dv = 0;
    bool operator==(const KeyframeRef &) const = default;
};

// The scale a clip had when a scale drag began.
struct KeyframeScale
{
    Q_GADGET
    Q_PROPERTY(double scaleX MEMBER scaleX FINAL)
    Q_PROPERTY(double scaleY MEMBER scaleY FINAL)
public:
    double scaleX = 1.0;
    double scaleY = 1.0;
    bool operator==(const KeyframeScale &) const = default;
};

// The first and last time a selection covers. `present` is false when nothing is selected.
struct KeyframeSpan
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(bool present MEMBER present FINAL)
public:
    double start = 0;
    double end = 0;
    bool present = false;
    bool operator==(const KeyframeSpan &) const = default;
};

// The value range a property's curve is drawn in.
struct KeyframeRange
{
    Q_GADGET
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
public:
    double min = 0;
    double max = 0;
    bool operator==(const KeyframeRange &) const = default;
};

// A key one lane draws, and the refs it stands for (a group lane merges its children's keys).
struct KeyframeLaneDot
{
    Q_GADGET
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(QList<drift::KeyframeRef> refs MEMBER refs FINAL)
    Q_PROPERTY(bool hold MEMBER hold FINAL)
public:
    double seconds = 0;
    QList<KeyframeRef> refs;
    bool hold = false;
    bool operator==(const KeyframeLaneDot &) const = default;
};

// What the pointer was over when the Keyframes surface asks for its context menu. `hasDot` is
// false when the press was not on a key, and then `dot` is empty.
struct KeyframeHitInfo
{
    Q_GADGET
    Q_PROPERTY(int row MEMBER row FINAL)
    Q_PROPERTY(bool hasDot MEMBER hasDot FINAL)
    Q_PROPERTY(drift::KeyframeLaneDot dot MEMBER dot FINAL)
    Q_PROPERTY(QList<drift::KeyframeRef> refs MEMBER refs FINAL)
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(double value MEMBER value FINAL)
    Q_PROPERTY(int entryIndex MEMBER entryIndex FINAL)
    Q_PROPERTY(QString track MEMBER track FINAL)
public:
    int row = -1;
    bool hasDot = false;
    KeyframeLaneDot dot;
    QList<KeyframeRef> refs;
    double seconds = 0;
    double value = 0;
    int entryIndex = -1;
    QString track;
    bool operator==(const KeyframeHitInfo &) const = default;
};

// One animatable property of a clip as KeyframeController::animatableProperties lists it: a
// property row of the Keyframes panel before its keys are filled in.
struct KeyframePropEntry
{
    Q_GADGET
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QString groupLabel MEMBER groupLabel FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QStringList tracks MEMBER tracks FINAL)
    Q_PROPERTY(QString keyProp MEMBER keyProp FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(bool hasRange MEMBER hasRange FINAL)
    Q_PROPERTY(int decimals MEMBER decimals FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(double base MEMBER base FINAL)
    Q_PROPERTY(bool animated MEMBER animated FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
public:
    QString prop;
    QString label;
    QString group;
    QString groupLabel;
    QString kind;
    QStringList tracks;
    QString keyProp;
    double min = 0;
    double max = 0;
    bool hasRange = false;
    int decimals = 2;
    double step = 0;
    double base = 0;
    bool animated = false;
    bool enabled = true;
    bool operator==(const KeyframePropEntry &) const = default;
};

// The keys of one track of a row.
struct KeyframeTrackKeys
{
    QString track;
    QList<KeyframePointView> keys;
    bool operator==(const KeyframeTrackKeys &) const = default;
};

// One row of the Keyframes panel: a group header (type "group"), a property lane (type "prop"),
// or the combined width/height lane (type "scale"). Every row carries the same fields; the ones a
// row type does not use keep their defaults (a group has `count`, `collapsed` and its children; a
// lane has its keys). A default row is empty: the emptiness test is `type !== ""`.
struct KeyframeRow
{
    Q_GADGET
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString groupLabel MEMBER groupLabel FINAL)
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QString keyProp MEMBER keyProp FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QStringList tracks MEMBER tracks FINAL)
    Q_PROPERTY(bool animated MEMBER animated FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(bool hasRange MEMBER hasRange FINAL)
    Q_PROPERTY(int decimals MEMBER decimals FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(double base MEMBER base FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(bool collapsed MEMBER collapsed FINAL)
    Q_PROPERTY(QList<drift::KeyframePointView> keys MEMBER keys FINAL)
public:
    QString type;
    QString group;
    QString label;
    QString groupLabel;
    QString prop;
    QString keyProp;
    QString kind;
    QStringList tracks;
    bool animated = false;
    bool enabled = true;
    double min = 0;
    double max = 0;
    bool hasRange = false;
    int decimals = 2;
    double step = 0;
    double base = 0;
    int count = 0;
    bool collapsed = false;
    QList<KeyframePointView> keys;
    // C++ only: a group's rows, and a lane's keys per track.
    QList<KeyframeRow> children;
    QList<KeyframeTrackKeys> trackKeys;
    bool operator==(const KeyframeRow &) const;

    bool isGroup() const { return type == QLatin1String("group"); }
    QString rowKey() const
    {
        return isGroup() ? QStringLiteral("g:") + group : QStringLiteral("p:") + group + QLatin1Char(':') + prop;
    }
};

// Defaulted out of line: `children` is a QList<KeyframeRow>, and comparing that needs KeyframeRow
// to be complete, which it is not while the class body is still open. Q_GADGET registers the
// metatype, which instantiates the comparison, so an in-class default fails to compile.
inline bool KeyframeRow::operator==(const KeyframeRow &) const = default;

// One curve of the Keyframes curve view: a keyed track with its colour and the value range its axis
// is drawn in (`valueMin`..`valueMax`; `ownMin`..`ownMax` is its own fitted range). A series QML
// hands in (KeyframeCurvesModel::externalSeries) may leave `rowProp` empty for "same as prop".
struct KeyframeCurveSeries
{
    Q_GADGET
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(QString rowProp MEMBER rowProp FINAL)
    Q_PROPERTY(int rowIndex MEMBER rowIndex FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QColor color MEMBER color FINAL)
    Q_PROPERTY(QList<drift::KeyframePointView> points MEMBER points FINAL)
    Q_PROPERTY(double baseValue MEMBER baseValue FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(bool shown MEMBER shown FINAL)
    Q_PROPERTY(double ownMin MEMBER ownMin FINAL)
    Q_PROPERTY(double ownMax MEMBER ownMax FINAL)
    Q_PROPERTY(double valueMin MEMBER valueMin FINAL)
    Q_PROPERTY(double valueMax MEMBER valueMax FINAL)
    Q_PROPERTY(bool fixedRange MEMBER fixedRange FINAL)
public:
    QString prop;
    QString rowProp;
    int rowIndex = -1;
    QString label;
    QColor color;
    QList<KeyframePointView> points;
    double baseValue = 0;
    bool enabled = true;
    bool shown = true;
    double ownMin = 0;
    double ownMax = 1;
    double valueMin = 0;
    double valueMax = 1;
    bool fixedRange = false;
    bool operator==(const KeyframeCurveSeries &) const = default;
};

// A horizontal grid line of the curve view, at `frac` of the graph height from the bottom.
struct KeyframeGridTick
{
    Q_GADGET
    Q_PROPERTY(double frac MEMBER frac FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
public:
    double frac = 0;
    QString text;
    bool operator==(const KeyframeGridTick &) const = default;
};

// The value range the curve view's labels show, and their colour when it follows a curve
// (`hasColor` false: the theme's label colour).
struct KeyframeLabelRange
{
    Q_GADGET
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(bool labelled MEMBER labelled FINAL)
    Q_PROPERTY(bool hasColor MEMBER hasColor FINAL)
    Q_PROPERTY(QColor color MEMBER color FINAL)
public:
    double min = 0;
    double max = 1;
    bool labelled = false;
    bool hasColor = false;
    QColor color;
    bool operator==(const KeyframeLabelRange &) const = default;
};

} // namespace drift
