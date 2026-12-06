#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

namespace drift::mcp {

// Typed copies of the audio replies the Audio Sheet and the media bin show. The MCP replies are
// still built as JSON; these hold what the panels read. A failed reply has ok false and error or
// detail set; the other fields keep their defaults.

struct AudioMomentView
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double cosine MEMBER cosine FINAL)
    Q_PROPERTY(QString verdict MEMBER verdict FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    double z = 0.0;
    double cosine = 0.0;
    QString verdict;
    QString source;
    bool operator==(const AudioMomentView &) const = default;
};

struct AudioSearchView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString term MEMBER term FINAL)
    Q_PROPERTY(QString summary MEMBER summary FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QStringList closest MEMBER closest FINAL)
    Q_PROPERTY(QList<drift::mcp::AudioMomentView> moments MEMBER moments FINAL)
public:
    bool ok = false;
    QString term;
    QString summary;
    QString error;
    QString detail;
    QStringList closest;
    QList<AudioMomentView> moments;
    bool operator==(const AudioSearchView &) const = default;
};

struct AssetSoundRow
{
    Q_GADGET
    Q_PROPERTY(QString asset MEMBER asset FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double cosine MEMBER cosine FINAL)
    Q_PROPERTY(QString verdict MEMBER verdict FINAL)
    Q_PROPERTY(bool nearSilent MEMBER nearSilent FINAL)
    Q_PROPERTY(QString soundsMostLike MEMBER soundsMostLike FINAL)
public:
    QString asset;
    QString name;
    double z = 0.0;
    double cosine = 0.0;
    QString verdict;
    bool nearSilent = false;
    // Empty when the asset has no sound the vocabulary names.
    QString soundsMostLike;
    bool operator==(const AssetSoundRow &) const = default;
};

struct AssetSoundView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString term MEMBER term FINAL)
    Q_PROPERTY(QString summary MEMBER summary FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QStringList closest MEMBER closest FINAL)
    Q_PROPERTY(QList<drift::mcp::AssetSoundRow> results MEMBER results FINAL)
public:
    bool ok = false;
    QString term;
    QString summary;
    QString error;
    QString detail;
    QStringList closest;
    QList<AssetSoundRow> results;
    bool operator==(const AssetSoundView &) const = default;
};

} // namespace drift::mcp
