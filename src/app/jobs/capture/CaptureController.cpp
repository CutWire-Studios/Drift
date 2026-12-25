#include "app/jobs/capture/CaptureController.h"

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "core/animation/AutoZoom.h"
#include "core/input/InputLog.h"
#include "core/project/media/MediaAsset.h"
#include "engine/capture/CaptureDevices.h"
#include "engine/capture/CaptureWriter.h"
#include "engine/capture/RecordingLocation.h"
#include "engine/capture/ScreenCaptureSource.h"
#include "engine/capture/SystemAudioSource.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>
#include <QtConcurrentRun>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMediaDevices>
#include <QSettings>
#include <QUrl>

#include <cstring>
#include <utility>
#include <vector>

namespace {

// 48 kHz stereo: what every capture device offers, and what the AAC encoder wants anyway.
constexpr int kAudioRate = 48000;
constexpr int kAudioChannels = 2;

QAudioDevice audioWithId(const QString &id)
{
    if (id.isEmpty())
        return {};
    const QList<QAudioDevice> devices = QMediaDevices::audioInputs();
    for (const QAudioDevice &device : devices) {
        if (QString::fromUtf8(device.id()) == id)
            return device;
    }
    return {};
}

} // namespace

struct CaptureController::Impl
{
    AppController *app = nullptr;
    CaptureController *owner = nullptr;

    QList<drift::CameraDevice> cameras;
    bool scanningCameras = false;
    bool rescanCameras = false;

    std::unique_ptr<drift::ScreenCaptureSource> source;
    std::unique_ptr<drift::CaptureWriter> writer;
    std::unique_ptr<QAudioSource> audio;
    QIODevice *audioDevice = nullptr;
    QAudioFormat audioFormat;
    std::unique_ptr<drift::SystemAudioSource> systemAudio;

    QString path;
    // Normalized crop to apply to the imported asset, empty for a whole-screen recording.
    QRectF region;
    QString statusText;
    double seconds = 0.0;
    bool recording = false;
    bool writerOpen = false;
    bool discard = false;
    int fps = 30;

    // Scratch for the pull from the audio device, reused so a 10 ms callback does not allocate.
    std::vector<char> audioScratch;
    std::vector<float> audioFloats;

    void setStatus(const QString &text)
    {
        if (statusText == text)
            return;
        statusText = text;
        emit owner->statusChanged();
    }

    // Where this recording should be written, honouring the Settings choice and reporting when it
    // could not be met.
    QString resolveOutputPath(const QString &kind);

    bool startAudio(const QString &audioInputId);
    bool startSystemAudio();
    // Shared by the screen and camera paths: open the writer at the size the source reported and
    // start whichever audio was asked for.
    void beginWriting(const QSize &size, const QString &audioInputId, bool wantSystemAudio);
    void pullAudio();
    void teardown();
    void finishRecording();
    void applyRegionCrop(const QString &mediaPath, const QRectF &crop);
};

QString CaptureController::Impl::resolveOutputPath(const QString &kind)
{
    QSettings settings;
    const QString modeText =
        settings.value(QStringLiteral("capture/location")).toString().trimmed();
    const drift::RecordingLocation mode =
        drift::recordingLocationFromString(modeText).value_or(drift::RecordingLocation::Movies);
    const QString folder = settings.value(QStringLiteral("capture/folder")).toString();

    const QString fileName = drift::recordingFileName(kind, QDateTime::currentDateTime(),
                                                      QStringLiteral("mp4"));
    const drift::RecordingTarget target =
        drift::chooseRecordingTarget(mode, folder,
                                     app->projectFile() ? app->projectFile()->currentProjectPath()
                                                        : QString(),
                                     fileName);

    // Said out loud, because the recording is about to go somewhere other than where the user
    // asked, and finding it later is their problem otherwise.
    if (target.folderUnavailable) {
        app->setLastMessage(
            tr("The folder for recordings isn't available, so this one goes to your Movies "
               "folder."),
            QStringLiteral("warning"));
    } else if (target.projectUnavailable) {
        app->setLastMessage(
            tr("Save the project to keep recordings beside it. This one goes to your Movies "
               "folder."),
            QStringLiteral("warning"));
    }
    return target.path;
}

