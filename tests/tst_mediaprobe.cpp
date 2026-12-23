#include <QtTest>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "core/project/media/ImageSequence.h"
#include "engine/decode/readers/ClipReader.h"
#include "engine/decode/probe/MediaProbe.h"

class TestMediaProbe : public QObject
{
    Q_OBJECT

private slots:
    void missingFileFails();
    void readsDisplayMatrixRotation();
    void multiTrackAudioProbing();
    void probesImageSequence();
    void readsImageSequenceTail();
    void readsNormalVideoTail();
    void identifiesEditFriendlyCodecs();
    void readsEmbeddedChapters();
};

void TestMediaProbe::missingFileFails()
{
    const MediaInfo info = MediaProbe::probe(QStringLiteral("/nonexistent/path/does-not-exist.mp4"));
    QVERIFY(!info.ok);
    QVERIFY(!info.errorString.isEmpty());
    QCOMPARE(info.streams.size(), 0);
}

void TestMediaProbe::readsDisplayMatrixRotation()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a rotated test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString flat = dir.filePath(QStringLiteral("flat.mp4"));
    QProcess make;
    make.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("color=c=red:s=64x32:r=25:d=1"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
                QStringLiteral("yuv420p"), flat});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    // -display_rotation is an input option, so tagging needs a second stream-copy pass.
    const QString rotated = dir.filePath(QStringLiteral("rotated.mp4"));
    QProcess tag;
    tag.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-display_rotation:v:0"),
               QStringLiteral("-90"), QStringLiteral("-i"), flat, QStringLiteral("-c"),
               QStringLiteral("copy"), rotated});
    QVERIFY(tag.waitForFinished(30000));
    QCOMPARE(tag.exitCode(), 0);

    const MediaInfo info = MediaProbe::probe(rotated);
    QVERIFY(info.ok);

    bool sawVideo = false;
    for (const StreamInfo &stream : info.streams) {
        if (stream.type != StreamInfo::Type::Video)
            continue;
        sawVideo = true;
        // The coded size stays as stored; only rotationDegrees describes the display turn.
        QCOMPARE(stream.width, 64);
        QCOMPARE(stream.height, 32);
        QCOMPARE(stream.rotationDegrees, 90);
    }
    QVERIFY(sawVideo);

    // An untagged source must stay at zero.
    const MediaInfo plain = MediaProbe::probe(flat);
    QVERIFY(plain.ok);
    for (const StreamInfo &stream : plain.streams) {
        if (stream.type == StreamInfo::Type::Video)
            QCOMPARE(stream.rotationDegrees, 0);
    }
}

