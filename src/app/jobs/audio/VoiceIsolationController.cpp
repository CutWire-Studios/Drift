#include "app/jobs/audio/VoiceIsolationController.h"
#include "core/storage/StorageManager.h"

#include "app/editor/AppController.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/ml/audio/SeparateStems.h"
#include "engine/ml/audio/StemSeparator.h"

#include <QFile>
#include <QMetaObject>
#include <QtConcurrent>
#include <QUuid>

#include <algorithm>

VoiceIsolationController::VoiceIsolationController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
    , m_separate(drift::separateStemRange)
{
}

// ---- Voice isolation ------------------------------------------------------------------

bool VoiceIsolationController::available()
{
    // Deliberately only checks that the model files exist. This is reached from a QML binding, and
    // loading the ONNX session here would block the GUI thread.
    return drift::StemSeparator::modelPresent();
}

void VoiceIsolationController::cancel()
{
    if (m_running)
        m_cancel.storeRelaxed(1);
}

Expected<> VoiceIsolationController::renderAudio(const QString &path, drift::TimeUs srcIn,
                                                 drift::TimeUs span, const QString &vocalsPath,
                                                 const QString &accompanimentPath,
                                                 const QString &originalPath, double progressFrom,
                                                 double progressTo)
{
    const auto setProgress = [this](double fraction, const QString &status) {
        QMetaObject::invokeMethod(
            this,
            [this, fraction, status]() {
                m_progress = fraction;
                emit progressChanged();
                if (!status.isEmpty() && status != m_status) {
                    m_status = status;
                    emit statusChanged();
                }
            },
            Qt::QueuedConnection);
    };
    const auto span01 = [progressFrom, progressTo](double f) {
        return progressFrom + (progressTo - progressFrom) * std::clamp(f, 0.0, 1.0);
    };

    // The phase boundaries are separateStemRange's: decode, separation, write.
    const auto onProgress = [&](double f) {
        QString status;
        if (f < 0.05)
            status = tr("Getting voice isolation ready…");
        else if (f < 0.25)
            status = tr("Reading audio…");
        else if (f < 0.95)
            status = tr("Separating voice from music…");
        else if (f < 1.0)
            status = tr("Writing audio…");
        setProgress(span01(f), status);
        return m_cancel.loadRelaxed() == 0;
    };
    return m_separate(path, srcIn, srcIn + span, vocalsPath, accompanimentPath, onProgress,
                      originalPath);
}