bool CaptureController::Impl::startAudio(const QString &audioInputId)
{
    const QAudioDevice device = audioWithId(audioInputId);
    if (device.isNull())
        return false;

    QAudioFormat format;
    format.setSampleRate(kAudioRate);
    format.setChannelCount(kAudioChannels);
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format)) {
        // Int16 is the format every device supports when float is refused; it is converted on the
        // way through rather than asking the encoder to deal with two layouts.
        format.setSampleFormat(QAudioFormat::Int16);
        if (!device.isFormatSupported(format))
            format = device.preferredFormat();
    }
    if (format.channelCount() < 1 || format.sampleRate() < 8000)
        return false;

    audioFormat = format;
    audio = std::make_unique<QAudioSource>(device, format);
    audioDevice = audio->start();
    if (!audioDevice) {
        audio.reset();
        return false;
    }
    QObject::connect(audioDevice, &QIODevice::readyRead, owner, [this] { pullAudio(); });
    return true;
}

bool CaptureController::Impl::startSystemAudio()
{
    systemAudio = drift::makeSystemAudioSource(owner);
    if (!systemAudio)
        return false;
    QObject::connect(systemAudio.get(), &drift::SystemAudioSource::samples, owner,
                     [this](const QVector<float> &interleaved) {
                         if (!writerOpen || !writer || interleaved.isEmpty())
                             return;
                         (void)writer->writeAudio(interleaved.constData(),
                                                  interleaved.size() / kAudioChannels);
                     });
    QObject::connect(systemAudio.get(), &drift::SystemAudioSource::failed, owner,
                     [this](const QString &message) {
                         // Not fatal: the picture is still being recorded, and losing the take
                         // over a sound device would be worse than losing the sound.
                         app->setLastMessage(message, QStringLiteral("warning"));
                     });
    if (!systemAudio->start(kAudioRate, kAudioChannels)) {
        systemAudio.reset();
        return false;
    }
    return true;
}

void CaptureController::Impl::beginWriting(const QSize &size, const QString &audioInputId,
                                           bool wantSystemAudio)
{
    drift::CaptureWriter::Settings settings;
    // Rounded down to even: a monitor or a camera can report an odd dimension, and H.264's
    // half-resolution chroma planes refuse it.
    settings.size = QSize(size.width() - size.width() % 2, size.height() - size.height() % 2);
    settings.fps = fps;
    settings.audio = wantSystemAudio || !audioInputId.isEmpty();
    settings.audioSampleRate = kAudioRate;
    settings.audioChannels = kAudioChannels;

    writer = std::make_unique<drift::CaptureWriter>();
    if (const auto r = writer->open(path, settings); !r) {
        writer.reset();
        if (source)
            source->stop();
        recording = false;
        emit owner->recordingChanged();
        app->setLastMessage(r.error(), QStringLiteral("error"));
        emit owner->failed(r.error());
        return;
    }
    writerOpen = true;

    if (wantSystemAudio) {
        if (!startSystemAudio()) {
            app->setLastMessage(tr("The computer's sound could not be recorded, so this "
                                   "recording has no audio."),
                                QStringLiteral("warning"));
        }
    } else if (!audioInputId.isEmpty() && !startAudio(audioInputId)) {
        // Not fatal: a picture with no sound beats refusing the take outright.
        app->setLastMessage(tr("That microphone could not be opened, so this recording has no "
                               "sound."),
                            QStringLiteral("warning"));
    }
    setStatus(tr("Recording"));
}

