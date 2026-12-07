#pragma once

#include <QString>
#include <QStringList>
#include <QVariant>
#include "ui/nodes/NodeListModel.h"

#include <QtCore/qobjectdefs.h>

// Values the Forge and Audio Forge controllers hand to QML. Shared by both controllers, so they
// live apart from either of them.

struct ForgeMetaView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString author MEMBER author FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QStringList directions MEMBER directions FINAL)
    Q_PROPERTY(double defaultDurationMs MEMBER defaultDurationMs FINAL)
public:
    QString id;
    QString displayName;
    QString category;
    QString description;
    QString author;
    QString version;
    QStringList directions;
    double defaultDurationMs = 0;
    bool operator==(const ForgeMetaView &) const = default;
};

struct ForgeParamView
{
    Q_GADGET
    Q_PROPERTY(QString identifier MEMBER identifier FINAL)
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(QVariant defaultValue MEMBER defaultValue FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
    Q_PROPERTY(QStringList options MEMBER options FINAL)
    Q_PROPERTY(bool alpha MEMBER alpha FINAL)
    Q_PROPERTY(int used MEMBER used FINAL)
    Q_PROPERTY(QVariant preview MEMBER preview FINAL)
public:
    QString identifier;
    QString displayName;
    QString type;
    double min = 0;
    double max = 1;
    QVariant defaultValue;
    QString group;
    QStringList options;
    bool alpha = false;
    int used = 0;
    QVariant preview;
    bool operator==(const ForgeParamView &) const = default;
};

struct ForgeCompileError
{
    Q_GADGET
    Q_PROPERTY(QString node MEMBER node FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
public:
    QString node;
    QString message;
    bool operator==(const ForgeCompileError &) const = default;
};

struct ForgePass
{
    Q_GADGET
    Q_PROPERTY(QString file MEMBER file FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
public:
    QString file;
    QString source;
    bool operator==(const ForgePass &) const = default;
};

// The output being previewed; an empty node means none.
struct ForgePreviewTarget
{
    Q_GADGET
    Q_PROPERTY(QString node MEMBER node FINAL)
    Q_PROPERTY(QString output MEMBER output FINAL)
public:
    QString node;
    QString output;
    bool operator==(const ForgePreviewTarget &) const = default;
};

struct ForgeRecentProject
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString modified MEMBER modified FINAL)
public:
    QString id;
    QString name;
    QString kind;
    QString modified;
    bool operator==(const ForgeRecentProject &) const = default;
};

// Reply of install and export: ok, plus whichever of id, path, warning, error and code apply.
struct ForgeResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString warning MEMBER warning FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString code MEMBER code FINAL)
public:
    bool ok = false;
    QString id;
    QString path;
    QString warning;
    QString error;
    QString code;
    bool operator==(const ForgeResult &) const = default;
};

// One option of a node as the Node tab edits it. exposed is set only when the option is driven by a
// slider; value is the stored or default value otherwise.
struct ForgeNodeOption
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool exposable MEMBER exposable FINAL)
    Q_PROPERTY(QList<NodePortChoice> choices MEMBER choices FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(bool hasExposed MEMBER hasExposed FINAL)
    Q_PROPERTY(QString exposed MEMBER exposed FINAL)
    Q_PROPERTY(QVariant value MEMBER value FINAL)
public:
    QString id;
    QString label;
    QString kind;
    bool exposable = false;
    QList<NodePortChoice> choices;
    double min = 0;
    double max = 0;
    double step = 0;
    bool hasExposed = false;
    QString exposed;
    QVariant value;
    bool operator==(const ForgeNodeOption &) const = default;
};

// The Node tab header: the node's title and description, and its inputs.
struct ForgeNodeInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(bool deletable MEMBER deletable FINAL)
    Q_PROPERTY(QList<NodePortView> inputs MEMBER inputs FINAL)
public:
    QString id;
    QString type;
    QString title;
    QString category;
    QString description;
    bool deletable = false;
    QList<NodePortView> inputs;
    bool operator==(const ForgeNodeInfo &) const = default;
};

// A modulation route into or out of the selected modulator or pedal.
struct AudioRouteView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString knob MEMBER knob FINAL)
    Q_PROPERTY(QString knobLabel MEMBER knobLabel FINAL)
    Q_PROPERTY(double depth MEMBER depth FINAL)
    Q_PROPERTY(bool hasExposed MEMBER hasExposed FINAL)
    Q_PROPERTY(QString exposed MEMBER exposed FINAL)
public:
    QString id;
    QString label;
    QString knob;
    QString knobLabel;
    double depth = 0;
    bool hasExposed = false;
    QString exposed;
    bool operator==(const AudioRouteView &) const = default;
};

struct AudioLaneView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(double gain MEMBER gain FINAL)
public:
    QString id;
    QString label;
    double gain = 1;
    bool operator==(const AudioLaneView &) const = default;
};

// What the Audio Forge Node tab shows for one node. kind is "input", "output", "merge", "pedal",
// "split" or "modulator"; the sections that belong to a kind are empty for the others.
struct AudioNodeInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool deletable MEMBER deletable FINAL)
    Q_PROPERTY(QList<NodePortView> inputs MEMBER inputs FINAL)
    Q_PROPERTY(NodePortView bypass MEMBER bypass FINAL)
    Q_PROPERTY(QList<AudioRouteView> routes MEMBER routes FINAL)
    Q_PROPERTY(bool isConvolution MEMBER isConvolution FINAL)
    Q_PROPERTY(QString ir MEMBER ir FINAL)
    Q_PROPERTY(QString split MEMBER split FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
    Q_PROPERTY(QList<AudioLaneView> lanes MEMBER lanes FINAL)
    Q_PROPERTY(bool canAddLane MEMBER canAddLane FINAL)
    Q_PROPERTY(bool canRemoveLane MEMBER canRemoveLane FINAL)
    Q_PROPERTY(QString modulatorType MEMBER modulatorType FINAL)
    Q_PROPERTY(bool hasSteps MEMBER hasSteps FINAL)
    Q_PROPERTY(QList<double> steps MEMBER steps FINAL)
    Q_PROPERTY(int maxSteps MEMBER maxSteps FINAL)
public:
    QString id;
    QString type;
    QString title;
    QString kind;
    bool deletable = false;
    QList<NodePortView> inputs;
    NodePortView bypass;
    QList<AudioRouteView> routes;
    bool isConvolution = false;
    QString ir;
    QString split;
    QString mode;
    QList<AudioLaneView> lanes;
    bool canAddLane = false;
    bool canRemoveLane = false;
    QString modulatorType;
    bool hasSteps = false;
    QList<double> steps;
    int maxSteps = 0;
    bool operator==(const AudioNodeInfo &) const = default;
};
