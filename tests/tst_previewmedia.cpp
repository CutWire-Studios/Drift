#include <QtTest>

#include "engine/capture/CaptureWriter.h"
#include "playback/preview/PreviewMediaEngine.h"
#include "playback/preview/PreviewMediaFetcher.h"
#include "ui/preview/PreviewMediaPlayer.h"
#include "ui/preview/PreviewVideoOutput.h"

#include <QDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <memory>
#include <vector>

using namespace drift;

namespace {

constexpr int kFps = 25;
constexpr int kFrames = 25; // one second
constexpr QSize kSize(320, 240);

// The hue is the frame number, so a decoded picture says which frame it is.
int hueOfFrame(int index)
{
    return index * 14;
}

QImage frameAt(int index)
{
    QImage image(kSize, QImage::Format_ARGB32);
    image.fill(QColor::fromHsv(hueOfFrame(index), 200, 200));
    return image;
}

int hueOf(const QImage &image)
{
    return image.pixelColor(image.width() / 2, image.height() / 2).hue();
}

// Silent on purpose: a machine with a sound card plays this when the test runs unmuted.
bool writeClip(const QString &path)
{
    CaptureWriter::Settings settings;
    settings.size = kSize;
    settings.fps = kFps;
    settings.audio = true;
    CaptureWriter writer;
    if (!writer.open(path, settings))
        return false;
    const std::vector<float> silence(size_t(48000 / kFps) * 2, 0.0f);
    for (int i = 0; i < kFrames; ++i) {
        if (!writer.writeVideoFrame(frameAt(i), TimeUs(i) * (kUsPerSecond / kFps)))
            return false;
        if (!writer.writeAudio(silence.data(), 48000 / kFps))
            return false;
    }
    return bool(writer.finish());
}

// One-shot HTTP server counting requests. `respond` false accepts and then says nothing.
class FileServer : public QObject
{
public:
    FileServer(const QString &path, bool respond) : m_path(path), m_respond(respond)
    {
        QVERIFY2(m_server.listen(QHostAddress::LocalHost), "listen");
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                m_sockets.push_back(socket);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    socket->readAll();
                    ++requests;
                    if (!m_respond)
                        return;
                    QFile file(m_path);
                    file.open(QIODevice::ReadOnly);
                    const QByteArray body = file.readAll();
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n");
                    socket->write(body);
                    socket->disconnectFromHost();
                });
            }
        });
    }
    QUrl url(const QString &name) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(m_server.serverPort()).arg(name));
    }
    int requests = 0;

private:
    QTcpServer m_server;
    QString m_path;
    bool m_respond;
    std::vector<QTcpSocket *> m_sockets;
};

} // namespace

class PreviewMediaTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void engineOpensAndShowsFirstFrame();
    void engineSeekShowsTheFrameAtTheTarget();
    void engineLoopsTheRequestedCount();
    void playerReportsDurationAndFrameSize();
    void playerPlaysToTheEndMuted();
    void playerPlaysToTheEndWithAudioRequested();
    void playerSeekWhilePausedShowsThatFrame();
    void playerStopResetsPosition();
    void playerSourceChangeStopsPlayback();
    void playerMissingFileReportsError();
    void playerFetchesRemoteSourceAndPlaysOnceReady();
    void playerRemoteFailureReportsError();
    void playerDestroyedMidDownloadIsPrompt();

private:
    QTemporaryDir m_dir;
    QString m_clip;
};

void PreviewMediaTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_previewmedia"));
    QVERIFY(m_dir.isValid());
    m_clip = m_dir.filePath(QStringLiteral("clip.mp4"));
    QVERIFY(writeClip(m_clip));
}

