#pragma once

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One "label: value" line of a diagnostics section.
struct DiagnosticsEntry
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString value MEMBER value FINAL)
public:
    QString label;
    QString value;
    bool operator==(const DiagnosticsEntry &) const = default;
};

// A flat block of host or playback facts. `title` is the untranslated heading of the copied
// report; the dialog shows its own translated heading.
struct DiagnosticsSection
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QList<drift::DiagnosticsEntry> entries MEMBER entries FINAL)
public:
    QString key;
    QString title;
    QList<DiagnosticsEntry> entries;
    bool operator==(const DiagnosticsSection &) const = default;
};

// One codec of the decoder or encoder table. The names are the FFmpeg decoders/encoders found,
// empty when there is none; hardwareName may list several, comma-separated.
struct CodecRow
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool software MEMBER software FINAL)
    Q_PROPERTY(bool hardware MEMBER hardware FINAL)
    Q_PROPERTY(QString softwareName MEMBER softwareName FINAL)
    Q_PROPERTY(QString hardwareName MEMBER hardwareName FINAL)
public:
    QString name;
    bool software = false;
    bool hardware = false;
    QString softwareName;
    QString hardwareName;
    bool operator==(const CodecRow &) const = default;
};

// A finding with what to do about it. `command` (a shell line to copy) and `action` (an in-app
// destination, "addons") are empty when the hint has none.
struct DiagnosticsHint
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString detail MEMBER detail FINAL)
    Q_PROPERTY(QString command MEMBER command FINAL)
    Q_PROPERTY(QString action MEMBER action FINAL)
public:
    QString id;
    QString title;
    QString detail;
    QString command;
    QString action;
    bool operator==(const DiagnosticsHint &) const = default;
};

struct DebugInfo
{
    Q_GADGET
    Q_PROPERTY(QList<drift::CodecRow> codecs MEMBER codecs FINAL)
    Q_PROPERTY(QList<drift::CodecRow> encoders MEMBER encoders FINAL)
    Q_PROPERTY(drift::DiagnosticsSection system MEMBER system FINAL)
    Q_PROPERTY(QList<drift::DiagnosticsHint> hints MEMBER hints FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString package MEMBER package FINAL)
    Q_PROPERTY(bool hardwareDecodeAvailable MEMBER hardwareDecodeAvailable FINAL)
    Q_PROPERTY(QString hardwareDecodeBackend MEMBER hardwareDecodeBackend FINAL)
public:
    QList<CodecRow> codecs;
    QList<CodecRow> encoders;
    DiagnosticsSection system;
    QList<DiagnosticsHint> hints;
    QString version;
    QString package;
    bool hardwareDecodeAvailable = false;
    QString hardwareDecodeBackend;
    bool operator==(const DebugInfo &) const = default;
};

} // namespace drift

// Snapshot of decoder/encoder capability and host facts for the Debug info
// dialog and GitHub bug reports. Hardware decode is VAAPI (Windows/macOS
// report none). Hardware encode is probed from the same NVENC/QSV/AMF/VAAPI/
// VideoToolbox catalog the exporter uses. `hints` lists missing Flatpak
// extensions and an ONNX Runtime install when those are absent.
class DebugReport
{
public:
    static drift::DebugInfo collect();
    static QString formatPlainText(const drift::DebugInfo &info);
};