void CaptureController::Impl::pullAudio()
{
    if (!audioDevice || !writerOpen || !writer)
        return;

    const qint64 available = audioDevice->bytesAvailable();
    if (available <= 0)
        return;
    audioScratch.resize(size_t(available));
    const qint64 read = audioDevice->read(audioScratch.data(), available);
    if (read <= 0)
        return;

    const int channels = audioFormat.channelCount();
    const int bytesPerSample = audioFormat.bytesPerSample();
    if (channels <= 0 || bytesPerSample <= 0)
        return;
    const int frames = int(read / (bytesPerSample * channels));
    if (frames <= 0)
        return;

    audioFloats.resize(size_t(frames) * size_t(kAudioChannels));
    for (int frame = 0; frame < frames; ++frame) {
        for (int channel = 0; channel < kAudioChannels; ++channel) {
            // A mono device feeds both sides rather than leaving one silent, which is what a
            // headset microphone would otherwise sound like after the recording is placed.
            const int sourceChannel = channel < channels ? channel : 0;
            const char *sample =
                audioScratch.data() + (size_t(frame) * size_t(channels) + size_t(sourceChannel))
                                          * size_t(bytesPerSample);
            float value = 0.0f;
            if (audioFormat.sampleFormat() == QAudioFormat::Float) {
                std::memcpy(&value, sample, sizeof(float));
            } else if (audioFormat.sampleFormat() == QAudioFormat::Int16) {
                qint16 raw = 0;
                std::memcpy(&raw, sample, sizeof(qint16));
                value = float(raw) / 32768.0f;
            } else if (audioFormat.sampleFormat() == QAudioFormat::Int32) {
                qint32 raw = 0;
                std::memcpy(&raw, sample, sizeof(qint32));
                value = float(double(raw) / 2147483648.0);
            } else if (audioFormat.sampleFormat() == QAudioFormat::UInt8) {
                value = (float(quint8(*sample)) - 128.0f) / 128.0f;
            }
            audioFloats[size_t(frame) * size_t(kAudioChannels) + size_t(channel)] = value;
        }
    }

    (void)writer->writeAudio(audioFloats.data(), frames);
}

void CaptureController::Impl::teardown()
{
    if (audio) {
        audio->stop();
        audio.reset();
    }
    audioDevice = nullptr;
    if (systemAudio) {
        systemAudio->stop();
        systemAudio.reset();
    }
    if (source) {
        source->stop();
        source.reset();
    }
    writer.reset();
    writerOpen = false;
}

// Puts the requested region on the imported asset, so every clip placed from the recording starts
// cropped to it. Not burnt into the pixels: the user keeps the whole frame to re-crop from, which
// also means a region that turns out to be slightly wrong is a drag rather than a re-record.
void CaptureController::Impl::applyRegionCrop(const QString &mediaPath, const QRectF &crop)
{
    QHash<QString, drift::MediaAsset> &assets = app->m_project.assets();
    for (auto it = assets.begin(); it != assets.end(); ++it) {
        if (it->path != mediaPath)
            continue;
        it->sourceFrame = crop;
        // No undo step: the asset was created by this import, which is not undoable either (see
        // undoExemptOps), so there is no earlier state to return to.
        return;
    }
}

void CaptureController::Impl::finishRecording()
{
    const QString file = path;
    const bool keep = !discard;

    if (writer && writerOpen) {
        if (keep) {
            if (const auto r = writer->finish(); !r) {
                teardown();
                recording = false;
                emit owner->recordingChanged();
                setStatus(r.error());
                app->setLastMessage(r.error(), QStringLiteral("error"));
                emit owner->failed(r.error());
                return;
            }
        } else {
            writer->abort();
        }
    }
    teardown();

    recording = false;
    emit owner->recordingChanged();

    if (!keep) {
        if (!file.isEmpty())
            QFile::remove(file);
        setStatus(QString());
        return;
    }

    if (file.isEmpty() || !QFile::exists(file)) {
        const QString message = tr("The recording did not produce a file.");
        setStatus(message);
        app->setLastMessage(message, QStringLiteral("error"));
        emit owner->failed(message);
        return;
    }

    setStatus(QString());
    const QRectF crop = region;
    region = QRectF();
    if (AssetLibrary *library = app->assetLibrary()) {
        library->importUrls({QUrl::fromLocalFile(file)});
        if (!crop.isEmpty())
            applyRegionCrop(file, crop);
    }
    app->setLastMessage(tr("Recording saved and added to the bin"), QStringLiteral("success"));
    emit owner->finished(file);
}