void PreviewMediaTest::engineOpensAndShowsFirstFrame()
{
    PreviewMediaEngine engine;
    QSignalSpy opened(&engine, &PreviewMediaEngine::opened);
    QSignalSpy frames(&engine, &PreviewMediaEngine::frameReady);
    engine.open(m_clip, 7);
    QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
    QCOMPARE(opened.first().at(0).toULongLong(), 7ull);
    QVERIFY(qAbs(opened.first().at(1).toLongLong() - kUsPerSecond) < 150'000);
    QVERIFY(opened.first().at(2).toBool());
    QVERIFY(opened.first().at(3).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 10000);
    const PreviewMediaFramePtr frame = engine.takeFrame();
    QVERIFY(frame);
    QCOMPARE(frame->image.size(), kSize);
    QVERIFY(qAbs(hueOf(frame->image) - hueOfFrame(0)) < 10);
}

void PreviewMediaTest::engineSeekShowsTheFrameAtTheTarget()
{
    PreviewMediaEngine engine;
    QSignalSpy frames(&engine, &PreviewMediaEngine::frameReady);
    engine.open(m_clip, 1);
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 10000);
    engine.takeFrame();

    // 0.52 s is frame 13 exactly; 0.53 s is still frame 13.
    for (const TimeUs target : {TimeUs(530'000), TimeUs(200'000)}) {
        frames.clear();
        engine.seek(target);
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 10000);
        const PreviewMediaFramePtr frame = engine.takeFrame();
        QVERIFY(frame);
        const int expected = int(target * kFps / kUsPerSecond);
        QVERIFY2(qAbs(hueOf(frame->image) - hueOfFrame(expected)) < 10,
                 qPrintable(QStringLiteral("hue %1, wanted frame %2").arg(hueOf(frame->image)).arg(expected)));
        QCOMPARE(engine.positionUs(), target);
    }
}

void PreviewMediaTest::engineLoopsTheRequestedCount()
{
    PreviewMediaEngine engine;
    QSignalSpy primed(&engine, &PreviewMediaEngine::primed);
    QSignalSpy ended(&engine, &PreviewMediaEngine::ended);
    engine.setUseAudio(false);
    engine.setLoops(2);
    engine.open(m_clip, 1);
    engine.setPlaying(true);
    // A start per pass, and then the end once.
    QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 15000);
    QCOMPARE(primed.count(), 2);

    // Infinite keeps starting over until told to stop.
    primed.clear();
    engine.setLoops(-1);
    engine.seek(0);
    engine.setPlaying(true);
    QTRY_VERIFY_WITH_TIMEOUT(primed.count() >= 3, 15000);
    engine.setPlaying(false);
    QCOMPARE(ended.count(), 1);
}

void PreviewMediaTest::playerReportsDurationAndFrameSize()
{
    PreviewVideoOutput out;
    PreviewMediaPlayer player;
    QSignalSpy duration(&player, &PreviewMediaPlayer::durationChanged);
    player.setVideoOutput(&out);
    player.setSource(QUrl::fromLocalFile(m_clip));
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
    QTRY_VERIFY_WITH_TIMEOUT(duration.count() >= 1, 10000);
    QVERIFY(qAbs(player.duration() - 1000) < 150);
    QTRY_COMPARE_WITH_TIMEOUT(out.frameSize(), kSize, 10000);
    QVERIFY(player.errorString().isEmpty());
    QCOMPARE(player.position(), 0);
}

void PreviewMediaTest::playerPlaysToTheEndMuted()
{
    PreviewMediaPlayer player;
    player.setMuted(true);
    QSignalSpy states(&player, &PreviewMediaPlayer::playbackStateChanged);
    QSignalSpy positions(&player, &PreviewMediaPlayer::positionChanged);
    player.setSource(QUrl::fromLocalFile(m_clip));
    player.play();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::PlayingState);
    QTRY_COMPARE_WITH_TIMEOUT(player.playbackState(), PreviewMediaPlayer::StoppedState, 10000);
    QCOMPARE(player.position(), player.duration());
    QVERIFY(positions.count() >= 3);
    QVERIFY(player.errorString().isEmpty());

    // Once more from the end: starts over rather than sitting on the tail.
    player.play();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::PlayingState);
    QTRY_COMPARE_WITH_TIMEOUT(player.playbackState(), PreviewMediaPlayer::StoppedState, 10000);
}

// A machine without an audio device (CI) has to fall back to the wall clock and still finish.
void PreviewMediaTest::playerPlaysToTheEndWithAudioRequested()
{
    PreviewMediaPlayer player;
    player.setSource(QUrl::fromLocalFile(m_clip));
    player.play();
    QTRY_COMPARE_WITH_TIMEOUT(player.playbackState(), PreviewMediaPlayer::StoppedState, 15000);
    QVERIFY(player.errorString().isEmpty());
    QVERIFY(player.position() > 800);
}

