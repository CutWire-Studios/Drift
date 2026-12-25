#pragma once

#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

#include "core/base/Time.h"

namespace drift {

// The export dialog's settings: the keys the export dialog and the MCP export tools read and write.
// Defaults are Exporter::defaultSettings() for a fresh dialog; codec ids and CRF are filled from
// the producers, so these initialisers only matter for a QML literal that leaves a key out.
struct ExportOptions
{
    Q_GADGET
    Q_PROPERTY(int targetHeight MEMBER targetHeight FINAL)
    Q_PROPERTY(int fpsNum MEMBER fpsNum FINAL)
    Q_PROPERTY(int fpsDen MEMBER fpsDen FINAL)
    Q_PROPERTY(QString videoCodecId MEMBER videoCodecId FINAL)
    Q_PROPERTY(QString rateControl MEMBER rateControl FINAL)
    Q_PROPERTY(int crf MEMBER crf FINAL)
    Q_PROPERTY(int videoBitrateKbps MEMBER videoBitrateKbps FINAL)
    Q_PROPERTY(QString videoPreset MEMBER videoPreset FINAL)
    Q_PROPERTY(QString audioCodecId MEMBER audioCodecId FINAL)
    Q_PROPERTY(int audioBitrateKbps MEMBER audioBitrateKbps FINAL)
    Q_PROPERTY(bool audioOnly MEMBER audioOnly FINAL)
    Q_PROPERTY(bool gifExport MEMBER gifExport FINAL)
    Q_PROPERTY(QString metadataTitle MEMBER metadataTitle FINAL)
    Q_PROPERTY(QString metadataArtist MEMBER metadataArtist FINAL)
    Q_PROPERTY(QString metadataAlbum MEMBER metadataAlbum FINAL)
    Q_PROPERTY(QString metadataComment MEMBER metadataComment FINAL)
    Q_PROPERTY(qint64 startUs MEMBER startUs FINAL)
    Q_PROPERTY(qint64 endUs MEMBER endUs FINAL)
    Q_PROPERTY(QString scaleId MEMBER scaleId FINAL)
    Q_PROPERTY(QString bakes MEMBER bakes FINAL)
    Q_PROPERTY(bool useBakes MEMBER useBakes FINAL)
    Q_PROPERTY(bool exportWorkAreaOnly MEMBER exportWorkAreaOnly FINAL)
    Q_PROPERTY(bool embedChapters MEMBER embedChapters FINAL)
    Q_PROPERTY(QString sequenceId MEMBER sequenceId FINAL)
public:
    int targetHeight = 0;
    int fpsNum = 0;
    int fpsDen = 1;
    QString videoCodecId = QStringLiteral("h264");
    QString rateControl = QStringLiteral("crf");
    int crf = 18;
    int videoBitrateKbps = 12000;
    QString videoPreset = QStringLiteral("medium");
    QString audioCodecId = QStringLiteral("aac");
    int audioBitrateKbps = 192;
    bool audioOnly = false;
    bool gifExport = false;
    QString metadataTitle;
    QString metadataArtist;
    QString metadataAlbum;
    QString metadataComment;
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    QString scaleId;
    QString bakes = QStringLiteral("all");
    bool useBakes = true;
    bool exportWorkAreaOnly = false;
    // Timeline bookmarks inside the exported range become container chapters.
    bool embedChapters = true;
    // The timeline to render: empty is the main one, else a composite's sequence id.
    QString sequenceId;
    bool operator==(const ExportOptions &) const = default;
};

// {bytes, approximate} forecast for an ExportOptions.
struct ExportSizeForecast
{
    Q_GADGET
    Q_PROPERTY(qint64 bytes MEMBER bytes FINAL)
    Q_PROPERTY(bool approximate MEMBER approximate FINAL)
public:
    qint64 bytes = 0;
    bool approximate = false;
    bool operator==(const ExportSizeForecast &) const = default;
};

// A named scale target (Exporter::scalePresets) for the export presets list.
struct ExportPreset
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const ExportPreset &) const = default;
};

// A downscale chip for the project's size (Exporter::scaleOptions).
struct ExportScaleOption
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(int targetHeight MEMBER targetHeight FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(int videoBitrateKbps MEMBER videoBitrateKbps FINAL)
public:
    QString id;
    QString label;
    int targetHeight = 0;
    int width = 0;
    int height = 0;
    int videoBitrateKbps = 0;
    bool operator==(const ExportScaleOption &) const = default;
};

// A frame-rate choice (Exporter::frameRateOptions); 0/1 is "follow the project".
struct ExportFrameRateOption
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(int fpsNum MEMBER fpsNum FINAL)
    Q_PROPERTY(int fpsDen MEMBER fpsDen FINAL)
public:
    QString id;
    QString label;
    int fpsNum = 0;
    int fpsDen = 1;
    bool operator==(const ExportFrameRateOption &) const = default;
};

struct ExportVideoCodec
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool available MEMBER available FINAL)
    Q_PROPERTY(bool hardware MEMBER hardware FINAL)
    Q_PROPERTY(QString encoderName MEMBER encoderName FINAL)
    Q_PROPERTY(bool supportsCrf MEMBER supportsCrf FINAL)
    Q_PROPERTY(bool supportsBitrate MEMBER supportsBitrate FINAL)
    Q_PROPERTY(bool lossless MEMBER lossless FINAL)
    Q_PROPERTY(bool supportsPreset MEMBER supportsPreset FINAL)
    Q_PROPERTY(QStringList presets MEMBER presets FINAL)
    Q_PROPERTY(QString defaultPreset MEMBER defaultPreset FINAL)
    Q_PROPERTY(int defaultCrf MEMBER defaultCrf FINAL)
    Q_PROPERTY(QString container MEMBER container FINAL)
    Q_PROPERTY(bool hasAlpha MEMBER hasAlpha FINAL)
public:
    QString id;
    QString label;
    bool available = false;
    bool hardware = false;
    QString encoderName;
    bool supportsCrf = false;
    bool supportsBitrate = false;
    bool lossless = false;
    bool supportsPreset = false;
    QStringList presets;
    QString defaultPreset;
    int defaultCrf = 0;
    QString container;
    bool hasAlpha = false;
    bool operator==(const ExportVideoCodec &) const = default;
};

struct ExportAudioCodec
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool available MEMBER available FINAL)
    Q_PROPERTY(bool lossless MEMBER lossless FINAL)
    Q_PROPERTY(QString container MEMBER container FINAL)
public:
    QString id;
    QString label;
    bool available = false;
    bool lossless = false;
    QString container;
    bool operator==(const ExportAudioCodec &) const = default;
};

// One finished export in the history; the file may be a content:// URI on Android.
struct ExportHistoryEntry
{
    Q_GADGET
    Q_PROPERTY(QString uri MEMBER uri FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString created MEMBER created FINAL)
    Q_PROPERTY(double durationSeconds MEMBER durationSeconds FINAL)
    Q_PROPERTY(qint64 sizeBytes MEMBER sizeBytes FINAL)
    Q_PROPERTY(QString mime MEMBER mime FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    QString uri;
    QString name;
    QString created;
    double durationSeconds = 0;
    qint64 sizeBytes = 0;
    QString mime;
    QString thumbnail;
    bool operator==(const ExportHistoryEntry &) const = default;
};

} // namespace drift
