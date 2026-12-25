#pragma once

#include "ui/nodes/NodeListModel.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QtCore/qobjectdefs.h>

// Values the scene graph controller hands to the inspector.

// One wire into an input; `port` is what disconnectInput() takes.
struct SceneSourceView
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString node MEMBER node FINAL)
    Q_PROPERTY(QString port MEMBER port FINAL)
public:
    QString label;
    QString node;
    QString port;
    bool operator==(const SceneSourceView &) const = default;
};

struct SceneInputView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    // "number", "vec3", "color", "bool", or the type of an input that only takes a wire.
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString typeLabel MEMBER typeLabel FINAL)
    Q_PROPERTY(QString unit MEMBER unit FINAL)
    Q_PROPERTY(QList<SceneSourceView> sources MEMBER sources FINAL)
    // What the field shows: the clip's value for an exposed input while there is a clip.
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    Q_PROPERTY(QList<double> vector MEMBER vector FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double softMin MEMBER softMin FINAL)
    Q_PROPERTY(double softMax MEMBER softMax FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(int decimals MEMBER decimals FINAL)
    Q_PROPERTY(bool exposable MEMBER exposable FINAL)
    Q_PROPERTY(bool exposed MEMBER exposed FINAL)
    // Components of a vector exposed on their own.
    Q_PROPERTY(QStringList exposedComponents MEMBER exposedComponents FINAL)
    Q_PROPERTY(bool keyed MEMBER keyed FINAL)
public:
    QString id;
    QString label;
    QString type;
    QString typeLabel;
    QString unit;
    QList<SceneSourceView> sources;
    QVariant value;
    QList<double> vector;
    double min = -1e9;
    double max = 1e9;
    double softMin = 0;
    double softMax = 1;
    double step = 0.01;
    int decimals = 2;
    bool exposable = false;
    bool exposed = false;
    QStringList exposedComponents;
    bool keyed = false;
    bool operator==(const SceneInputView &) const = default;
};

struct SceneOptionView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    // "choice", "toggle", "model", "image", "text", "font" or "number".
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<NodePortChoice> choices MEMBER choices FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    // Of a number.
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(int decimals MEMBER decimals FINAL)
public:
    QString id;
    QString label;
    QString kind;
    QList<NodePortChoice> choices;
    QVariant value;
    double min = 0.0;
    double max = 0.0;
    double step = 1.0;
    int decimals = 0;
    bool operator==(const SceneOptionView &) const = default;
};

struct ScenePresetView
{
    Q_GADGET
    Q_PROPERTY(QString value MEMBER value FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    // Empty for "none", which shows its base colour.
    Q_PROPERTY(QUrl picture MEMBER picture FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
public:
    QString value;
    QString label;
    QUrl picture;
    QString color;
    bool operator==(const ScenePresetView &) const = default;
};

struct SceneSocketView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
public:
    QString id;
    QString label;
    QString type;
    bool operator==(const SceneSocketView &) const = default;
};

struct SceneNodeInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString typeName MEMBER typeName FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(bool deletable MEMBER deletable FINAL)
    Q_PROPERTY(QStringList errors MEMBER errors FINAL)
    Q_PROPERTY(QStringList warnings MEMBER warnings FINAL)
    Q_PROPERTY(QList<SceneInputView> inputs MEMBER inputs FINAL)
    Q_PROPERTY(QList<SceneOptionView> options MEMBER options FINAL)
    Q_PROPERTY(QList<ScenePresetView> presets MEMBER presets FINAL)
    Q_PROPERTY(QString preset MEMBER preset FINAL)
    Q_PROPERTY(bool script MEMBER script FINAL)
    Q_PROPERTY(QString code MEMBER code FINAL)
    Q_PROPERTY(QList<SceneSocketView> scriptInputs MEMBER scriptInputs FINAL)
    Q_PROPERTY(QList<SceneSocketView> scriptOutputs MEMBER scriptOutputs FINAL)
public:
    QString id;
    QString type;
    QString title;
    QString typeName;
    QString description;
    bool deletable = false;
    QStringList errors;
    QStringList warnings;
    QList<SceneInputView> inputs;
    QList<SceneOptionView> options;
    QList<ScenePresetView> presets;
    QString preset;
    bool script = false;
    QString code;
    QList<SceneSocketView> scriptInputs;
    QList<SceneSocketView> scriptOutputs;
    bool operator==(const SceneNodeInfo &) const = default;
};

// One exposed input as the Exposed tab edits it.
struct SceneExposedView
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    // "number", "vec3", "color" or "bool".
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    // The default, which is the node's own value.
    Q_PROPERTY(QVariant value MEMBER value FINAL)
    Q_PROPERTY(QList<double> vector MEMBER vector FINAL)
public:
    QString key;
    QString label;
    QString group;
    QString source;
    QString type;
    double min = 0;
    double max = 1;
    QVariant value;
    QList<double> vector;
    bool operator==(const SceneExposedView &) const = default;
};