void PreviewMediaTest::playerSeekWhilePausedShowsThatFrame()
{
    PreviewVideoOutput out;
    PreviewMediaPlayer player;
    player.setVideoOutput(&out);
    player.setSource(QUrl::fromLocalFile(m_clip));
    player.pause();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::PausedState);
    QTRY_COMPARE_WITH_TIMEOUT(out.frameSize(), kSize, 10000);

    player.setPosition(600);
    QCOMPARE(player.position(), 600);
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::PausedState);

    // Playing from there starts near 600 ms rather than at the top.
    player.setMuted(true);
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > 600, 10000);
    QVERIFY(player.position() < 1000);
    player.pause();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::PausedState);
}

void PreviewMediaTest::playerStopResetsPosition()
{
    PreviewMediaPlayer player;
    player.setMuted(true);
    player.setSource(QUrl::fromLocalFile(m_clip));
    QTRY_VERIFY_WITH_TIMEOUT(player.duration() > 0, 10000);
    player.setPosition(400);
    player.stop();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
    QCOMPARE(player.position(), 0);
    // The A/B switch in the denoise view: stop, put the position back, play on.
    player.setPosition(400);
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > 400, 10000);
    player.stop();
}

void PreviewMediaTest::playerSourceChangeStopsPlayback()
{
    PreviewMediaPlayer player;
    player.setMuted(true);
    player.setLoops(PreviewMediaPlayer::Infinite);
    player.setSource(QUrl::fromLocalFile(m_clip));
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > 100, 10000);
    player.setSource(QUrl());
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
    QCOMPARE(player.duration(), 0);
    QCOMPARE(player.position(), 0);
}

void PreviewMediaTest::playerMissingFileReportsError()
{
    PreviewMediaPlayer player;
    QSignalSpy errors(&player, &PreviewMediaPlayer::errorChanged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("PreviewMediaPlayer: .*")));
    player.setSource(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("missing.mp4"))));
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(!player.errorString().isEmpty(), 10000);
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
    player.play();
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
    QVERIFY(errors.count() >= 1);
}

void PreviewMediaTest::playerFetchesRemoteSourceAndPlaysOnceReady()
{
    FileServer server(m_clip, true);
    const QUrl url = server.url(QStringLiteral("remote-ok.mp4"));
    QFile::remove(PreviewMediaFetcher::cachePathFor(url));

    {
        PreviewMediaPlayer player;
        player.setMuted(true);
        player.setSource(url);
        // Asked for before the download finished.
        player.play();
        QCOMPARE(player.playbackState(), PreviewMediaPlayer::PlayingState);
        QTRY_VERIFY_WITH_TIMEOUT(player.duration() > 0, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(player.playbackState(), PreviewMediaPlayer::StoppedState, 15000);
        QCOMPARE(server.requests, 1);
        QVERIFY(player.errorString().isEmpty());
        QVERIFY(QFileInfo(PreviewMediaFetcher::cachePathFor(url)).size() > 0);
    }

    // The same URL again comes from the cache.
    PreviewMediaPlayer again;
    again.setSource(url);
    QTRY_VERIFY_WITH_TIMEOUT(again.duration() > 0, 15000);
    QCOMPARE(server.requests, 1);
    QFile::remove(PreviewMediaFetcher::cachePathFor(url));
}

void PreviewMediaTest::playerRemoteFailureReportsError()
{
    QUrl url;
    {
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost));
        url = QUrl(QStringLiteral("http://127.0.0.1:%1/nothing.mp4").arg(closed.serverPort()));
    }
    PreviewMediaPlayer player;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("PreviewMediaPlayer: .*")));
    player.setSource(url);
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(!player.errorString().isEmpty(), 15000);
    QCOMPARE(player.playbackState(), PreviewMediaPlayer::StoppedState);
}

void PreviewMediaTest::playerDestroyedMidDownloadIsPrompt()
{
    FileServer server(m_clip, false);
    auto player = std::make_unique<PreviewMediaPlayer>();
    player->setSource(server.url(QStringLiteral("hang.mp4")));
    player->play();
    QTRY_COMPARE_WITH_TIMEOUT(server.requests, 1, 10000);

    QElapsedTimer timer;
    timer.start();
    player.reset();
    QVERIFY(timer.elapsed() < 1000);
    // The worker drops the job and its partial file.
    QTest::qWait(200);
    const QString cacheDir = QFileInfo(PreviewMediaFetcher::cachePathFor(server.url(QStringLiteral("hang.mp4")))).path();
    QVERIFY(QDir(cacheDir).entryList({QStringLiteral("*.part*")}, QDir::Files).isEmpty());
}

QTEST_MAIN(PreviewMediaTest)
#include "tst_previewmedia.moc"
