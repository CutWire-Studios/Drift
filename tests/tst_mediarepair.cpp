#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/ParameterSets.h"
#include "engine/repair/QuickHealth.h"
#include "engine/repair/RepairExport.h"
#include "engine/repair/RepairFile.h"
#include "engine/repair/RepairScan.h"

using namespace drift::repair;

// Fixtures are encoded at test time with the ffmpeg CLI (like tst_mediaprobe) and then damaged
// the way real recordings break: a recording cut off before the camera wrote its index (moov),
// a fragmented recording cut off mid-fragment, and flipped bits inside one frame.
class TestMediaRepair : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void healthyFilesAreHealthy();
    void quickCheckSpotsTheMissingIndex();
    void bitFlipIsConcealed();
    void cutOffFragmentIsDamaged();
    void lostIndexIsCarvedWithGuessedSettings();
    void lostIndexIsCarvedWithReference();
    void noSeiNeedsReference();
    void hevcIsCarvedWithReference();
    void rebuildKeepsReferenceRotation();
    void exportsCarvedKeyframes();
    void trimsToCleanRange();
    void hostileSampleTableIsBoundedByFileSize();

private:
    QString path(const char *name) const { return m_dir.filePath(QString::fromLatin1(name)); }
    bool encode(const QStringList &args);
    std::shared_ptr<const FileReport> scan(const char *name, const char *reference = nullptr);
    // Reports of the undamaged fixtures, scanned once per process. The key carries size and mtime,
    // so a changed fixture is rescanned. Damaged copies and repair output always go through scan().
    std::shared_ptr<const FileReport> scanOriginal(const char *name);
    // Whether a carve of the first bytes of `healthy` got back every frame wholly inside them. The
    // last one may count as partial: when audio follows it and is cut off, nothing after the frame
    // confirms its length.
    static bool recoveredAll(const FileReport &carved, const FileReport &healthy);

    QTemporaryDir m_dir;
    QString m_ffmpeg;
    QHash<QString, std::shared_ptr<const FileReport>> m_originals;
};

namespace {

bool truncateCopy(const QString &from, const QString &to, double fraction)
{
    QFile in(from);
    QFile out(to);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly))
        return false;
    return out.write(in.read(qint64(double(in.size()) * fraction))) > 0;
}

bool isVideo(SpanKind k)
{
    return k == SpanKind::VideoKey || k == SpanKind::VideoP || k == SpanKind::VideoB;
}

// Every layout the scanner hands to the UI must tile the file exactly.
void verifyTiling(const std::vector<Span> &spans, int64_t fileSize)
{
    if (spans.empty())
        return;
    int64_t at = 0;
    for (const Span &s : spans) {
        QCOMPARE(s.offset, at);
        QVERIFY(s.size > 0);
        at = s.end();
    }
    QCOMPARE(at, fileSize);
}

} // namespace