void TestMediaProbe::multiTrackAudioProbing()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a multi-track test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString multiTrack = dir.filePath(QStringLiteral("multitrack.mkv"));
    QProcess make;
    make.start(ffmpeg,
               {QStringLiteral("-y"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("color=c=black:s=64x32:r=25:d=1"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=frequency=440:d=1"),
                QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=frequency=880:d=1"),
                QStringLiteral("-map"), QStringLiteral("0:v"),
                QStringLiteral("-map"), QStringLiteral("1:a"),
                QStringLiteral("-map"), QStringLiteral("2:a"),
                QStringLiteral("-metadata:s:a:0"), QStringLiteral("title=Game Audio"),
                QStringLiteral("-metadata:s:a:1"), QStringLiteral("title=Microphone"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"),
                QStringLiteral("-c:a"), QStringLiteral("aac"),
                multiTrack});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    const MediaInfo info = MediaProbe::probe(multiTrack);
    QVERIFY(info.ok);

    const QList<StreamInfo> audio = MediaProbe::audioStreams(multiTrack);
    QCOMPARE(audio.size(), 2);
    QCOMPARE(audio[0].audioStreamOrdinal, 0);
    QCOMPARE(audio[0].title, QStringLiteral("Game Audio"));
    QCOMPARE(audio[1].audioStreamOrdinal, 1);
    QCOMPARE(audio[1].title, QStringLiteral("Microphone"));
}

void TestMediaProbe::probesImageSequence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QColor colors[] = {Qt::red, Qt::green, Qt::blue, Qt::yellow, Qt::white};
    for (int i = 0; i < 5; ++i) {
        QImage img(64, 48, QImage::Format_RGB32);
        img.fill(colors[i]);
        QVERIFY(img.save(dir.filePath(QStringLiteral("f_%1.png").arg(i + 1, 4, 10, QLatin1Char('0')))));
    }

    drift::ImageSequence seq;
    seq.pattern = dir.filePath(QStringLiteral("f_%04d.png"));
    seq.start = 1;
    drift::setImageSequenceFps(seq, 10.0);
    const QString path = drift::imageSequencePath(seq);

    const MediaInfo info = MediaProbe::probe(path);
    QVERIFY2(info.ok, qPrintable(info.errorString));
    int videoStreams = 0;
    for (const StreamInfo &s : info.streams) {
        if (s.type != StreamInfo::Type::Video)
            continue;
        ++videoStreams;
        QCOMPARE(s.width, 64);
        QCOMPARE(s.height, 48);
        QVERIFY(qAbs(s.fps - 10.0) < 0.01);
    }
    QCOMPARE(videoStreams, 1);
    QVERIFY(qAbs(info.durationUs - 500000) < 20000);

    ClipReader reader;
    QVERIFY(reader.open(path));
    QImage frame;
    QVERIFY(reader.readVideoFrameAt(200000, frame, 64, 48));
    QVERIFY(!frame.isNull());
    const QColor c = frame.pixelColor(32, 24);
    QVERIFY2(c.blue() > 200 && c.red() < 50 && c.green() < 50, qPrintable(c.name()));
}

void TestMediaProbe::readsImageSequenceTail()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QColor colors[] = {Qt::red, Qt::green, Qt::blue, Qt::yellow};
    for (int i = 0; i < 4; ++i) {
        QImage img(64, 48, QImage::Format_RGB32);
        img.fill(colors[i]);
        QVERIFY(img.save(dir.filePath(QStringLiteral("wasu_%1.png").arg(i + 1))));
    }

    drift::ImageSequence seq;
    seq.pattern = dir.filePath(QStringLiteral("wasu_%d.png"));
    seq.start = 1;
    drift::setImageSequenceFps(seq, 12.0);
    const QString path = drift::imageSequencePath(seq);

    const MediaInfo info = MediaProbe::probe(path);
    QVERIFY2(info.ok, qPrintable(info.errorString));
    QVERIFY2(qAbs(info.durationUs - 333333) <= 1,
             qPrintable(QStringLiteral("duration %1 us").arg(info.durationUs)));

    auto matches = [&](ClipReader &reader, drift::TimeUs us, const QColor &expected) {
        QImage frame;
        if (!reader.readVideoFrameAt(us, frame, 64, 48) || frame.isNull())
            return false;
        const QColor got = frame.pixelColor(32, 24);
        return qAbs(got.red() - expected.red()) <= 8 && qAbs(got.green() - expected.green()) <= 8
               && qAbs(got.blue() - expected.blue()) <= 8;
    };

    ClipReader fresh;
    QVERIFY(fresh.open(path));
    QVERIFY2(matches(fresh, 166'667, colors[2]), "fresh seek to frame 3");

    ClipReader reader;
    QVERIFY(reader.open(path));
    QVERIFY2(matches(reader, 0, colors[0]), "frame 1");
    QVERIFY2(matches(reader, 83'333, colors[1]), "frame 2");
    QVERIFY2(matches(reader, 166'667, colors[2]), "frame 3");
    QVERIFY2(matches(reader, 250'000, colors[3]), "frame 4");

    // All requests before the clip ends must still show the last frame.
    const drift::TimeUs tail[] = {260'000, 283'333, 291'667, 300'000, 316'667, 333'000};
    for (drift::TimeUs us : tail) {
        QVERIFY2(matches(reader, us, colors[3]),
                 qPrintable(QStringLiteral("tail at %1 us").arg(us)));
    }

    // Backward and forward seeks still work after EOF.
    QVERIFY2(matches(reader, 0, colors[0]), "backward to frame 1");
    QVERIFY2(matches(reader, 166'667, colors[2]), "backward to frame 3");
    QVERIFY2(matches(reader, 300'000, colors[3]), "forward again to frame 4");

    // Exercise a seek straight into the last frame's interval.
    ClipReader direct;
    QVERIFY(direct.open(path));
    QVERIFY2(matches(direct, 300'000, colors[3]), "direct seek into tail");
    QVERIFY2(matches(direct, 333'000, colors[3]), "direct seek near end");

    // Preview must also hold the last frame.
    PreviewVideoFrame preview;
    QVERIFY(reader.readPreviewVideoFrame(300'000, preview, 64, 48));
    QVERIFY(preview.isValid());
    QCOMPARE(preview.ptsUs, drift::TimeUs{250'000});
}

void TestMediaProbe::readsNormalVideoTail()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a normal video fixture");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("normal.mp4"));
    QProcess make;
    make.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("testsrc2=s=64x48:r=30:d=1"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
                QStringLiteral("yuv420p"), QStringLiteral("-bf"), QStringLiteral("2"),
                QStringLiteral("-g"), QStringLiteral("30"), path});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    const MediaInfo info = MediaProbe::probe(path);
    QVERIFY2(info.ok, qPrintable(info.errorString));
    QVERIFY(qAbs(info.durationUs - 1'000'000) < 50'000);

    ClipReader reader;
    QVERIFY(reader.open(path));

    auto readsFrame = [&](drift::TimeUs us) {
        QImage frame;
        return reader.readVideoFrameAt(us, frame, 64, 48) && !frame.isNull() && frame.width() == 64
               && frame.height() == 48;
    };
    for (drift::TimeUs us : {drift::TimeUs{0}, drift::TimeUs{333'333}, drift::TimeUs{666'667},
                             drift::TimeUs{966'667}, drift::TimeUs{990'000}}) {
        QVERIFY2(readsFrame(us), qPrintable(QStringLiteral("normal video at %1 us").arg(us)));
    }
    QVERIFY2(readsFrame(500'000), "normal video backward seek");
    QVERIFY(readsFrame(0));
    QVERIFY2(readsFrame(900'000), "normal video forward seek after backward");
}

void TestMediaProbe::identifiesEditFriendlyCodecs()
{
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("prores")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("ProRes")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("dnxhd")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("DNxHD")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("ffv1")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("rawvideo")));
    QVERIFY(MediaProbe::isEditFriendlyCodec(QStringLiteral("cfhd")));

    QVERIFY(!MediaProbe::isEditFriendlyCodec(QStringLiteral("h264")));
    QVERIFY(!MediaProbe::isEditFriendlyCodec(QStringLiteral("hevc")));
    QVERIFY(!MediaProbe::isEditFriendlyCodec(QStringLiteral("vp9")));
    QVERIFY(!MediaProbe::isEditFriendlyCodec(QStringLiteral("av1")));
    QVERIFY(!MediaProbe::isEditFriendlyCodec(QStringLiteral("")));
}

void TestMediaProbe::readsEmbeddedChapters()
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate a chaptered test clip");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString plain = dir.filePath(QStringLiteral("plain.mkv"));
    QProcess make;
    make.start(ffmpeg,
               {QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                QStringLiteral("-i"), QStringLiteral("color=c=black:s=64x32:r=25:d=3"),
                QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-pix_fmt"),
                QStringLiteral("yuv420p"), plain});
    QVERIFY(make.waitForFinished(30000));
    QCOMPARE(make.exitCode(), 0);

    const MediaInfo plainInfo = MediaProbe::probe(plain);
    QVERIFY(plainInfo.ok);
    QVERIFY(plainInfo.chapters.isEmpty());

    const QString metaPath = dir.filePath(QStringLiteral("chapters.txt"));
    QFile metaFile(metaPath);
    QVERIFY(metaFile.open(QIODevice::WriteOnly | QIODevice::Text));
    metaFile.write(";FFMETADATA1\n"
                   "[CHAPTER]\n"
                   "TIMEBASE=1/1000\n"
                   "START=0\n"
                   "END=1500\n"
                   "title=Intro\n"
                   "\n"
                   "[CHAPTER]\n"
                   "TIMEBASE=1/1000\n"
                   "START=1500\n"
                   "END=3000\n"
                   "title=Main Part\n");
    metaFile.close();

    const QString chaptered = dir.filePath(QStringLiteral("chapters.mkv"));
    QProcess mux;
    mux.start(ffmpeg,
              {QStringLiteral("-y"), QStringLiteral("-i"), plain, QStringLiteral("-i"), metaPath,
               QStringLiteral("-map_metadata"), QStringLiteral("1"),
               QStringLiteral("-map_chapters"), QStringLiteral("1"),
               QStringLiteral("-c"), QStringLiteral("copy"), chaptered});
    QVERIFY(mux.waitForFinished(30000));
    QCOMPARE(mux.exitCode(), 0);

    const MediaInfo info = MediaProbe::probe(chaptered);
    QVERIFY(info.ok);
    QCOMPARE(info.chapters.size(), 2);

    QCOMPARE(info.chapters[0].title, QStringLiteral("Intro"));
    QVERIFY(qAbs(info.chapters[0].startUs - 0) < 50000);
    QVERIFY(qAbs(info.chapters[0].endUs - 1500000) < 50000);

    QCOMPARE(info.chapters[1].title, QStringLiteral("Main Part"));
    QVERIFY(qAbs(info.chapters[1].startUs - 1500000) < 50000);
    QVERIFY(qAbs(info.chapters[1].endUs - 3000000) < 50000);
}

QTEST_MAIN(TestMediaProbe)
#include "tst_mediaprobe.moc"
