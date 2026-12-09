#pragma once

#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

// What the Media Repair workspace reads about one file, as QML sees it (EditorState.mediaRepair).

// The current file: where it stands in the workspace, and what its last scan found. Scan fields
// keep their defaults until a scan (or its early layout pass) has reported.
struct MediaRepairReport
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(QString fileId MEMBER fileId FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString assetId MEMBER assetId FINAL)
    Q_PROPERTY(QString state MEMBER state FINAL)
    Q_PROPERTY(double progress MEMBER progress FINAL)
    Q_PROPERTY(QString phase MEMBER phase FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString health MEMBER health FINAL)
    Q_PROPERTY(QString healthReason MEMBER healthReason FINAL)
    Q_PROPERTY(QString referencePath MEMBER referencePath FINAL)
    Q_PROPERTY(bool scanned MEMBER scanned FINAL)
    Q_PROPERTY(QString verdict MEMBER verdict FINAL)
    Q_PROPERTY(double fileSize MEMBER fileSize FINAL)
    Q_PROPERTY(QString container MEMBER container FINAL)
    Q_PROPERTY(bool opens MEMBER opens FINAL)
    Q_PROPERTY(bool hasIndex MEMBER hasIndex FINAL)
    Q_PROPERTY(bool fragmented MEMBER fragmented FINAL)
    Q_PROPERTY(double truncatedAt MEMBER truncatedAt FINAL)
    Q_PROPERTY(QString codec MEMBER codec FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(int rotation MEMBER rotation FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
    Q_PROPERTY(double durationSeconds MEMBER durationSeconds FINAL)
    Q_PROPERTY(int frameCount MEMBER frameCount FINAL)
    Q_PROPERTY(int videoFrames MEMBER videoFrames FINAL)
    Q_PROPERTY(int keyframes MEMBER keyframes FINAL)
    Q_PROPERTY(int decodedOk MEMBER decodedOk FINAL)
    Q_PROPERTY(int concealed MEMBER concealed FINAL)
    Q_PROPERTY(int errors MEMBER errors FINAL)
    Q_PROPERTY(int demuxErrors MEMBER demuxErrors FINAL)
    Q_PROPERTY(int timestampGaps MEMBER timestampGaps FINAL)
    Q_PROPERTY(int missingSamples MEMBER missingSamples FINAL)
    Q_PROPERTY(bool carved MEMBER carved FINAL)
    Q_PROPERTY(int carvedComplete MEMBER carvedComplete FINAL)
    Q_PROPERTY(int carvedPartial MEMBER carvedPartial FINAL)
    Q_PROPERTY(int carvedKeys MEMBER carvedKeys FINAL)
    Q_PROPERTY(QString paramSource MEMBER paramSource FINAL)
    Q_PROPERTY(bool needsReference MEMBER needsReference FINAL)
    Q_PROPERTY(QStringList findings MEMBER findings FINAL)
    Q_PROPERTY(double cleanInSeconds MEMBER cleanInSeconds FINAL)
    Q_PROPERTY(double cleanOutSeconds MEMBER cleanOutSeconds FINAL)
    Q_PROPERTY(bool canExportFrames MEMBER canExportFrames FINAL)
    Q_PROPERTY(bool canRebuild MEMBER canRebuild FINAL)
    Q_PROPERTY(bool canTrim MEMBER canTrim FINAL)
    Q_PROPERTY(bool hasRecoveredLayout MEMBER hasRecoveredLayout FINAL)
    Q_PROPERTY(bool hasIndexLayout MEMBER hasIndexLayout FINAL)
public:
    bool valid = false;
    QString fileId;
    QString name;
    QString path;
    QString assetId;
    // "idle" (never scanned), "scanning", "done", "failed" or "cancelled".
    QString state;
    double progress = 0.0;
    QString phase;
    QString error;
    // The quick check: "ok", "damaged" or "" (unknown).
    QString health;
    QString healthReason;
    QString referencePath;
    // A report exists: the final one, or the early layout while state is "scanning".
    bool scanned = false;
    // "pending", "healthy", "damaged" or "unrecoverable".
    QString verdict;
    // Bytes. Doubles so QML gets plain numbers.
    double fileSize = 0;
    QString container;
    bool opens = false;
    bool hasIndex = false;
    bool fragmented = false;
    double truncatedAt = -1;
    QString codec;
    int width = 0;
    int height = 0;
    int rotation = 0;
    double fps = 0;
    double durationSeconds = 0;
    // Frames requestFrame and the frame numbers address: recovered units when carved, else the
    // indexed video samples.
    int frameCount = 0;
    int videoFrames = 0;
    int keyframes = 0;
    int decodedOk = 0;
    int concealed = 0;
    int errors = 0;
    int demuxErrors = 0;
    int timestampGaps = 0;
    int missingSamples = 0;
    bool carved = false;
    int carvedComplete = 0;
    int carvedPartial = 0;
    int carvedKeys = 0;
    QString paramSource;
    bool needsReference = false;
    QStringList findings;
    // The longest clean run trimToClean keeps, -1 when there is none.
    double cleanInSeconds = -1;
    double cleanOutSeconds = -1;
    bool canExportFrames = false;
    bool canRebuild = false;
    bool canTrim = false;
    // blockMap(cells, false) has something to show.
    bool hasIndexLayout = false;
    // blockMap(cells, true) has something to show.
    bool hasRecoveredLayout = false;
    bool operator==(const MediaRepairReport &) const = default;
};

// One byte range of the file layout (spanAt, frameSpan). valid is false when nothing is there.
struct MediaRepairSpan
{
    Q_GADGET
    Q_PROPERTY(bool valid MEMBER valid FINAL)
    Q_PROPERTY(double offset MEMBER offset FINAL)
    Q_PROPERTY(double size MEMBER size FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString health MEMBER health FINAL)
    Q_PROPERTY(int frame MEMBER frame FINAL)
    Q_PROPERTY(int gop MEMBER gop FINAL)
    Q_PROPERTY(double ptsSeconds MEMBER ptsSeconds FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(QString box MEMBER box FINAL)
    Q_PROPERTY(bool partial MEMBER partial FINAL)
    Q_PROPERTY(bool pastEof MEMBER pastEof FINAL)
public:
    bool valid = false;
    double offset = 0;
    double size = 0;
    // repair::spanKindName / spanHealthName: "keyframe", "p_frame", "gap", ... / "ok", "error", ...
    QString kind;
    QString health;
    int frame = -1;
    int gop = -1;
    // -1 when unknown.
    double ptsSeconds = -1;
    int track = 0;
    // Box spans: the four-character box type.
    QString box;
    bool partial = false;
    bool pastEof = false;
    bool operator==(const MediaRepairSpan &) const = default;
};