CaptureController::CaptureController(AppController *app, QObject *parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
    d->app = app;
    d->owner = this;
    refreshCameras();
}

CaptureController::~CaptureController()
{
    // Never leave a half-written file behind on shutdown: abort() removes the ".part".
    if (d->writer && d->writerOpen)
        d->writer->abort();
    d->teardown();
}

bool CaptureController::recording() const
{
    return d->recording;
}

double CaptureController::recordedSeconds() const
{
    return d->seconds;
}

QString CaptureController::status() const
{
    return d->statusText;
}

bool CaptureController::screenAvailable() const
{
    // Built and thrown away: whether a backend exists is a property of the running session, not
    // of the build, and this is the only honest way to ask.
    return drift::makeScreenCaptureSource() != nullptr;
}

bool CaptureController::cameraAvailable() const
{
    return !d->cameras.isEmpty();
}

void CaptureController::refreshCameras()
{
    if (d->scanningCameras) {
        d->rescanCameras = true;
        return;
    }
    d->scanningCameras = true;
    // The continuation runs on this thread, and is dropped if the controller is destroyed first;
    // the scan itself touches nothing of ours.
    QtConcurrent::run(&drift::CaptureDevices::cameras)
        .then(this, [this](const QList<drift::CameraDevice> &cameras) {
            d->scanningCameras = false;
            if (cameras != d->cameras) {
                d->cameras = cameras;
                emit camerasChanged();
            }
            if (std::exchange(d->rescanCameras, false))
                refreshCameras();
        });
}

bool CaptureController::platformChoosesScreen() const
{
    const auto probe = drift::makeScreenCaptureSource();
    return probe && probe->capabilities().platformChoosesSource;
}

QList<drift::CameraDevice> CaptureController::cameras() const
{
    return d->cameras;
}

QList<drift::AudioInputDevice> CaptureController::audioInputs() const
{
    return drift::CaptureDevices::audioInputs();
}

QString CaptureController::systemAudioInput() const
{
    return drift::CaptureDevices::firstLoopbackInput();
}

bool CaptureController::systemAudioAvailable() const
{
    // Built and dropped: whether a sound server is reachable is a property of the session.
    return drift::makeSystemAudioSource() != nullptr;
}

