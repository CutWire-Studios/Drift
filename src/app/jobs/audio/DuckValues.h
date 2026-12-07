#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// A track that can lower the music under a clip, as the duck picker lists it.
struct DuckSource
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    int track = -1;
    QString name;
    bool operator==(const DuckSource &) const = default;
};

// Settings for one ducking pass. The defaults are the ones a missing key used to fall back to.
struct DuckOptions
{
    Q_GADGET
    Q_PROPERTY(double reduceDb MEMBER reduceDb FINAL)
    Q_PROPERTY(double attack MEMBER attack FINAL)
    Q_PROPERTY(double release MEMBER release FINAL)
    Q_PROPERTY(double hold MEMBER hold FINAL)
    Q_PROPERTY(double sensitivity MEMBER sensitivity FINAL)
    Q_PROPERTY(QString detect MEMBER detect FINAL)
public:
    double reduceDb = -12.0;
    double attack = 0.2;
    double release = 0.5;
    double hold = 0.5;
    double sensitivity = 0.5;
    QString detect = QStringLiteral("auto");
    bool operator==(const DuckOptions &) const = default;
};

// What a ducking pass reports when it ends, successfully or not.
struct DuckResult
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(int keys MEMBER keys FINAL)
    Q_PROPERTY(int dips MEMBER dips FINAL)
    Q_PROPERTY(QString method MEMBER method FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
public:
    bool ok = false;
    int keys = 0;
    int dips = 0;
    QString method;
    QString detail;
    bool operator==(const DuckResult &) const = default;
};

} // namespace drift
