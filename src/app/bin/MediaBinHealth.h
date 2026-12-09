#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

namespace drift {

// Project health and the bin's media reports. Property names are the keys the MCP replies use
// (drift::json::toObject writes them as they are), so the snake_case ones stay snake_case.

// One finding. track and clips are -1 and the strings are empty when they don't apply; the MCP
// reply leaves those keys out.
struct HealthProblem
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(QString sequence MEMBER sequence FINAL)
    Q_PROPERTY(QString clip MEMBER clip FINAL)
    Q_PROPERTY(QString asset MEMBER asset FINAL)
    Q_PROPERTY(QString transition MEMBER transition FINAL)
    Q_PROPERTY(int clips MEMBER clips FINAL)
public:
    QString kind;
    QString message;
    int track = -1;
    QString sequence;
    QString clip;
    QString asset;
    QString transition;
    int clips = -1;
    bool operator==(const HealthProblem &) const = default;
};

struct HealthCount
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QString kind;
    int count = 0;
    bool operator==(const HealthCount &) const = default;
};

struct HealthReport
{
    Q_GADGET
    Q_PROPERTY(QList<drift::HealthProblem> problems MEMBER problems FINAL)
    Q_PROPERTY(int n MEMBER n FINAL)
    Q_PROPERTY(QString open_sequence MEMBER open_sequence FINAL)
    Q_PROPERTY(QList<drift::HealthCount> counts MEMBER counts FINAL)
    Q_PROPERTY(bool truncated MEMBER truncated FINAL)
public:
    QList<HealthProblem> problems;
    int n = 0;
    QString open_sequence;
    QList<HealthCount> counts;
    bool truncated = false;
    bool operator==(const HealthReport &) const = default;
};

struct MissingAsset
{
    Q_GADGET
    Q_PROPERTY(QString asset MEMBER asset FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(int clips MEMBER clips FINAL)
public:
    QString asset;
    QString name;
    QString path;
    int clips = 0;
    bool operator==(const MissingAsset &) const = default;
};

struct MissingMediaReport
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QList<drift::MissingAsset> missing MEMBER missing FINAL)
    Q_PROPERTY(int n MEMBER n FINAL)
public:
    bool ok = true;
    QList<MissingAsset> missing;
    int n = 0;
    bool operator==(const MissingMediaReport &) const = default;
};

struct UnusedAsset
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    QString id;
    QString name;
    QString kind;
    bool operator==(const UnusedAsset &) const = default;
};

// removeUnusedAssets: an error reply carries only ok, error and detail.
struct RemoveReport
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QList<drift::UnusedAsset> assets MEMBER assets FINAL)
    Q_PROPERTY(bool dry_run MEMBER dry_run FINAL)
    Q_PROPERTY(int kept_composites MEMBER kept_composites FINAL)
    Q_PROPERTY(int kept_sources MEMBER kept_sources FINAL)
    Q_PROPERTY(int removed MEMBER removed FINAL)
public:
    bool ok = true;
    QString error;
    QString detail;
    QList<UnusedAsset> assets;
    bool dry_run = false;
    int kept_composites = 0;
    int kept_sources = 0;
    int removed = 0;
    bool operator==(const RemoveReport &) const = default;
};

struct RelinkPair
{
    Q_GADGET
    Q_PROPERTY(QString from MEMBER from FINAL)
    Q_PROPERTY(QString to MEMBER to FINAL)
public:
    QString from;
    QString to;
    bool operator==(const RelinkPair &) const = default;
};

// A missing file the relink left alone. tried, asset and candidates are only set when they apply.
struct RelinkRow
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString tried MEMBER tried FINAL)
    Q_PROPERTY(QString asset MEMBER asset FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
    Q_PROPERTY(QStringList candidates MEMBER candidates FINAL)
public:
    QString path;
    QString tried;
    QString asset;
    QString reason;
    QStringList candidates;
    bool operator==(const RelinkRow &) const = default;
};

// relinkMedia / relinkFolder / relinkSearchFolder. An error reply carries only ok, error and detail;
// matched is -1 and dry_run and truncated are false when they don't apply.
struct RelinkReport
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QList<drift::RelinkPair> relinked MEMBER relinked FINAL)
    Q_PROPERTY(int n MEMBER n FINAL)
    Q_PROPERTY(QList<drift::RelinkRow> still_missing MEMBER still_missing FINAL)
    Q_PROPERTY(int still_missing_n MEMBER still_missing_n FINAL)
    Q_PROPERTY(int matched MEMBER matched FINAL)
    Q_PROPERTY(bool dry_run MEMBER dry_run FINAL)
    Q_PROPERTY(bool truncated MEMBER truncated FINAL)
public:
    bool ok = true;
    QString error;
    QString detail;
    QList<RelinkPair> relinked;
    int n = 0;
    QList<RelinkRow> still_missing;
    int still_missing_n = 0;
    int matched = -1;
    bool dry_run = false;
    bool truncated = false;
    bool operator==(const RelinkReport &) const = default;
};

} // namespace drift
