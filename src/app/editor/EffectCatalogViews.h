#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtCore/qobjectdefs.h>

// Views of the effect, transition-free effect template, audio effect and face prop catalogs, and of
// the user effect presets, as AppController returns them to QML and MCP. Each mirrors the map its
// producer used to build, field for field, so the MCP JSON is unchanged.

// A parameter of an effect or audio effect as the browsers list it. `default` is the JSON key
// the map used; the C++ member is defaultValue because `default` is a keyword.
struct EffectCatalogParam
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(double default MEMBER defaultValue FINAL)
    Q_PROPERTY(bool isBoolean MEMBER isBoolean FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QStringList options MEMBER options FINAL)
    Q_PROPERTY(bool advanced MEMBER advanced FINAL)
    Q_PROPERTY(QString unit MEMBER unit FINAL)
    Q_PROPERTY(bool logScale MEMBER logScale FINAL)
    Q_PROPERTY(bool tempoSync MEMBER tempoSync FINAL)
public:
    QString key;
    QString label;
    double min = 0.0;
    double max = 1.0;
    double defaultValue = 0.0;
    bool isBoolean = false;
    QString type;
    // Audio effect hints from the manifest; unset for every other catalog.
    bool advanced = false;
    QString unit;
    bool logScale = false;
    bool tempoSync = false;
    // Enum params: the labels the value indexes, so an agent reading the catalog can tell what
    // 0..max mean. Empty for every other type.
    QStringList options;
    bool operator==(const EffectCatalogParam &) const = default;
};

struct EffectCatalogItem
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QStringList keywords MEMBER keywords FINAL)
    Q_PROPERTY(bool compositorOnly MEMBER compositorOnly FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QList<EffectCatalogParam> params MEMBER params FINAL)
public:
    QString id;
    QString label;
    QString displayName;
    QString category;
    QString categoryLabel;
    QString description;
    QStringList keywords;
    bool compositorOnly = false;
    QString thumbnailPath;
    bool user = false;
    QList<EffectCatalogParam> params;
    bool operator==(const EffectCatalogItem &) const = default;
};

struct AudioEffectItem
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(QString icon MEMBER icon FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(bool user MEMBER user FINAL)
    Q_PROPERTY(QList<EffectCatalogParam> params MEMBER params FINAL)
    Q_PROPERTY(QVariantList presets MEMBER presets FINAL)
public:
    QString id;
    QString label;
    QString displayName;
    QString category;
    QString categoryLabel;
    QString icon;
    QString thumbnailPath;
    bool user = false;
    QList<EffectCatalogParam> params;
    // The manifest's presets as [{id, displayName, values:{key: number}}].
    QVariantList presets;
    bool operator==(const AudioEffectItem &) const = default;
};

// An {id, label} pair of any catalog's browser categories.
struct CatalogCategory
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const CatalogCategory &) const = default;
};

struct EffectTemplateLayerItem
{
    Q_GADGET
    Q_PROPERTY(QString effectId MEMBER effectId FINAL)
public:
    QString effectId;
    bool operator==(const EffectTemplateLayerItem &) const = default;
};

struct EffectTemplateItem
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString displayName MEMBER displayName FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(QString sync MEMBER sync FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(QStringList effectThumbnails MEMBER effectThumbnails FINAL)
    Q_PROPERTY(qsizetype effectCount MEMBER effectCount FINAL)
    Q_PROPERTY(bool requiresSegmentation MEMBER requiresSegmentation FINAL)
    Q_PROPERTY(QList<EffectTemplateLayerItem> layers MEMBER layers FINAL)
public:
    QString id;
    QString label;
    QString displayName;
    QString category;
    QString categoryLabel;
    QString sync;
    QString thumbnailPath;
    QStringList effectThumbnails;
    qsizetype effectCount = 0;
    bool requiresSegmentation = false;
    QList<EffectTemplateLayerItem> layers;
    bool operator==(const EffectTemplateItem &) const = default;
};

struct FacePropItem
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString license MEMBER license FINAL)
    Q_PROPERTY(QString modelPath MEMBER modelPath FINAL)
    Q_PROPERTY(bool removable MEMBER removable FINAL)
public:
    QString id;
    QString name;
    QString thumbnailPath;
    QString description;
    QString license;
    QString modelPath;
    bool removable = false;
    bool operator==(const FacePropItem &) const = default;
};

// What importing a face prop package installed and what it refused.
struct FacePropImportReply
{
    Q_GADGET
    Q_PROPERTY(QStringList installed MEMBER installed FINAL)
    Q_PROPERTY(QStringList errors MEMBER errors FINAL)
public:
    QStringList installed;
    QStringList errors;
    bool operator==(const FacePropImportReply &) const = default;
};

struct UserEffectPreset
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(qsizetype effectCount MEMBER effectCount FINAL)
    Q_PROPERTY(qsizetype audioEffectCount MEMBER audioEffectCount FINAL)
    Q_PROPERTY(QStringList labels MEMBER labels FINAL)
public:
    QString id;
    QString label;
    qsizetype effectCount = 0;
    qsizetype audioEffectCount = 0;
    QStringList labels;
    bool operator==(const UserEffectPreset &) const = default;
};
