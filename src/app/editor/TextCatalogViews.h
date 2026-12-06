#pragma once

#include <QtCore/qobjectdefs.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>

// Catalog rows the text and title producers hand to QML and MCP. MCP writes them with
// drift::mcp::gadgetToVariant; the conditional keys the old maps left out (unit, group, the
// scalar range, enum values) are dropped by the MCP handlers, not here.

namespace drift {

struct TextParamSpecView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString unit MEMBER unit FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QVariant defaultValue MEMBER defaultValue FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(QStringList values MEMBER values FINAL)
public:
    QString id;
    QString label;
    QString type;
    QString unit;
    QString group;
    QVariant defaultValue;
    double min = 0.0;
    double max = 1.0;
    double step = 0.0;
    QStringList values;
    bool operator==(const TextParamSpecView &) const = default;
};

struct TextLookView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<drift::TextParamSpecView> params MEMBER params FINAL)
public:
    QString id;
    QString label;
    QList<TextParamSpecView> params;
    bool operator==(const TextLookView &) const = default;
};

struct TextEffectView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QList<drift::TextParamSpecView> params MEMBER params FINAL)
public:
    QString id;
    QString label;
    QList<TextParamSpecView> params;
    bool operator==(const TextEffectView &) const = default;
};

struct TextGradientStopView
{
    Q_GADGET
    Q_PROPERTY(double pos MEMBER pos FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
public:
    double pos = 0.0;
    QString color;
    bool operator==(const TextGradientStopView &) const = default;
};

struct TextGradientPresetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(double angle MEMBER angle FINAL)
    Q_PROPERTY(QList<drift::TextGradientStopView> stops MEMBER stops FINAL)
public:
    QString id;
    QString label;
    QString kind;
    double angle = 0.0;
    QList<TextGradientStopView> stops;
    bool operator==(const TextGradientPresetView &) const = default;
};

struct TitleTemplateFieldView
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
public:
    QString key;
    QString label;
    QString text;
    bool operator==(const TitleTemplateFieldView &) const = default;
};

struct TitleTemplateView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(QList<drift::TitleTemplateFieldView> fields MEMBER fields FINAL)
    Q_PROPERTY(QVariantList elements MEMBER elements FINAL)
public:
    QString id;
    QString label;
    QString category;
    double duration = 0.0;
    QList<TitleTemplateFieldView> fields;
    QVariantList elements;
    bool operator==(const TitleTemplateView &) const = default;
};

struct ClipAnimationKindView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QStringList directions MEMBER directions FINAL)
    Q_PROPERTY(bool package MEMBER package FINAL)
public:
    QString id;
    QString label;
    QString category;
    QStringList directions;
    bool package = false;
    bool operator==(const ClipAnimationKindView &) const = default;
};

struct FontCategoryView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const FontCategoryView &) const = default;
};

struct FontFamilyView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString family MEMBER family FINAL)
    Q_PROPERTY(QString qtFamily MEMBER qtFamily FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(QList<int> weights MEMBER weights FINAL)
    Q_PROPERTY(bool hasItalic MEMBER hasItalic FINAL)
public:
    QString id;
    QString family;
    QString qtFamily;
    QString category;
    QString categoryLabel;
    QList<int> weights;
    bool hasItalic = false;
    bool operator==(const FontFamilyView &) const = default;
};

// Start and end are seconds relative to the clip, the units the subtitle editor and MCP use.
struct SubtitleCueView
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    QString text;
    QString source;
    bool operator==(const SubtitleCueView &) const = default;
};

struct InlineWordView
{
    Q_GADGET
    Q_PROPERTY(int start MEMBER start FINAL)
    Q_PROPERTY(int end MEMBER end FINAL)
public:
    int start = 0;
    int end = 0;
    bool operator==(const InlineWordView &) const = default;
};

} // namespace drift