bool CaptureController::recordScreen(const QString &audioInputId, int fps, bool systemAudio,
                                     const QRectF &region)
{
    if (d->recording) {
        d->app->setLastMessage(tr("A recording is already running."), QStringLiteral("warning"));
        return false;
    }
    auto source = drift::makeScreenCaptureSource(this);
    if (!source) {
        const QString message =
            tr("Drift cannot record the screen on this system. On Linux this needs "
               "xdg-desktop-portal and PipeWire.");
        d->app->setLastMessage(message, QStringLiteral("error"));
        return false;
    }
    d->source = std::move(source);

    drift::CaptureRequest request;
    // Region is a screen capture that gets cropped: no platform offers a rectangle grab, and on
    // Wayland the source is not even ours to choose.
    request.source = region.isEmpty() ? drift::CaptureSource::Screen : drift::CaptureSource::Region;
    request.fps = drift::clampCaptureFps(fps);
    d->fps = request.fps;
    d->region = region.intersected(QRectF(0.0, 0.0, 1.0, 1.0));

    d->path = d->resolveOutputPath(tr("Screen"));
    if (d->path.isEmpty()) {
        d->source.reset();
        d->app->setLastMessage(tr("There is nowhere to save the recording."),
                               QStringLiteral("error"));
        return false;
    }
    request.outputPath = d->path;

    // Connected before start, because the portal can answer — or be cancelled — immediately.
    connect(d->source.get(), &drift::ScreenCaptureSource::started, this,
            [this, audioInputId, systemAudio](const QSize &size) {
                d->beginWriting(size, audioInputId, systemAudio);
            });
    connect(d->source.get(), &drift::ScreenCaptureSource::frame, this,
            [this](const QImage &image, drift::TimeUs timestampUs) {
                if (!d->writerOpen || !d->writer)
                    return;
                (void)d->writer->writeVideoFrame(image, timestampUs);
                const double seconds = double(timestampUs) / double(drift::kUsPerSecond);
                if (seconds - d->seconds >= 0.1) {
                    d->seconds = seconds;
                    emit recordedSecondsChanged();
                }
            });
    connect(d->source.get(), &drift::ScreenCaptureSource::failed, this,
            [this](const QString &message) {
                d->discard = true;
                d->finishRecording();
                d->app->setLastMessage(message, QStringLiteral("error"));
                emit failed(message);
            });
    connect(d->source.get(), &drift::ScreenCaptureSource::stopped, this, [this] {
        // The portal reports this when the user cancels the picker or revokes the share, so it
        // has to finalize whatever was written rather than assume stop() did.
        if (d->recording)
            d->finishRecording();
    });

    d->discard = false;
    d->seconds = 0.0;
    d->recording = true;
    emit recordingChanged();
    emit recordedSecondsChanged();
    d->setStatus(platformChoosesScreen() ? tr("Waiting for you to choose what to share…")
                                         : tr("Starting…"));
    d->source->start(request);
    return true;
}

bool CaptureController::recordCamera(const QString &cameraId,
                                     const QString &audioInputId, int fps, bool systemAudio)
{
    if (d->recording) {
        d->app->setLastMessage(tr("A recording is already running."), QStringLiteral("warning"));
        return false;
    }
    auto source = drift::makeCameraCaptureSource(this);
    if (!source) {
        d->app->setLastMessage(tr("No camera is connected."), QStringLiteral("error"));
        return false;
    }

    // The camera shares the screen path's wiring entirely; only the request differs.
    d->source = std::move(source);
    drift::CaptureRequest request;
    request.source = drift::CaptureSource::Camera;
    request.cameraId = cameraId;
    request.fps = drift::clampCaptureFps(fps);
    d->fps = request.fps;

    d->path = d->resolveOutputPath(tr("Camera"));
    if (d->path.isEmpty()) {
        d->source.reset();
        d->app->setLastMessage(tr("There is nowhere to save the recording."),
                               QStringLiteral("error"));
        return false;
    }
    request.outputPath = d->path;

    connect(d->source.get(), &drift::ScreenCaptureSource::started, this,
            [this, audioInputId, systemAudio](const QSize &size) {
                d->beginWriting(size, audioInputId, systemAudio);
            });
    connect(d->source.get(), &drift::ScreenCaptureSource::frame, this,
            [this](const QImage &image, drift::TimeUs timestampUs) {
                if (!d->writerOpen || !d->writer)
                    return;
                (void)d->writer->writeVideoFrame(image, timestampUs);
                const double seconds = double(timestampUs) / double(drift::kUsPerSecond);
                if (seconds - d->seconds >= 0.1) {
                    d->seconds = seconds;
                    emit recordedSecondsChanged();
                }
            });
    connect(d->source.get(), &drift::ScreenCaptureSource::failed, this,
            [this](const QString &message) {
                d->discard = true;
                d->finishRecording();
                d->app->setLastMessage(message, QStringLiteral("error"));
                emit failed(message);
            });

    d->discard = false;
    d->seconds = 0.0;
    d->recording = true;
    emit recordingChanged();
    emit recordedSecondsChanged();
    d->setStatus(tr("Starting…"));
    d->source->start(request);
    return true;
}