bool TestMediaRepair::encode(const QStringList &args)
{
    QProcess p;
    p.start(m_ffmpeg, QStringList{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-y")} + args);
    return p.waitForFinished(120000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

std::shared_ptr<const FileReport> TestMediaRepair::scan(const char *name, const char *reference)
{
    ScanOptions options;
    if (reference)
        options.referencePath = path(reference);
    auto report = scanFile(path(name), options);
    verifyTiling(report->indexSpans, report->fileSize);
    verifyTiling(report->recoveredSpans, report->fileSize);
    return report;
}

std::shared_ptr<const FileReport> TestMediaRepair::scanOriginal(const char *name)
{
    const QFileInfo info(path(name));
    const QString key = QStringLiteral("%1|%2|%3").arg(QString::fromLatin1(name)).arg(info.size()).arg(
        info.lastModified().toMSecsSinceEpoch());
    auto &slot = m_originals[key];
    if (!slot)
        slot = scan(name);
    return slot;
}

bool TestMediaRepair::recoveredAll(const FileReport &carved, const FileReport &healthy)
{
    const int within = int(std::count_if(healthy.indexSpans.begin(), healthy.indexSpans.end(), [&](const Span &s) {
        return isVideo(s.kind) && s.end() <= carved.fileSize;
    }));
    if (carved.carvedComplete == within || carved.carvedComplete == within - 1)
        return true;
    qWarning("recovered %d complete frames, the file holds %d", carved.carvedComplete, within);
    return false;
}

void TestMediaRepair::initTestCase()
{
    m_ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (m_ffmpeg.isEmpty())
        QSKIP("ffmpeg not available to generate the test clips");
    QVERIFY(m_dir.isValid());

    // A camera-like recording: H.264 with AAC interleaved, the index written at the end.
    auto camera = [&](const QString &size, int rate, double seconds, const QStringList &extra, const char *out) {
        return encode(QStringList{QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                  QStringLiteral("testsrc2=size=%1:rate=%2").arg(size).arg(rate),
                                  QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                  QStringLiteral("sine=frequency=440:sample_rate=48000"),
                                  QStringLiteral("-t"), QString::number(seconds), QStringLiteral("-pix_fmt"),
                                  QStringLiteral("yuv420p"), QStringLiteral("-c:a"), QStringLiteral("aac")}
                      + extra + QStringList{path(out)});
    };
    const QStringList x264{QStringLiteral("-c:v"), QStringLiteral("libx264"),
                           QStringLiteral("-preset"), QStringLiteral("ultrafast")};
    QVERIFY(camera(QStringLiteral("640x360"), 25, 8, x264, "healthy.mp4"));
    QVERIFY(camera(QStringLiteral("640x360"), 25, 8,
                   x264 + QStringList{QStringLiteral("-movflags"), QStringLiteral("frag_keyframe+empty_moov")},
                   "frag.mp4"));
    // Without x264's user-data SEI nothing in the stream says how it was encoded, so only a
    // reference clip can supply the settings.
    const QStringList noSei = x264 + QStringList{QStringLiteral("-bsf:v"), QStringLiteral("filter_units=remove_types=6")};
    QVERIFY(camera(QStringLiteral("640x360"), 30, 6, noSei, "nosei.mp4"));
    QVERIFY(camera(QStringLiteral("640x360"), 30, 2, noSei, "nosei_ref.mp4"));

    QVERIFY(truncateCopy(path("healthy.mp4"), path("trunc.mp4"), 0.6));
    QVERIFY(truncateCopy(path("frag.mp4"), path("fragtrunc.mp4"), 0.6));
    QVERIFY(truncateCopy(path("nosei.mp4"), path("nosei_trunc.mp4"), 0.7));
    // A portrait reference: the same stream tagged with a display rotation, as phones store it.
    QVERIFY(encode(QStringList{QStringLiteral("-display_rotation"), QStringLiteral("90"), QStringLiteral("-i"),
                               path("healthy.mp4"), QStringLiteral("-t"), QStringLiteral("2"),
                               QStringLiteral("-c"), QStringLiteral("copy"), path("portrait_ref.mp4")}));

    // Flip bytes in the middle of one predicted frame.
    QVERIFY(QFile::copy(path("healthy.mp4"), path("flipped.mp4")));
    const auto healthy = scanOriginal("healthy.mp4");
    const auto victim = std::find_if(healthy->indexSpans.begin(), healthy->indexSpans.end(), [](const Span &s) {
        return s.kind == SpanKind::VideoP && s.frame >= 100 && s.size > 256;
    });
    QVERIFY(victim != healthy->indexSpans.end());
    QFile flipped(path("flipped.mp4"));
    QVERIFY(flipped.open(QIODevice::ReadWrite));
    QVERIFY(flipped.seek(victim->offset + victim->size / 2));
    QByteArray bytes = flipped.peek(32);
    for (char &c : bytes)
        c = char(~c);
    QCOMPARE(flipped.write(bytes), qint64(bytes.size()));
}

void TestMediaRepair::healthyFilesAreHealthy()
{
    for (const char *name : {"healthy.mp4", "frag.mp4"}) {
        const auto r = scan(name);
        QCOMPARE(r->verdict, Verdict::Healthy);
        QVERIFY(r->opens);
        QVERIFY(!r->carved);
        QCOMPARE(r->videoFrames, 200);
        QCOMPARE(r->decodedOk, 200);
        QCOMPARE(r->truncatedAt, int64_t(-1));
    }
    QCOMPARE(scan("frag.mp4")->container, QStringLiteral("fmp4"));

    // Scanning the same file again gives the same report.
    const auto first = scan("healthy.mp4");
    const auto second = scan("healthy.mp4");
    QCOMPARE(second->verdict, first->verdict);
    QCOMPARE(second->videoFrames, first->videoFrames);
    QCOMPARE(second->decodedOk, first->decodedOk);
    QCOMPARE(second->fileSize, first->fileSize);
    QCOMPARE(second->indexSpans.size(), first->indexSpans.size());
}

void TestMediaRepair::quickCheckSpotsTheMissingIndex()
{
    QCOMPARE(quickHealthCheck(path("healthy.mp4")).state, QuickHealth::State::Ok);
    QCOMPARE(quickHealthCheck(path("frag.mp4")).state, QuickHealth::State::Ok);
    const QuickHealth cut = quickHealthCheck(path("trunc.mp4"));
    QCOMPARE(cut.state, QuickHealth::State::Damaged);
    QVERIFY(cut.isoBmff);
    QVERIFY(!cut.hasIndex);
    QVERIFY(!cut.reason.isEmpty());
}

void TestMediaRepair::bitFlipIsConcealed()
{
    const auto r = scan("flipped.mp4");
    QCOMPARE(r->verdict, Verdict::Damaged);
    QVERIFY(r->opens);
    QCOMPARE(r->videoFrames, 200);
    QVERIFY(r->concealed + r->errors >= 1);
    QVERIFY(r->decodedOk >= 190);
}

void TestMediaRepair::cutOffFragmentIsDamaged()
{
    const auto r = scan("fragtrunc.mp4");
    QCOMPARE(r->verdict, Verdict::Damaged);
    QVERIFY(r->opens);
    QVERIFY(!r->carved);
    QVERIFY(r->truncatedAt >= 0);
    QVERIFY(r->videoFrames > 0 && r->videoFrames < 200);
}

void TestMediaRepair::lostIndexIsCarvedWithGuessedSettings()
{
    const auto healthy = scanOriginal("healthy.mp4");
    const auto r = scan("trunc.mp4");
    QCOMPARE(r->verdict, Verdict::Damaged);
    QVERIFY(!r->opens);
    QVERIFY(r->carved);
    QCOMPARE(r->codec, Codec::H264);
    QCOMPARE(r->nalLengthSize, 4);
    QCOMPARE(r->paramSource, QStringLiteral("guess"));
    QCOMPARE(r->width, 640);
    QCOMPARE(r->height, 360);
    // Every frame that is wholly in the file comes back; the last one may be cut short.
    QVERIFY(recoveredAll(*r, *healthy));
    QVERIFY(r->carvedPartial <= 1);
    QVERIFY(r->decodedOk >= r->carvedComplete);

    // The guessed settings decode the same pictures as the real ones.
    const auto withRef = scan("trunc.mp4", "healthy.mp4");
    for (int frame : {0, 10, 30, 60, 100}) {
        const auto guessed = decodeFrame(*r, frame, 0);
        const auto real = decodeFrame(*withRef, frame, 0);
        QVERIFY2(guessed && real, qPrintable(QStringLiteral("frame %1").arg(frame)));
        QVERIFY2(*guessed == *real, qPrintable(QStringLiteral("frame %1 differs").arg(frame)));
    }
}

void TestMediaRepair::lostIndexIsCarvedWithReference()
{
    const auto healthy = scanOriginal("healthy.mp4");
    const auto r = scan("trunc.mp4", "healthy.mp4");
    QCOMPARE(r->verdict, Verdict::Damaged);
    QVERIFY(r->carved);
    QCOMPARE(r->paramSource, QStringLiteral("reference"));
    QCOMPARE(r->fps, 25.0);
    QVERIFY(recoveredAll(*r, *healthy));
    QVERIFY(r->decodedOk >= r->carvedComplete); // the cut-off last frame may decode too
    QVERIFY(r->carvedKeys >= 1);
    QVERIFY(!r->needsReference);
}

void TestMediaRepair::noSeiNeedsReference()
{
    const auto alone = scan("nosei_trunc.mp4");
    QVERIFY(alone->carved);
    QCOMPARE(alone->codec, Codec::H264);
    QCOMPARE(alone->nalLengthSize, 4);
    QVERIFY(alone->needsReference);
    QVERIFY(alone->paramSource.isEmpty());
    // Recoverable once a reference is picked, so not written off.
    QCOMPARE(alone->verdict, Verdict::Damaged);

    const auto healthy = scanOriginal("nosei.mp4");
    const auto r = scan("nosei_trunc.mp4", "nosei_ref.mp4");
    QCOMPARE(r->paramSource, QStringLiteral("reference"));
    QVERIFY(recoveredAll(*r, *healthy));
    QVERIFY(r->decodedOk >= r->carvedComplete);
    QCOMPARE(r->fps, 30.0);
}

void TestMediaRepair::hevcIsCarvedWithReference()
{
    auto hevc = [&](double seconds, const char *out) {
        return encode(QStringList{QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                                  QStringLiteral("testsrc2=size=640x360:rate=25"), QStringLiteral("-f"),
                                  QStringLiteral("lavfi"), QStringLiteral("-i"),
                                  QStringLiteral("sine=frequency=440:sample_rate=48000"), QStringLiteral("-t"),
                                  QString::number(seconds), QStringLiteral("-c:v"), QStringLiteral("libx265"),
                                  QStringLiteral("-preset"), QStringLiteral("ultrafast"),
                                  QStringLiteral("-x265-params"), QStringLiteral("log-level=error"),
                                  QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-c:a"),
                                  QStringLiteral("aac"), path(out)});
    };
    if (!hevc(8, "hevc.mp4") || !hevc(2, "hevc_ref.mp4"))
        QSKIP("ffmpeg has no libx265 to generate an H.265 clip");
    QVERIFY(truncateCopy(path("hevc.mp4"), path("hevc_trunc.mp4"), 0.6));

    const auto healthy = scan("hevc.mp4");
    // x265 keeps its parameter sets in hvcC only, so the clip alone can't be decoded.
    const auto alone = scan("hevc_trunc.mp4");
    QVERIFY(alone->carved);
    QCOMPARE(alone->codec, Codec::Hevc);
    QVERIFY(alone->needsReference);

    const auto r = scan("hevc_trunc.mp4", "hevc_ref.mp4");
    QCOMPARE(r->codec, Codec::Hevc);
    QCOMPARE(r->paramSource, QStringLiteral("reference"));
    QVERIFY(recoveredAll(*r, *healthy));
    QVERIFY(r->decodedOk >= r->carvedComplete); // the cut-off last frame may decode too

    const QString out = path("hevc_rebuilt.mp4");
    const auto rebuilt = rebuildClip(*r, out, 0);
    QVERIFY2(rebuilt, rebuilt ? "" : qPrintable(rebuilt.error()));
    const auto check = scanFile(out, {});
    QCOMPARE(check->verdict, Verdict::Healthy);
    QCOMPARE(check->videoFrames, r->carvedComplete);
}

void TestMediaRepair::rebuildKeepsReferenceRotation()
{
    const ReferenceClip ref = readReferenceClip(path("portrait_ref.mp4"));
    QVERIFY(ref.error.isEmpty());
    QVERIFY(ref.rotation == 90 || ref.rotation == 270);

    const auto r = scan("trunc.mp4", "portrait_ref.mp4");
    QCOMPARE(r->rotation, ref.rotation);
    const auto preview = decodeFrame(*r, 10, 0);
    QVERIFY(preview);
    QCOMPARE(preview->size(), QSize(360, 640));

    const QString out = path("rebuilt.mp4");
    const auto rebuilt = rebuildClip(*r, out, 0);
    QVERIFY2(rebuilt, rebuilt ? "" : qPrintable(rebuilt.error()));
    const auto check = scanFile(out, {});
    QCOMPARE(check->verdict, Verdict::Healthy);
    QCOMPARE(check->rotation, ref.rotation);
    QCOMPARE(check->fps, 25.0);
    // Pictures before the first keyframe and a cut-off last one are left out.
    QCOMPARE(check->videoFrames, r->carvedComplete);
}

void TestMediaRepair::exportsCarvedKeyframes()
{
    const auto r = scan("trunc.mp4", "healthy.mp4");
    FrameExportRequest request;
    request.directory = path("frames");
    request.baseName = QStringLiteral("f");
    request.keysOnly = true;
    QVERIFY(QDir().mkpath(request.directory));
    const auto written = exportFrames(*r, request);
    QVERIFY2(written, written ? "" : qPrintable(written.error()));
    QCOMPARE(written->size(), r->carvedKeys);
    for (const QString &file : *written) {
        const QImage image(file);
        QCOMPARE(image.size(), QSize(640, 360));
    }
}

void TestMediaRepair::trimsToCleanRange()
{
    const auto r = scan("flipped.mp4");
    const CleanRange range = longestCleanRange(*r);
    QVERIFY(!range.isEmpty());
    QVERIFY(range.outUs - range.inUs < r->durationUs);

    const QString out = path("trimmed.mp4");
    const auto trimmed = trimToCleanRange(*r, out, range);
    QVERIFY2(trimmed, trimmed ? "" : qPrintable(trimmed.error()));
    const auto check = scanFile(out, {});
    QVERIFY(check->opens);
    QVERIFY(check->videoFrames > 0);
    QCOMPARE(check->concealed + check->errors, 0);
}

// 1000 chunks that all point at offset 0 claim a million one-byte samples in a file of a few KB,
// and a fragment with a negative base offset claims a million more without spending a byte on them.
void TestMediaRepair::hostileSampleTableIsBoundedByFileSize()
{
    const auto be32 = [](uint32_t v) {
        const char b[4] = {char(v >> 24), char(v >> 16), char(v >> 8), char(v)};
        return QByteArray(b, 4);
    };
    const auto box = [&](const char *type, const QByteArray &payload) {
        return be32(uint32_t(8 + payload.size())) + type + payload;
    };
    constexpr int kChunks = 1000;
    constexpr int kSamples = kChunks * 1000;
    const QByteArray stbl = box("stsz", be32(0) + be32(1) + be32(kSamples))
                            + box("stsc", be32(0) + be32(1) + be32(1) + be32(1000) + be32(1))
                            + box("stco", be32(0) + be32(kChunks) + QByteArray(4 * kChunks, '\0'));
    const QByteArray mdia = box("mdhd", be32(0) + be32(0) + be32(0) + be32(1000) + be32(0) + be32(0))
                            + box("hdlr", be32(0) + be32(0) + "vide")
                            + box("minf", box("stbl", stbl));

    const QByteArray tfhd = be32(0x11) + be32(0) + be32(0xfff80000) + be32(0) + be32(1);
    const QByteArray moof = box("traf", box("tfhd", tfhd) + box("trun", be32(0) + be32(kSamples)));

    QFile out(path("hostile.mp4"));
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(box("ftyp", QByteArray("isom") + be32(0)) + box("moov", box("trak", box("mdia", mdia)))
              + box("moof", moof));
    out.close();

    RepairFile file(out.fileName());
    QVERIFY(file.isOpen());
    const IndexWalk walk = walkIsoBmff(file);
    QCOMPARE(walk.tracks.size(), size_t(1));
    QCOMPARE(walk.tracks[0].samples, 2 * kSamples);
    QVERIFY(walk.missingSamples >= 2 * kSamples - file.size());
    verifyTiling(walk.spans, file.size());
}

QTEST_GUILESS_MAIN(TestMediaRepair)
#include "tst_mediarepair.moc"
