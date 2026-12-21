#include "ui/preview/PreviewMediaPlayer.h"

#include "playback/AudioOutputChannel.h"
#include "playback/preview/PreviewMediaFetcher.h"

#include <QDebug>

#include <algorithm>

namespace {

constexpr int kPositionTickMs = 33;

QByteArray &sharedDeviceId()
{
    static QByteArray id;
    return id;
}

QList<PreviewMediaPlayer *> &livePlayers()
{
    static QList<PreviewMediaPlayer *> players;
    return players;
}

} // namespace

PreviewMediaPlayer::PreviewMediaPlayer(QObject *parent)
    : QObject(parent)
    , m_engine(std::make_unique<PreviewMediaEngine>())
{
    livePlayers().append(this);

    connect(m_engine.get(), &PreviewMediaEngine::opened, this,
            [this](quint64 token, qint64 durationUs, bool, bool) { onOpened(token, durationUs); });
    connect(m_engine.get(), &PreviewMediaEngine::frameReady, this, &PreviewMediaPlayer::onFrameReady);
    connect(m_engine.get(), &PreviewMediaEngine::primed, this, [this](quint64 token, bool usesAudio) {
        if (token == m_sourceToken && m_state == PlayingState && usesAudio && !m_audioStarted)
            startAudio();
    });
    connect(m_engine.get(), &PreviewMediaEngine::ended, this, &PreviewMediaPlayer::onEnded);
    connect(m_engine.get(), &PreviewMediaEngine::failed, this, [this](quint64 token, const QString &message) {
        if (token == m_sourceToken)
            setError(message);
    });

    m_positionTimer.setInterval(kPositionTickMs);
    connect(&m_positionTimer, &QTimer::timeout, this, &PreviewMediaPlayer::onPositionTick);
}

PreviewMediaPlayer::~PreviewMediaPlayer()
{
    livePlayers().removeAll(this);
    m_positionTimer.stop();
    if (m_fetchToken)
        PreviewMediaFetcher::instance()->abort(m_fetchToken);
    m_engine->setPlaying(false);
    // Blocking, so the audio callback cannot run into an engine that is going away.
    if (m_audio)
        m_audio->stop();
    m_audio.reset();
    m_engine.reset();
}

// Connected on first use: players of local files never need the download thread.
void PreviewMediaPlayer::startFetch(const QUrl &url)
{
    PreviewMediaFetcher *fetcher = PreviewMediaFetcher::instance();
    if (!m_fetcherConnected) {
        m_fetcherConnected = true;
        connect(fetcher, &PreviewMediaFetcher::ready, this, [this](quint64 token, const QString &path) {
            if (token != m_fetchToken)
                return;
            m_fetchToken = 0;
            m_engine->open(path, m_sourceToken);
            if (m_position > 0)
                m_engine->seek(m_position * 1000);
        });
        connect(fetcher, &PreviewMediaFetcher::failed, this, [this](quint64 token, const QString &message) {
            if (token != m_fetchToken)
                return;
            m_fetchToken = 0;
            setError(message);
        });
    }
    m_fetchToken = fetcher->fetch(url);
}

void PreviewMediaPlayer::setAudioDeviceId(const QByteArray &id)
{
    sharedDeviceId() = id;
    for (PreviewMediaPlayer *player : std::as_const(livePlayers())) {
        if (player->m_audio)
            player->m_audio->setDeviceId(id);
    }
}

qint64 PreviewMediaPlayer::position() const
{
    if (m_state == PlayingState)
        return m_engine->positionUs() / 1000;
    return m_position;
}

void PreviewMediaPlayer::setSource(const QUrl &url)
{
    if (url == m_source)
        return;

    if (m_fetchToken) {
        PreviewMediaFetcher::instance()->abort(m_fetchToken);
        m_fetchToken = 0;
    }
    m_engine->setPlaying(false);
    m_positionTimer.stop();
    stopAudio();
    ++m_sourceToken;
    m_source = url;
    m_position = 0;
    m_ended = false;
    m_lastTickMs = -1;
    if (m_duration != 0) {
        m_duration = 0;
        emit durationChanged();
    }
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit errorChanged();
    }
    setState(StoppedState);
    if (m_output)
        m_output->setFrame(nullptr);

    if (url.isEmpty()) {
        m_engine->open(QString(), m_sourceToken);
    } else if (url.isLocalFile()) {
        m_engine->open(url.toLocalFile(), m_sourceToken);
    } else if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")
               || url.scheme() == QLatin1String("content")) {
        // Nothing is open while this runs; the engine still holds any play() that arrives meanwhile.
        m_engine->open(QString(), m_sourceToken);
        startFetch(url);
    } else {
        m_engine->open(QString(), m_sourceToken);
        setError(tr("Unsupported preview source: %1").arg(url.toString()));
    }
    emit sourceChanged();
    emit positionChanged();
}

void PreviewMediaPlayer::setPosition(qint64 ms)
{
    if (m_source.isEmpty())
        return;
    ms = std::max<qint64>(0, ms);
    if (m_duration > 0)
        ms = std::min(ms, m_duration);
    m_position = ms;
    m_ended = false;
    m_engine->seek(ms * 1000);
    emit positionChanged();
}

