#pragma once

#include <QString>
#include <QStringList>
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