bool CaptureController::hasInputLog(int trackIndex, int clipIndex) const
{
    if (!d->app->isValidClipIndex(trackIndex, clipIndex))
        return false;
    const drift::Clip &clip = d->app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const QString sidecar = drift::inputLogPathFor(clip.path);
    return !sidecar.isEmpty() && QFileInfo::exists(sidecar);
}

int CaptureController::applyAutoZoom(int trackIndex, int clipIndex, double zoom)
{
    if (!d->app->isValidClipIndex(trackIndex, clipIndex))
        return 0;

    const drift::Clip clip = d->app->m_project.tracks().at(trackIndex).clips.at(clipIndex);
    const QString sidecar = drift::inputLogPathFor(clip.path);
    if (sidecar.isEmpty() || !QFileInfo::exists(sidecar)) {
        d->app->setLastMessage(tr("This clip has no recorded mouse activity to zoom to. Only "
                                  "screen recordings Drift made carry it."),
                               QStringLiteral("warning"));
        return 0;
    }

    drift::InputLog log;
    const auto loaded = drift::readInputLog(sidecar, &log);
    if (!loaded || log.isEmpty()) {
        const QString error = loaded ? QString() : loaded.error();
        d->app->setLastMessage(error.isEmpty()
                                   ? tr("This clip's recorded mouse activity is empty.")
                                   : error,
                               QStringLiteral("warning"));
        return 0;
    }

    drift::AutoZoomOptions options;
    options.zoom = zoom;
    // frameW/frameH of 0 means the clip fills the canvas, which is what a screen recording of the
    // whole screen does.
    options.frame = QSizeF(clip.frameW > 0.0 ? clip.frameW : d->app->m_project.width(),
                           clip.frameH > 0.0 ? clip.frameH : d->app->m_project.height());
    // Where the clip rests now, so a recording the user has already placed off-centre zooms about
    // where it sits rather than snapping to the middle. An empty track means the canvas centre.
    options.restPosition =
        QPointF(clip.positionX.isEmpty() ? d->app->m_project.width() / 2.0
                                         : clip.positionX.evaluateAt(0),
                clip.positionY.isEmpty() ? d->app->m_project.height() / 2.0
                                         : clip.positionY.evaluateAt(0));

    // The log is in recording time; the clip may have been trimmed, so shift into clip time and
    // let the generator drop whatever falls outside.
    QList<drift::InputEvent> points = log.presses();
    for (drift::InputEvent &point : points)
        point.timeUs -= clip.srcIn;

    const drift::AutoZoomTracks tracks =
        drift::autoZoomFromClicks(points, clip.timelineDuration, options);
    if (tracks.isEmpty()) {
        d->app->setLastMessage(tr("Nothing to zoom to in this part of the recording."),
                               QStringLiteral("warning"));
        return 0;
    }

    const bool replacedExisting = !clip.positionX.isEmpty() || !clip.scaleX.isEmpty();
    const drift::Project before = d->app->m_project;
    drift::Clip &target = d->app->m_project.tracks()[trackIndex].clips[clipIndex];
    target.positionX = tracks.positionX;
    target.positionY = tracks.positionY;
    target.scaleX = tracks.scaleX;
    target.scaleY = tracks.scaleY;

    // One key per zoom edge, so the count the user is told is zooms rather than keyframes.
    const int zooms = int(tracks.scaleX.keyframes().size());
    d->app->pushProjectEdit(before, tr("Zoom to clicks"));
    d->app->finishEdit(tr("Added %n zoom keyframe(s)", "", zooms));
    if (replacedExisting) {
        d->app->setLastMessage(tr("The clip's own position and scale keyframes were replaced. "
                                  "Undo brings them back."),
                               QStringLiteral("warning"));
    }
    return zooms;
}

void CaptureController::stop()
{
    if (!d->recording)
        return;
    d->discard = false;
    d->finishRecording();
}

void CaptureController::cancel()
{
    if (!d->recording)
        return;
    d->discard = true;
    d->finishRecording();
}