void PreviewMediaPlayer::setLoops(int loops)
{
    if (loops == m_loops)
        return;
    m_loops = loops;
    m_engine->setLoops(loops == Infinite || loops > 1 ? loops : Once);
    emit loopsChanged();
}

void PreviewMediaPlayer::setMuted(bool muted)
{
    if (muted == m_muted)
        return;
    m_muted = muted;
    m_engine->setUseAudio(!muted);
    emit mutedChanged();
}

void PreviewMediaPlayer::setVideoOutput(PreviewVideoOutput *output)
{
    if (output == m_output)
        return;
    m_output = output;
    if (m_output)
        m_output->setFrame(m_engine->takeFrame());
    emit videoOutputChanged();
}

void PreviewMediaPlayer::setState(PlaybackState state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit playbackStateChanged();
}

void PreviewMediaPlayer::setError(const QString &message)
{
    qWarning("PreviewMediaPlayer: %s: %s", qUtf8Printable(m_source.toString()), qUtf8Printable(message));
    m_error = message;
    m_engine->setPlaying(false);
    m_positionTimer.stop();
    stopAudio();
    setState(StoppedState);
    emit errorChanged();
}

void PreviewMediaPlayer::play()
{
    if (m_state == PlayingState || m_source.isEmpty() || !m_error.isEmpty())
        return;
    if (m_ended || (m_duration > 0 && m_position >= m_duration)) {
        m_ended = false;
        m_position = 0;
        m_engine->seek(0);
    }
    setState(PlayingState);
    m_engine->setPlaying(true);
    m_positionTimer.start();
}

void PreviewMediaPlayer::pause()
{
    if (m_source.isEmpty() || !m_error.isEmpty() || m_state == PausedState)
        return;
    if (m_state == PlayingState)
        m_position = m_engine->positionUs() / 1000;
    m_engine->setPlaying(false);
    m_positionTimer.stop();
    stopAudio();
    setState(PausedState);
    emit positionChanged();
}

void PreviewMediaPlayer::stop()
{
    if (m_state == StoppedState && m_position == 0)
        return;
    m_engine->setPlaying(false);
    m_positionTimer.stop();
    stopAudio();
    m_position = 0;
    m_engine->seek(0);
    setState(StoppedState);
    emit positionChanged();
}

void PreviewMediaPlayer::ensureAudio()
{
    if (m_audio)
        return;
    m_audio = std::make_unique<AudioOutputChannel>(QStringLiteral("PreviewMediaAudio"), this);
    m_audio->setDeviceId(sharedDeviceId());
    AudioOutputChannel *channel = m_audio.get();
    m_audio->setFillCallback([this, channel](float *stereo, int frames) {
        m_engine->pullAudio(stereo, frames, channel->processedUSecs(), channel->deliveredUSecs());
        return frames;
    });
    connect(m_audio.get(), &AudioOutputChannel::sinkRebuilt, this, &PreviewMediaPlayer::onSinkRebuilt);
    connect(m_audio.get(), &AudioOutputChannel::errorOccurred, this, [this](const QString &message) {
        // The picture and the position carry on against the wall clock; only the sound is lost.
        qWarning("PreviewMediaPlayer: no audio: %s", qUtf8Printable(message));
        m_engine->setAudioFailed();
    });
    m_engine->setOutputRate(m_audio->sampleRate());
}

void PreviewMediaPlayer::startAudio()
{
    ensureAudio();
    m_audioStarted = true;
    m_startingAudio = true;
    m_audio->start();
    m_startingAudio = false;
}

void PreviewMediaPlayer::stopAudio()
{
    if (!m_audio || !m_audioStarted)
        return;
    m_audioStarted = false;
    m_audio->stop();
}

// The sink was opened again, so its played position restarted and whatever was queued is gone.
// Seeking to the heard position refills the ring at the (possibly new) rate and re-anchors the clock.
void PreviewMediaPlayer::onSinkRebuilt()
{
    const int rate = m_audio->sampleRate();
    if (m_startingAudio && rate == m_engine->outputRate())
        return;
    m_engine->setOutputRate(rate);
    if (m_state == PlayingState)
        m_engine->seek(m_engine->positionUs());
}

void PreviewMediaPlayer::onOpened(quint64 token, qint64 durationUs)
{
    if (token != m_sourceToken)
        return;
    m_duration = durationUs / 1000;
    emit durationChanged();
}

void PreviewMediaPlayer::onFrameReady(quint64 token)
{
    // Taking it also re-arms the engine's notification, so it is done for stale tokens too.
    const PreviewMediaFramePtr frame = m_engine->takeFrame();
    if (token == m_sourceToken && m_output)
        m_output->setFrame(frame);
}

void PreviewMediaPlayer::onEnded(quint64 token)
{
    if (token != m_sourceToken || m_state != PlayingState)
        return;
    m_positionTimer.stop();
    stopAudio();
    m_ended = true;
    m_position = m_duration > 0 ? m_duration : m_engine->positionUs() / 1000;
    setState(StoppedState);
    emit positionChanged();
}

void PreviewMediaPlayer::onPositionTick()
{
    if (m_state != PlayingState)
        return;
    const qint64 ms = m_engine->positionUs() / 1000;
    if (ms == m_lastTickMs)
        return;
    m_lastTickMs = ms;
    emit positionChanged();
}

#include "moc_PreviewMediaPlayer.cpp"
