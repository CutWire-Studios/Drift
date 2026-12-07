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

struct AudioSheetSection
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    QString label;
    bool operator==(const AudioSheetSection &) const = default;
};

struct AudioSheetTaggedEvent
{
    Q_GADGET
    Q_PROPERTY(double at MEMBER at FINAL)
    Q_PROPERTY(QString sound MEMBER sound FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    double at = 0.0;
    QString sound;
    QString label;
    bool operator==(const AudioSheetTaggedEvent &) const = default;
};

struct AudioSheetSegment
{
    Q_GADGET
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double end MEMBER end FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    double start = 0.0;
    double end = 0.0;
    QString kind;
    bool operator==(const AudioSheetSegment &) const = default;
};

struct AudioSheetPresence
{
    Q_GADGET
    Q_PROPERTY(double speechSeconds MEMBER speechSeconds FINAL)
    Q_PROPERTY(double musicSeconds MEMBER musicSeconds FINAL)
    Q_PROPERTY(QList<drift::mcp::AudioSheetSegment> segments MEMBER segments FINAL)
public:
    double speechSeconds = 0.0;
    double musicSeconds = 0.0;
    QList<AudioSheetSegment> segments;
    bool operator==(const AudioSheetPresence &) const = default;
};

// The Audio Sheet's last render. The has* flags say which optional stats the sheet reported.
struct AudioSheetView
{
    Q_GADGET
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString url MEMBER url FINAL)
    Q_PROPERTY(int w MEMBER w FINAL)
    Q_PROPERTY(int h MEMBER h FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double duration MEMBER duration FINAL)
    Q_PROPERTY(bool hasLufs MEMBER hasLufs FINAL)
    Q_PROPERTY(double lufs MEMBER lufs FINAL)
    Q_PROPERTY(bool hasLraLu MEMBER hasLraLu FINAL)
    Q_PROPERTY(double lraLu MEMBER lraLu FINAL)
    Q_PROPERTY(bool hasTruePeak MEMBER hasTruePeak FINAL)
    Q_PROPERTY(double truePeakDb MEMBER truePeakDb FINAL)
    Q_PROPERTY(int gapCount MEMBER gapCount FINAL)
    Q_PROPERTY(int clipRuns MEMBER clipRuns FINAL)
    Q_PROPERTY(bool hasEvents MEMBER hasEvents FINAL)
    Q_PROPERTY(int events MEMBER events FINAL)
    Q_PROPERTY(bool hasSyncCounts MEMBER hasSyncCounts FINAL)
    Q_PROPERTY(int syncOk MEMBER syncOk FINAL)
    Q_PROPERTY(int syncOff MEMBER syncOff FINAL)
    Q_PROPERTY(QList<drift::mcp::AudioSheetSection> sections MEMBER sections FINAL)
    Q_PROPERTY(QList<drift::mcp::AudioSheetTaggedEvent> taggedEvents MEMBER taggedEvents FINAL)
    Q_PROPERTY(bool hasPresence MEMBER hasPresence FINAL)
    Q_PROPERTY(drift::mcp::AudioSheetPresence presence MEMBER presence FINAL)
public:
    bool ok = false;
    QString error;
    QString detail;
    QString path;
    QString url;
    int w = 0;
    int h = 0;
    double start = 0.0;
    double duration = 0.0;
    bool hasLufs = false;
    double lufs = 0.0;
    bool hasLraLu = false;
    double lraLu = 0.0;
    bool hasTruePeak = false;
    double truePeakDb = 0.0;
    int gapCount = 0;
    int clipRuns = 0;
    bool hasEvents = false;
    int events = 0;
    bool hasSyncCounts = false;
    int syncOk = 0;
    int syncOff = 0;
    QList<AudioSheetSection> sections;
    QList<AudioSheetTaggedEvent> taggedEvents;
    bool hasPresence = false;
    AudioSheetPresence presence;
    bool operator==(const AudioSheetView &) const = default;
};

} // namespace drift::mcp
