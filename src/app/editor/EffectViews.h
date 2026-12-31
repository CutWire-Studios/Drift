#pragma once

#include "app/editor/sessions/KeyframePointView.h"
#include "core/effects/EffectPreset.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtCore/qobjectdefs.h>

// The effect stack of a clip as the inspectors and MCP read it: one EffectView per effect (video
// or audio), each with a row per parameter. Built by drift::appdetail::effectToView and
// audioEffectToView; serialized for MCP by effectViewToVariant / audioEffectViewToVariant, which
// leave out the keys a row's type never had.

// One parameter row: the catalog spec plus the clip's value and keyframes. `value` keeps the type
// the parameter map stores (a number, a bool, or a colour/file/clip/curve string). The fields after
// `enables` only mean something for some types and keep their defaults otherwise: valueY for vec2
// and region, valueW/valueH/regionShape for region, options for enum, lookLabel for lut, missing for
// lut and file, alpha for colour, curveMode/curveChannel for curve, fileFilters and warning for
// file. `prop` and `keyframes` are empty for file, clip and sampler params, which never animate.
struct EffectParamRow
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(bool isBoolean MEMBER isBoolean FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(bool groupCollapsed MEMBER groupCollapsed FINAL)
    Q_PROPERTY(QStringList swatches MEMBER swatches FINAL)
    Q_PROPERTY(QString enables MEMBER enables FINAL)
    Q_PROPERTY(QVariant valueY MEMBER valueY FINAL)
    Q_PROPERTY(QVariant valueW MEMBER valueW FINAL)
    Q_PROPERTY(QVariant valueH MEMBER valueH FINAL)
    Q_PROPERTY(QString regionShape MEMBER regionShape FINAL)
    Q_PROPERTY(QStringList options MEMBER options FINAL)
    Q_PROPERTY(QString lookLabel MEMBER lookLabel FINAL)
    Q_PROPERTY(bool missing MEMBER missing FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(bool alpha MEMBER alpha FINAL)
    Q_PROPERTY(QString curveMode MEMBER curveMode FINAL)
    Q_PROPERTY(QString curveChannel MEMBER curveChannel FINAL)
    Q_PROPERTY(QString widget MEMBER widget FINAL)
    Q_PROPERTY(QString track MEMBER track FINAL)
    Q_PROPERTY(QStringList fileFilters MEMBER fileFilters FINAL)
    Q_PROPERTY(QString warning MEMBER warning FINAL)
    Q_PROPERTY(bool hue MEMBER hue FINAL)
    Q_PROPERTY(QString prop MEMBER prop FINAL)
    Q_PROPERTY(drift::KeyframeTrackView keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(bool advanced MEMBER advanced FINAL)
    Q_PROPERTY(QString unit MEMBER unit FINAL)
    Q_PROPERTY(bool logScale MEMBER logScale FINAL)
    Q_PROPERTY(bool tempoSync MEMBER tempoSync FINAL)
public:
    QString key;
    QString label;
    double min = 0.0;
    double max = 1.0;
    bool isBoolean = false;
    QString type;
    QVariant value;
    QString group;
    bool groupCollapsed = false;
    QStringList swatches;
    QString enables;
    QVariant valueY;
    QVariant valueW;
    QVariant valueH;
    QString regionShape;
    QStringList options;
    QString lookLabel;
    bool missing = false;
    double step = 0.0;
    bool alpha = false;
    QString curveMode;
    QString curveChannel;
    QString widget;
    QString track;
    QStringList fileFilters;
    QString warning;
    bool hue = false;
    QString prop;
    drift::KeyframeTrackView keyframes;
    // Audio effect hints from the manifest (AudioParamMeta); the defaults for every other row.
    bool advanced = false;
    QString unit;
    bool logScale = false;
    bool tempoSync = false;
    // C++ only: which of the optional keys above the MCP serializer writes.
    drift::EffectParamType paramType = drift::EffectParamType::Float;
    // C++ only: the catalog default, which transition rows report to MCP as `default`.
    double defaultValue = 0.0;
    bool operator==(const EffectParamRow &) const = default;
};

// One effect of a clip's stack. A video effect fills compositorOnly/needsDepth/needsMask, an audio
// effect icon/thumbnailPath. `missing` is true when the effect's package is not installed; its
// params are then empty.
struct EffectView
{
    Q_GADGET
    Q_PROPERTY(QString catalogId MEMBER catalogId FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString icon MEMBER icon FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(QList<EffectParamRow> params MEMBER params FINAL)
    Q_PROPERTY(bool compositorOnly MEMBER compositorOnly FINAL)
    Q_PROPERTY(bool needsDepth MEMBER needsDepth FINAL)
    Q_PROPERTY(bool needsMask MEMBER needsMask FINAL)
    Q_PROPERTY(bool missing MEMBER missing FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QVariantList presets MEMBER presets FINAL)
    Q_PROPERTY(QString activePreset MEMBER activePreset FINAL)
    Q_PROPERTY(bool hasAdvanced MEMBER hasAdvanced FINAL)
    Q_PROPERTY(QString editor MEMBER editor FINAL)
public:
    QString catalogId;
    QString label;
    QString icon;
    QString thumbnailPath;
    QList<EffectParamRow> params;
    bool compositorOnly = false;
    bool needsDepth = false;
    bool needsMask = false;
    bool missing = false;
    bool enabled = true;
    // Audio effects: the manifest's presets as [{id, label}], and the id of the one whose values
    // all match the current parameters ("" when none does).
    QVariantList presets;
    QString activePreset;
    // Some parameter is "advanced" and sits behind the inspector's "More" row.
    bool hasAdvanced = false;
    // Audio effects: the control shown above the sliders ("equalizer"), or "".
    QString editor;
    bool operator==(const EffectView &) const = default;
};

// The chain-level state of the selected clip's audio effect stack. `slot` is the A/B slot being
// edited ("A" or "B"); the other slot only exists for this session.
struct AudioChainView
{
    Q_GADGET
    Q_PROPERTY(bool hasChain MEMBER hasChain FINAL)
    Q_PROPERTY(bool bypassed MEMBER bypassed FINAL)
    Q_PROPERTY(bool ring MEMBER ring FINAL)
    Q_PROPERTY(QString slot MEMBER slot FINAL)
public:
    bool hasChain = false;
    bool bypassed = false;
    bool ring = true;
    QString slot = QStringLiteral("A");
    bool operator==(const AudioChainView &) const = default;
};

// A clip a "clip" param can point at (AppController::effectClipCandidates), or the one it points
// at now (effectClipTarget, where isExplicit says the user chose it rather than it being the clip
// beneath). An empty target has an empty id.
struct EffectClipTarget
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(bool hasDepth MEMBER hasDepth FINAL)
    Q_PROPERTY(bool isExplicit MEMBER isExplicit FINAL)
public:
    QString id;
    QString name;
    int track = -1;
    int clip = -1;
    bool hasDepth = false;
    bool isExplicit = false;
    bool operator==(const EffectClipTarget &) const = default;
};
