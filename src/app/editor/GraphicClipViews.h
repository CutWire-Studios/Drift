#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

#include "app/qmldata/KeyValueEntry.h"

namespace drift {

// Results and options of the 3D model, PDF, procedural and generator clip producers in
// AppController. QML reads the fields, MCP serializes the results through GadgetJson.

struct PdfInspectView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(int pageCount MEMBER pageCount FINAL)
    Q_PROPERTY(bool addonAvailable MEMBER addonAvailable FINAL)
    Q_PROPERTY(QString addonId MEMBER addonId FINAL)
public:
    bool ok = false;
    QString error;
    QString path;
    int pageCount = 0;
    bool addonAvailable = false;
    QString addonId;
    bool operator==(const PdfInspectView &) const = default;
};

// What the procedural clip's last render reported. `known` is false when the clip has no report.
struct ProceduralDiagnosticsView
{
    Q_GADGET
    Q_PROPERTY(bool known MEMBER known FINAL)
    Q_PROPERTY(QString packageId MEMBER packageId FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QStringList errors MEMBER errors FINAL)
    Q_PROPERTY(QStringList log MEMBER log FINAL)
    Q_PROPERTY(quint64 serial MEMBER serial FINAL)
public:
    bool known = false;
    QString packageId;
    QString error;
    QStringList errors;
    QStringList log;
    quint64 serial = 0;
    bool operator==(const ProceduralDiagnosticsView &) const = default;
};

struct ProceduralClipOptions
{
    Q_GADGET
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
public:
    double duration = 0.0; // seconds; 0 takes the default
    int seed = 0;
    QString name; // empty takes the package's name
    QList<drift::KeyValueEntry> params; // by parameter key, over the package's defaults
    bool operator==(const ProceduralClipOptions &) const = default;
};

struct GeneratorClipOptions
{
    Q_GADGET
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(bool seeded MEMBER seeded FINAL)
    Q_PROPERTY(int seed MEMBER seed FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
public:
    double duration = 0.0; // seconds; 0 takes the kind's or preset's default
    bool seeded = false; // false: the seed is derived from the clip id
    int seed = 0;
    QString name; // empty takes the preset's or kind's label
    QList<drift::KeyValueEntry> params; // by parameter key, over the defaults
    bool operator==(const GeneratorClipOptions &) const = default;
};

struct ProceduralClipResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
public:
    bool ok = false;
    QString error;
    QString id;
    int track = -1;
    int index = -1;
    bool operator==(const ProceduralClipResult &) const = default;
};

struct GeneratorClipResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    bool ok = false;
    QString error;
    QString id;
    int track = -1;
    int index = -1;
    QString kind;
    bool operator==(const GeneratorClipResult &) const = default;
};

} // namespace drift