// Both entry points share this: validate the clip, latch the busy state, and hand the work to a
// pool thread. `preview` bounds the render to a short window and reports the trio of files rather
// than touching the project.
void VoiceIsolationController::preview(int trackIndex, int clipIndex, double atSeconds)
{
    if (m_running) {
        m_app->setLastMessage(tr("Voice isolation already in progress"), QStringLiteral("warning"));
        return;
    }
    if (trackIndex < 0 || trackIndex >= m_app->m_project.tracks().size())
        return;
    const drift::Track &track = m_app->m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Clip clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Audio && clip.type != drift::ClipType::Video) {
        m_app->setLastMessage(tr("Select a video or audio clip"), QStringLiteral("warning"));
        return;
    }
    if (clip.path.isEmpty() || clip.srcOut <= clip.srcIn) {
        m_app->setLastMessage(tr("Clip has no audio"), QStringLiteral("warning"));
        return;
    }

    // Same reason as the export, subtitle and segmentation jobs: playback would drive the decode
    // pool from a second thread while this walks it.
    m_app->setPlaying(false);

    // Eight seconds is enough to judge the result and short enough that dragging the window along
    // the clip stays responsive.
    constexpr drift::TimeUs kPreviewSpan = 8 * drift::kUsPerSecond;
    const drift::TimeUs clipSpan = clip.srcOut - clip.srcIn;
    const drift::TimeUs offset =
        qBound<drift::TimeUs>(0, drift::secondsToUs(atSeconds) * clip.effectiveSpeed(),
                              std::max<drift::TimeUs>(0, clipSpan - 1));
    const drift::TimeUs from = clip.srcIn + offset;
    const drift::TimeUs span = std::min(kPreviewSpan, clip.srcOut - from);

    m_cancel.storeRelaxed(0);
    m_progress = 0.0;
    emit progressChanged();
    m_status = tr("Starting…");
    emit statusChanged();
    m_running = true;
    emit runningChanged();

    const QString path = clip.path;
    const QString vocalsPath = drift::storage::newFile(drift::storage::Location::Stems, {}, QStringLiteral("-preview-vocals.flac"));
    const QString accompanimentPath = drift::storage::newFile(drift::storage::Location::Stems, {}, QStringLiteral("-preview-instrumental.flac"));
    const QString origPath = drift::storage::newFile(drift::storage::Location::Stems, {}, QStringLiteral("-preview-original.flac"));
    if (vocalsPath.isEmpty() || accompanimentPath.isEmpty() || origPath.isEmpty()) {
        m_running = false;
        emit runningChanged();
        m_app->setLastMessage(tr("Could not create a preview file"), QStringLiteral("error"));
        return;
    }

    (void)QtConcurrent::run([this, path, from, span, vocalsPath, accompanimentPath, origPath]() {
        const auto rendered =
            renderAudio(path, from, span, vocalsPath, accompanimentPath, origPath, 0.0, 1.0);
        const bool ok = rendered.has_value();
        const QString error = ok ? QString() : rendered.error();
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, vocalsPath, accompanimentPath, origPath]() {
                m_running = false;
                emit runningChanged();
                m_progress = ok ? 1.0 : 0.0;
                emit progressChanged();
                m_status = ok ? tr("Ready") : error;
                emit statusChanged();
                if (!ok) {
                    QFile::remove(vocalsPath);
                    QFile::remove(accompanimentPath);
                    QFile::remove(origPath);
                    m_app->setLastMessage(error, QStringLiteral("error"));
                    emit finished(false, error);
                    return;
                }
                // Retire the trio this one replaces, only once the new trio is safely on disk.
                if (!m_previewVocals.isEmpty())
                    QFile::remove(m_previewVocals);
                if (!m_previewAccompaniment.isEmpty())
                    QFile::remove(m_previewAccompaniment);
                if (!m_previewOriginal.isEmpty())
                    QFile::remove(m_previewOriginal);
                m_previewVocals = vocalsPath;
                m_previewAccompaniment = accompanimentPath;
                m_previewOriginal = origPath;
                emit previewReady(origPath, vocalsPath, accompanimentPath);
            },
            Qt::QueuedConnection);
    });
}

void VoiceIsolationController::apply(int trackIndex, int clipIndex, const QString &stem)
{
    if (m_running) {
        m_app->setLastMessage(tr("Voice isolation already in progress"), QStringLiteral("warning"));
        return;
    }
    if (trackIndex < 0 || trackIndex >= m_app->m_project.tracks().size())
        return;
    const drift::Track &track = m_app->m_project.tracks().at(trackIndex);
    if (clipIndex < 0 || clipIndex >= track.clips.size())
        return;

    const drift::Clip clip = track.clips.at(clipIndex);
    if (clip.type != drift::ClipType::Audio && clip.type != drift::ClipType::Video) {
        m_app->setLastMessage(tr("Select a video or audio clip"), QStringLiteral("warning"));
        return;
    }
    if (clip.path.isEmpty() || clip.srcOut <= clip.srcIn) {
        m_app->setLastMessage(tr("Clip has no audio"), QStringLiteral("warning"));
        return;
    }

    if (stem != QLatin1String("vocals") && stem != QLatin1String("accompaniment")) {
        m_app->setLastMessage(tr("Invalid stem selection"), QStringLiteral("warning"));
        return;
    }

    m_app->setPlaying(false);

    m_cancel.storeRelaxed(0);
    m_progress = 0.0;
    emit progressChanged();
    m_status = tr("Starting…");
    emit statusChanged();
    m_running = true;
    emit runningChanged();
    m_app->setLastMessage(stem == QLatin1String("vocals") ? tr("Isolating voice…")
                                                           : tr("Removing vocals…"));

    const QString path = clip.path;
    const drift::TimeUs srcIn = clip.srcIn;
    const drift::TimeUs span = clip.srcOut - clip.srcIn;
    // Resolved by id at the end rather than by index: the timeline can be edited while the job
    // runs, and a stale index would attach the audio to the wrong clip.
    const QString clipId = clip.id;

    // Only the chosen stem is written; the separation produces both either way, so the other is
    // simply not asked for.
    const bool keepVocals = stem == QLatin1String("vocals");
    const QString outPath = drift::storage::newFile(drift::storage::Location::Stems, {}, QStringLiteral(".flac"));
    if (outPath.isEmpty()) {
        m_running = false;
        emit runningChanged();
        m_app->setLastMessage(tr("Could not create an output file"), QStringLiteral("error"));
        return;
    }

    (void)QtConcurrent::run([this, path, srcIn, span, outPath, keepVocals, clipId, stem]() {
        const auto rendered = renderAudio(path, srcIn, span, keepVocals ? outPath : QString(),
                                          keepVocals ? QString() : outPath, QString(), 0.0, 1.0);
        const bool ok = rendered.has_value();
        const QString error = ok ? QString() : rendered.error();
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, outPath, clipId, stem]() {
                m_running = false;
                emit runningChanged();
                m_progress = ok ? 1.0 : 0.0;
                emit progressChanged();
                m_status = ok ? tr("Done") : error;
                emit statusChanged();
                if (!ok) {
                    QFile::remove(outPath);
                    m_app->setLastMessage(error, QStringLiteral("error"));
                    emit finished(false, error);
                    return;
                }
                finalize(clipId, outPath, stem);
            },
            Qt::QueuedConnection);
    });
}

