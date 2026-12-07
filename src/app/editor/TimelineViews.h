#pragma once

#include "app/editor/EffectCatalogViews.h"
#include "app/editor/EffectViews.h"

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

// The timeline-level views AppController hands QML and MCP: transitions and the transition
// catalog. Each mirrors the map its producer used to build; where that map left a key out, the
// MCP serializer next to the producer (transitionViewToVariant) leaves it out too.

// Whether each side of a cut has media past it; without it, that side dips instead of
// crossfading. `known` is false when the two clips overlap or the window could not be placed,
// where the old map was empty: MCP then writes {}.
struct TransitionHandles
{
    Q_GADGET
    Q_PROPERTY(bool known MEMBER known FINAL)
    Q_PROPERTY(bool out MEMBER handleOut FINAL)
    Q_PROPERTY(bool in MEMBER handleIn FINAL)
public:
    bool known = false;
    bool handleOut = false;
    bool handleIn = false;
    bool operator==(const TransitionHandles &) const = default;
};

// One transition of a track, with the window it occupies on the timeline (start/end are 0 when
// the window cannot be placed). An empty id means no transition. `params` are the package's
// parameters with their current values; MCP reports only key, label, min, max, default,
// isBoolean, type and value for each.
struct TransitionView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString fromClipId MEMBER fromClipId FINAL)
    Q_PROPERTY(QString toClipId MEMBER toClipId FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(bool overlapping MEMBER overlapping FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<EffectParamRow> params MEMBER params FINAL)
    Q_PROPERTY(QString easingCurve MEMBER easingCurve FINAL)
    Q_PROPERTY(QList<double> easingHandles MEMBER easingHandles FINAL)
    Q_PROPERTY(bool audioOnly MEMBER audioOnly FINAL)
    Q_PROPERTY(QString audioCurve MEMBER audioCurve FINAL)
    Q_PROPERTY(TransitionHandles handles MEMBER handles FINAL)
public:
    QString id;
    QString fromClipId;
    QString toClipId;
    QString kind;
    double duration = 0.0;
    double start = 0.0;
    double end = 0.0;
    bool overlapping = false;
    QString label;
    QList<EffectParamRow> params;
    QString easingCurve;
    QList<double> easingHandles;
    bool audioOnly = false;
    QString audioCurve;
    TransitionHandles handles;
    bool operator==(const TransitionView &) const = default;
};

// A transition package as the pickers list it.
struct TransitionKindView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString audioCurve MEMBER audioCurve FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString previewStripPath MEMBER previewStripPath FINAL)
    Q_PROPERTY(int previewFrames MEMBER previewFrames FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QList<EffectCatalogParam> params MEMBER params FINAL)
public:
    QString kind;
    QString label;
    QString audioCurve;
    QString category;
    QString previewStripPath;
    int previewFrames = 0;
    bool user = false;
    QList<EffectCatalogParam> params;
    bool operator==(const TransitionKindView &) const = default;
};
