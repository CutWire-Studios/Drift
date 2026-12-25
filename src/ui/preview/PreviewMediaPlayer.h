#pragma once

#include "playback/preview/PreviewMediaEngine.h"
#include "ui/preview/PreviewVideoOutput.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <memory>

class AudioOutputChannel;

// Plays a short audio or video file for the places that audition media while the user edits:
// marketplace and stock previews, A/B takes, thumbnails that play on hover. It replaces
// QtMultimedia's MediaPlayer, keeping the names QML already used, so several can run at once next
// to the timeline without sharing its decode workers.
//
// Sources: a local file, or an http(s) or content:// URL, which is fetched to the preview cache
// first. Nothing here blocks the GUI thread: opening, decoding and downloading all happen
// elsewhere, and the state properties report what was asked for, so play() straight after setting
// `source` starts as soon as the file is ready.
class PreviewMediaPlayer : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged FINAL)
    Q_PROPERTY(PlaybackState playbackState READ playbackState NOTIFY playbackStateChanged FINAL)
    // Milliseconds. Writing seeks, in any state; while stopped or paused the picture follows.
    Q_PROPERTY(qint64 position READ position WRITE setPosition NOTIFY positionChanged FINAL)
    // Milliseconds; 0 until the file is open.
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged FINAL)
    // How many times a play() runs through the file; Infinite repeats until stopped.
    Q_PROPERTY(int loops READ loops WRITE setLoops NOTIFY loopsChanged FINAL)
    // No sound, and no audio device opened. Takes effect at the next play().
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged FINAL)
    Q_PROPERTY(PreviewVideoOutput *videoOutput READ videoOutput WRITE setVideoOutput NOTIFY videoOutputChanged FINAL)
    // Why the source could not be played (download or decode failure); empty when it can.
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged FINAL)

public:
    enum PlaybackState { StoppedState, PlayingState, PausedState };
    Q_ENUM(PlaybackState)
    enum Loops { Infinite = -1, Once = 1 };
    Q_ENUM(Loops)

    explicit PreviewMediaPlayer(QObject *parent = nullptr);
    ~PreviewMediaPlayer() override;

    QUrl source() const { return m_source; }
    void setSource(const QUrl &url);
    PlaybackState playbackState() const { return m_state; }
    qint64 position() const;
    void setPosition(qint64 ms);
    qint64 duration() const { return m_duration; }
    int loops() const { return m_loops; }
    void setLoops(int loops);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    PreviewVideoOutput *videoOutput() const { return m_output; }
    void setVideoOutput(PreviewVideoOutput *output);
    QString errorString() const { return m_error; }

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();

    // The device every player (existing and future) plays on; empty follows the system default.
    // AppController routes the user's choice here.
    static void setAudioDeviceId(const QByteArray &id);

signals:
    void sourceChanged();
    void playbackStateChanged();
    void positionChanged();
    void durationChanged();
    void loopsChanged();
    void mutedChanged();
    void videoOutputChanged();
    void errorChanged();

private:
    void setState(PlaybackState state);
    void setError(const QString &message);
    void startFetch(const QUrl &url);
    void startAudio();
    void stopAudio();
    void ensureAudio();
    void onOpened(quint64 token, qint64 durationUs);
    void onFrameReady(quint64 token);
    void onEnded(quint64 token);
    void onSinkRebuilt();
    void onPositionTick();

    std::unique_ptr<PreviewMediaEngine> m_engine;
    std::unique_ptr<AudioOutputChannel> m_audio;
    QPointer<PreviewVideoOutput> m_output;
    QTimer m_positionTimer;
    QUrl m_source;
    QString m_error;
    PlaybackState m_state = StoppedState;
    // Where playback resumes; while playing the engine's clock is the position.
    qint64 m_position = 0;
    qint64 m_duration = 0;
    qint64 m_lastTickMs = -1;
    int m_loops = Once;
    bool m_muted = false;
    bool m_audioStarted = false;
    bool m_startingAudio = false;
    bool m_fetcherConnected = false;
    // Playback reached the end, so the next play() starts over.
    bool m_ended = false;
    // Ties engine and fetcher answers to the source they were asked for.
    quint64 m_sourceToken = 0;
    quint64 m_fetchToken = 0;
};