void VoiceIsolationController::finalize(const QString &clipId, const QString &audioPath,
                                        const QString &stem)
{
    int trackIndex = -1;
    int clipIndex = -1;
    for (int t = 0; t < m_app->m_project.tracks().size() && trackIndex < 0; ++t) {
        const drift::Track &track = m_app->m_project.tracks().at(t);
        for (int c = 0; c < track.clips.size(); ++c) {
            if (track.clips.at(c).id == clipId) {
                trackIndex = t;
                clipIndex = c;
                break;
            }
        }
    }
    if (trackIndex < 0) {
        // The clip was deleted while the job ran; the audio has nothing to attach to.
        QFile::remove(audioPath);
        const QString message = QStringLiteral("The clip no longer exists");
        m_app->setLastMessage(message, QStringLiteral("error"));
        emit finished(false, message);
        return;
    }

    const drift::Project before = m_app->m_project;
    const drift::Clip source = m_app->m_project.tracks().at(trackIndex).clips.at(clipIndex);

    // Everything about the clip carries over except the media it points at. srcIn/srcOut rebase
    // because the render already baked in the source window, while speed and reverse stay — the
    // render is in the source's time base, so the new clip lines up with the original.
    drift::Clip clip = source;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    clip.linkId.clear();
    clip.assetId.clear();
    clip.path = audioPath;
    clip.thumbnailPath.clear();
    clip.filmstripPath.clear();
    clip.type = drift::ClipType::Audio;
    clip.mask = drift::Mask{};
    clip.srcIn = 0;
    clip.srcOut = source.srcOut - source.srcIn;

    const bool keepVocals = stem == QLatin1String("vocals");
    clip.name = (source.name.isEmpty() ? tr("Clip") : source.name)
                + (keepVocals ? tr(" (voice)") : tr(" (backing track)"));

    const int newTrack =
        drift::insertTrackAboveForClipType(m_app->m_project, trackIndex, drift::ClipType::Audio);
    m_app->m_project.tracks()[newTrack].clips.append(clip);

    const QString done = keepVocals ? tr("Voice isolated") : tr("Vocals removed");
    m_app->pushProjectEdit(before, keepVocals ? tr("Isolate voice") : tr("Remove vocals"));
    m_app->finishEdit(done);
    m_app->selectClip(newTrack, m_app->m_project.tracks().at(newTrack).clips.size() - 1);
    m_app->setLastMessage(done, QStringLiteral("success"));
    emit finished(true, done);
}

#include "moc_VoiceIsolationController.cpp"
