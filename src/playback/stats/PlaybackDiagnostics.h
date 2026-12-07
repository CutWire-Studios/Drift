#pragma once

#include "core/project/Project.h"
#include "engine/diagnostics/DebugReport.h"

#include <QList>
#include <QSize>
#include <QString>
#include <QtCore/qobjectdefs.h>

class PlaybackStats;

namespace drift {

// One clip timed through the preview stages. `key` is "reference" (the bundled clip) or
// "timeline" (the first video clip on the timeline). A non-empty `error` means the sweep did not
// run and only `key` and `path` are set. The composite stage needs the GPU compositor; without it
// `hasComposite` is false and its three fields stay zero.
struct BenchmarkResult
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(double sourceFps MEMBER sourceFps FINAL)
    Q_PROPERTY(QString decoder MEMBER decoder FINAL)
    Q_PROPERTY(bool hardware MEMBER hardware FINAL)
    Q_PROPERTY(QString uploadPath MEMBER uploadPath FINAL)
    Q_PROPERTY(double decodePerFrameMs MEMBER decodePerFrameMs FINAL)
    Q_PROPERTY(double readbackPerFrameMs MEMBER readbackPerFrameMs FINAL)
    Q_PROPERTY(double readbackCostMs MEMBER readbackCostMs FINAL)
    Q_PROPERTY(bool hasComposite MEMBER hasComposite FINAL)
    Q_PROPERTY(double compositePerFrameMs MEMBER compositePerFrameMs FINAL)
    Q_PROPERTY(double compositeCostMs MEMBER compositeCostMs FINAL)
    Q_PROPERTY(double frameBudgetMs MEMBER frameBudgetMs FINAL)
public:
    QString key;
    QString path;
    QString error;
    QString source;
    double sourceFps = 0.0;
    QString decoder;
    bool hardware = false;
    QString uploadPath;
    double decodePerFrameMs = 0.0;
    double readbackPerFrameMs = 0.0;
    double readbackCostMs = 0.0;
    bool hasComposite = false;
    double compositePerFrameMs = 0.0;
    double compositeCostMs = 0.0;
    double frameBudgetMs = 0.0;
    bool operator==(const BenchmarkResult &) const = default;
};

struct PlaybackDiagnosticsInfo
{
    Q_GADGET
    Q_PROPERTY(drift::DiagnosticsSection playback MEMBER playback FINAL)
    Q_PROPERTY(QList<drift::DiagnosticsHint> hints MEMBER hints FINAL)
public:
    DiagnosticsSection playback;
    QList<DiagnosticsHint> hints;
    bool operator==(const PlaybackDiagnosticsInfo &) const = default;
};

} // namespace drift

// Why the preview is not smooth, answered with measurements instead of guesses.
//
// "It stutters" has at least four unrelated causes in this pipeline — a cadence that beats
// against the display, a frame rate that doubles decode cost, a per-frame trip through system
// memory, and decode landing on the wrong GPU of a hybrid pair. They need completely different
// fixes and the symptom looks identical, so a bug report that only says "it stutters" cannot
// be acted on. This produces something that can.
//
// Shaped like DebugReport: a section of rows plus a plain-text rendering for the
// clipboard, so the dialog and the report format stay consistent with the one users already
// know how to send.
namespace PlaybackDiagnostics {

// Environment facts, the live counters, and hints drawn from both. Cheap — no decoding — so
// it is safe to call whenever the dialog opens.
drift::PlaybackDiagnosticsInfo collect(const PlaybackStats &stats, const drift::Project *project,
                                       double refreshRate);

// Times one clip through the preview stages so the expensive one can be named. Blocking and
// measured in seconds, not milliseconds: run it off the GUI thread.
//
// `path` empty measures the bundled 1080p60 clip, whose numbers are comparable between
// machines; pass a timeline clip to measure the reporter's own codec and resolution instead.
// The result's `key` is left empty for the caller to name.
drift::BenchmarkResult benchmarkClip(const QString &path, const QSize &canvas);

// The bundled clip, extracted to a temporary file because FFmpeg cannot open a qrc path.
// Empty if it could not be written.
QString bundledBenchmarkClip();

// `benchmarks` are the sweeps to append after the live rows, in order; empty before one has run.
QString formatPlainText(const drift::PlaybackDiagnosticsInfo &info,
                        const QList<drift::BenchmarkResult> &benchmarks);

} // namespace PlaybackDiagnostics
