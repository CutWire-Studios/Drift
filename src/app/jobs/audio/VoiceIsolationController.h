#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QAtomicInt>
#include <QObject>
#include <QString>

#include <functional>

class AppController;

// Voice isolation (Kim Vocal 2 stem separation), reached from QML as EditorState.voiceIsolation.
class VoiceIsolationController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged FINAL)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)

public:
    explicit VoiceIsolationController(AppController *app, QObject *parent = nullptr);

    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    QString status() const { return m_status; }

    // Voice isolation (Kim Vocal 2 stem separation). preview renders a short window three ways -
    // the original, the voice alone and the backing track alone - so the result can be auditioned
    // before anything is committed; apply renders the whole clip and adds it to the timeline.
    Q_INVOKABLE bool available();
    Q_INVOKABLE void preview(int trackIndex, int clipIndex, double atSeconds);
    Q_INVOKABLE void apply(int trackIndex, int clipIndex, const QString &stem);
    Q_INVOKABLE void cancel();

    // drift::separateStemRange's signature. Runs on a worker thread. Tests swap in a fake so a
    // job can be completed or cancelled on cue without the model.
    using Separator = std::function<Expected<>(const QString &input, drift::TimeUs inUs, drift::TimeUs outUs,
                                               const QString &vocalsFlac, const QString &accompanimentFlac,
                                               const std::function<bool(double)> &onProgress,
                                               const QString &originalFlac)>;
    void setSeparator(Separator separator) { m_separate = std::move(separator); }

signals:
    void runningChanged();
    void progressChanged();
    void statusChanged();
    void previewReady(const QString &originalPath, const QString &vocalsPath,
                      const QString &accompanimentPath);
    void finished(bool ok, const QString &message);

private:
    void finalize(const QString &clipId, const QString &audioPath, const QString &stem);
    // Shared body of the two voice isolation jobs: decodes [srcIn, srcIn + span) of `path`,
    // runs stem separation to produce three files (original, vocals, accompaniment), and writes
    // the result. Runs on a worker thread. `originalPathOut` is written only when non-empty,
    // for the preview's three-way source. For apply, one of vocalsPath/accompanimentPath is
    // the output file and the other is empty.
    [[nodiscard]] Expected<> renderAudio(const QString &path, drift::TimeUs srcIn,
                                         drift::TimeUs span, const QString &vocalsPath,
                                         const QString &accompanimentPath, const QString &originalPath,
                                         double progressFrom, double progressTo);

    AppController *m_app = nullptr;
    Separator m_separate;
    bool m_running = false;
    double m_progress = 0.0;
    QString m_status;
    QAtomicInt m_cancel = 0;
    // The preview trio currently on offer. Dragging the preview window along a clip re-renders
    // repeatedly, so each trio is deleted as the next supersedes it.
    QString m_previewVocals;
    QString m_previewAccompaniment;
    QString m_previewOriginal;
};
