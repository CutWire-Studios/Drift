#include "app/farm/ChunkJoin.h"
#include "app/farm/FarmHttp.h"
#include "app/farm/RenderQueue.h"
#include "app/farm/RenderTask.h"
#include "app/farm/TemplateBatch.h"
#include "core/project/Project.h"
#include "core/project/folder/ProjectFolder.h"
#include "engine/project/ProjectBundle.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace drift::farm;

class TestFarm : public QObject
{
    Q_OBJECT

private slots:
    void queueHoldsPersistsAndReorders();
    void queueStartReleasesHeld();
    void httpRequiresToken();
    void joinedChunksKeepEveryFrame();
    void templateBatchQueuesOneUnchunkedJobPerRow();
    void chapterBatchQueuesOneJobPerBookmark();
    void queueReadsFilesWrittenByTheOldFormat();
};

namespace {

QString writeProject(const QTemporaryDir &dir, const QString &name)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    static_cast<void>(file.open(QIODevice::WriteOnly));
    file.write("{}");
    return path;
}

} // namespace

void TestFarm::queueHoldsPersistsAndReorders()
{
    QTemporaryDir dir;
    const QString project = writeProject(dir, QStringLiteral("p.json"));
    QString first;
    QString second;
    {
        RenderQueue queue(dir.filePath(QStringLiteral("q")));
        queue.setPaused(true);
        first = queue.addProjectFile(project, dir.filePath(QStringLiteral("a.mp4")), {}, JobTarget::Local, false);
        second = queue.addProjectFile(project, dir.filePath(QStringLiteral("b.mp4")), {}, JobTarget::Farm, false);
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        // Held unless the queue starts immediately.
        QCOMPARE(queue.find(first)->state, JobState::Held);
        QCOMPARE(queue.rowCount(), 2);

        queue.move(second, -1);
        QCOMPARE(queue.jobs().first()->id, second);
        queue.cancel(first);
        QCOMPARE(queue.find(first)->state, JobState::Cancelled);
        queue.retry(first);
        QCOMPARE(queue.find(first)->state, JobState::Held);
    }
    RenderQueue reloaded(dir.filePath(QStringLiteral("q")));
    QCOMPARE(reloaded.rowCount(), 2);
    QCOMPARE(reloaded.jobs().first()->id, second);
    QCOMPARE(reloaded.find(second)->target, JobTarget::Farm);
    reloaded.remove(second);
    QCOMPARE(reloaded.rowCount(), 1);
}

void TestFarm::queueStartReleasesHeld()
{
    QTemporaryDir dir;
    const QString project = writeProject(dir, QStringLiteral("p.json"));
    RenderQueue queue(dir.filePath(QStringLiteral("q")));
    queue.setPaused(true);
    const QString farmJob = queue.addProjectFile(project, dir.filePath(QStringLiteral("a.mp4")), {}, JobTarget::Farm, false);
    queue.start(farmJob);
    QCOMPARE(queue.find(farmJob)->state, JobState::Queued);
    queue.hold(farmJob);
    QCOMPARE(queue.find(farmJob)->state, JobState::Held);
    queue.startAll();
    QCOMPARE(queue.find(farmJob)->state, JobState::Queued);
}

void TestFarm::httpRequiresToken()
{
    FarmHttpServer server;
    server.setToken(QStringLiteral("secret"));
    server.setHandler([](const FarmHttpServer::Request &request, FarmHttpServer::Reply reply) {
        reply.json(200, QJsonObject{{QStringLiteral("path"), request.path}});
    });
    QVERIFY(server.listen(0));

    QNetworkAccessManager nam;
    const auto get = [&](const QByteArray &auth) {
        QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/ping").arg(server.port())));
        if (!auth.isEmpty())
            request.setRawHeader("Authorization", auth);
        QNetworkReply *reply = nam.get(request);
        QSignalSpy done(reply, &QNetworkReply::finished);
        done.wait(5000);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        return qMakePair(status, body);
    };
    QCOMPARE(get({}).first, 401);
    QCOMPARE(get("Bearer wrong").first, 401);
    const auto ok = get("Bearer secret");
    QCOMPARE(ok.first, 200);
    QVERIFY(ok.second.contains("/v1/ping"));
}

void TestFarm::joinedChunksKeepEveryFrame()
{
    if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty())
        QSKIP("ffmpeg is needed to make the test chunks");
    QTemporaryDir dir;
    QStringList chunks;
    const QList<qint64> frames{45, 30};
    for (int i = 0; i < 2; ++i) {
        const QString path = dir.filePath(QStringLiteral("c%1.mp4").arg(i));
        QProcess ffmpeg;
        ffmpeg.start(QStringLiteral("ffmpeg"),
                     {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-f"),
                      QStringLiteral("lavfi"), QStringLiteral("-i"),
                      QStringLiteral("testsrc2=size=160x90:rate=30"), QStringLiteral("-frames:v"),
                      QString::number(frames.at(i)), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                      QStringLiteral("-g"), QStringLiteral("30"), QStringLiteral("-bf"), QStringLiteral("2"),
                      QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), path});
        QVERIFY(ffmpeg.waitForFinished(30000));
        QCOMPARE(ffmpeg.exitCode(), 0);
        QCOMPARE(countVideoFrames(path), frames.at(i));
        chunks.append(path);
    }
    const QString audio = dir.filePath(QStringLiteral("a.m4a"));
    QProcess ffmpeg;
    ffmpeg.start(QStringLiteral("ffmpeg"),
                 {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-f"),
                  QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=frequency=440:duration=2.5"),
                  QStringLiteral("-c:a"), QStringLiteral("aac"), audio});
    QVERIFY(ffmpeg.waitForFinished(30000));

    const QString output = dir.filePath(QStringLiteral("joined.mp4"));
    const auto joined = joinChunks(chunks, frames, 30, 1, audio, output);
    QVERIFY2(joined.has_value(), joined ? "" : qPrintable(joined.error()));
    QCOMPARE(countVideoFrames(output), qint64(75));
}


void TestFarm::templateBatchQueuesOneUnchunkedJobPerRow()
{
    QTemporaryDir dir;
    const QString root = dir.filePath(QStringLiteral("tpl"));
    drift::Project project;
    project.setName(QStringLiteral("Template"));
    project.tracks().clear();
    drift::projdir::FileMap files = drift::projdir::splitProject(project.toJson(true), root);
    files.insert(QStringLiteral("scripts/main.lua"),
                 QByteArray("title { id = \"headline\", text = param \"headline\", duration = sec(param \"seconds\") }\n"));
    files.insert(QStringLiteral("template.json"), QByteArray(R"({
  "params": [
    {"name": "headline", "type": "text", "default": "Hello"},
    {"name": "seconds", "type": "number", "default": 2}
  ],
  "data": "data/rows.csv"
})"));
    files.insert(QStringLiteral("data/rows.csv"), QByteArray("headline,seconds\nFirst,3\nBroken,x\nThird,4\n"));
    QVERIFY(drift::projdir::writeProjectFolder(root, files).error.isEmpty());

    RenderQueue queue(dir.filePath(QStringLiteral("q")));
    TemplateBatch batch;
    batch.folder = root;
    batch.output = dir.filePath(QStringLiteral("out-{row}.mp4"));
    batch.all = true;
    batch.target = JobTarget::Farm;
    batch.hold = true;
    const TemplateBatchResult result = queueTemplateBatch(queue, batch);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QCOMPARE(result.jobs.size(), 2);
    QCOMPARE(result.failures.size(), 1);
    QVERIFY(result.failures.first().startsWith(QLatin1String("row 2")));
    QCOMPARE(result.jobs.at(0).row, 1);
    QCOMPARE(result.jobs.at(1).row, 3);
    QCOMPARE(result.jobs.at(1).output, dir.filePath(QStringLiteral("out-3.mp4")));

    const RenderJob *job = queue.find(result.jobs.at(1).id);
    QVERIFY(job);
    QCOMPARE(job->target, JobTarget::Farm);
    QCOMPARE(job->state, JobState::Held);
    QCOMPARE(job->source.value(QStringLiteral("row")).toObject().value(QStringLiteral("headline")).toString(),
             QStringLiteral("Third"));
    QCOMPARE(QFileInfo(job->source.value(QStringLiteral("template")).toString()), QFileInfo(root));
    QVERIFY(QFileInfo::exists(job->projectPath));
    // Stored in parts, so that part migrations reach a job that outlives an update.
    QVERIFY(drift::bundle::readManifest(job->projectPath).has_value());
    drift::Project snapshot;
    const auto loaded = loadProjectDocument(job->projectPath, &snapshot);
    QVERIFY2(loaded.has_value(), qPrintable(loaded.error_or(QString())));
    QVERIFY(snapshot.toCompactJson().contains("Third"));

    batch.all = false;
    batch.row = 9;
    QVERIFY(!queueTemplateBatch(queue, batch).error.isEmpty());
}

void TestFarm::chapterBatchQueuesOneJobPerBookmark()
{
    QTemporaryDir dir;
    const QString outDir = dir.filePath(QStringLiteral("chapters"));

    drift::Project project;
    drift::Clip clip;
    clip.id = QStringLiteral("c1");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(30.0);
    project.tracks()[0].clips.append(clip);

    RenderQueue queue(dir.filePath(QStringLiteral("q")));
    queue.setPaused(true);
    queue.setSnapshotProvider([&] { return project; });

    drift::ExportOptions settings;
    settings.videoCodecId = QStringLiteral("h264");
    settings.audioCodecId = QStringLiteral("aac");
    settings.embedChapters = true;

    // Empty bookmarks -> queued == 0 with an error.
    const ChapterBatchSummary emptyResult = queue.addChapterBatch(QUrl::fromLocalFile(outDir), settings,
                                                                  QStringLiteral("local"), true);
    QCOMPARE(emptyResult.queued, 0);
    QVERIFY(!emptyResult.error.isEmpty());
    QVERIFY(emptyResult.jobIds.isEmpty());
    QCOMPARE(queue.rowCount(), 0);

    // Two bookmarks (including one containing a dot) -> two queued jobs with expected ranges, settings, and filenames.
    project.bookmarks().append(drift::Bookmark{drift::secondsToUs(0.0), QStringLiteral("Intro"), QColor()});
    project.bookmarks().append(drift::Bookmark{drift::secondsToUs(10.0), QStringLiteral("1.2 Main"), QColor()});

    const ChapterBatchSummary result = queue.addChapterBatch(QUrl::fromLocalFile(outDir), settings,
                                                             QStringLiteral("local"), true);
    QCOMPARE(result.queued, 2);
    QVERIFY(result.error.isEmpty());
    const QStringList ids = result.jobIds;
    QCOMPARE(ids.size(), 2);
    QCOMPARE(queue.rowCount(), 2);

    const RenderJob *first = queue.find(ids.at(0));
    const RenderJob *second = queue.find(ids.at(1));
    QVERIFY(first && second);

    QVERIFY(drift::bundle::readManifest(first->projectPath).has_value());
    drift::Project queued;
    QVERIFY(loadProjectDocument(first->projectPath, &queued).has_value());
    QCOMPARE(queued.contentHash(), project.exportView({}).contentHash());

    QCOMPARE(first->output, QDir(outDir).filePath(QStringLiteral("01 - Intro.mp4")));
    QCOMPARE(first->settings.value(QStringLiteral("startUs")).toDouble(), static_cast<double>(drift::secondsToUs(0.0)));
    QCOMPARE(first->settings.value(QStringLiteral("endUs")).toDouble(), static_cast<double>(drift::secondsToUs(10.0)));
    QCOMPARE(first->settings.value(QStringLiteral("exportWorkAreaOnly")).toBool(), false);
    QCOMPARE(first->settings.value(QStringLiteral("embedChapters")).toBool(), false);
    QCOMPARE(first->source.value(QStringLiteral("kind")).toString(), QStringLiteral("chapter"));
    QCOMPARE(first->source.value(QStringLiteral("chapterIndex")).toInt(), 1);
    QCOMPARE(first->source.value(QStringLiteral("chapterTitle")).toString(), QStringLiteral("Intro"));

    QCOMPARE(second->output, QDir(outDir).filePath(QStringLiteral("02 - 1.2 Main.mp4")));
    QCOMPARE(second->settings.value(QStringLiteral("startUs")).toDouble(), static_cast<double>(drift::secondsToUs(10.0)));
    QCOMPARE(second->settings.value(QStringLiteral("endUs")).toDouble(), static_cast<double>(drift::secondsToUs(30.0)));
    QCOMPARE(second->settings.value(QStringLiteral("exportWorkAreaOnly")).toBool(), false);
    QCOMPARE(second->settings.value(QStringLiteral("embedChapters")).toBool(), false);
    QCOMPARE(second->source.value(QStringLiteral("kind")).toString(), QStringLiteral("chapter"));
    QCOMPARE(second->source.value(QStringLiteral("chapterIndex")).toInt(), 2);
    QCOMPARE(second->source.value(QStringLiteral("chapterTitle")).toString(), QStringLiteral("1.2 Main"));
}


void TestFarm::queueReadsFilesWrittenByTheOldFormat()
{
    QTemporaryDir dir;
    const QString project = writeProject(dir, QStringLiteral("p.json"));
    QDir().mkpath(dir.filePath(QStringLiteral("q")));
    QFile file(dir.filePath(QStringLiteral("q/queue.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QJsonObject job{{QStringLiteral("id"), QStringLiteral("j1")},
                    {QStringLiteral("name"), QStringLiteral("a")},
                    {QStringLiteral("projectPath"), project},
                    {QStringLiteral("settings"), QJsonObject{{QStringLiteral("crf"), 18}, {QStringLiteral("audioOnly"), false}}},
                    {QStringLiteral("output"), QStringLiteral("/tmp/a.mp4")},
                    {QStringLiteral("target"), QStringLiteral("farm")},
                    {QStringLiteral("state"), QStringLiteral("done")},
                    {QStringLiteral("progress"), 1.0},
                    {QStringLiteral("error"), QString()},
                    {QStringLiteral("log"), QJsonArray{QStringLiteral("12:00:00 Done")}},
                    {QStringLiteral("created"), QStringLiteral("2025-06-05T10:11:12")},
                    {QStringLiteral("started"), QString()},
                    {QStringLiteral("finished"), QStringLiteral("2025-06-05T10:12:12")},
                    {QStringLiteral("source"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("chapter")}}}};
    file.write(QJsonDocument(QJsonArray{job}).toJson(QJsonDocument::Compact));
    file.close();

    RenderQueue queue(dir.filePath(QStringLiteral("q")));
    QCOMPARE(queue.rowCount(), 1);
    const RenderJob *loaded = queue.find(QStringLiteral("j1"));
    QVERIFY(loaded);
    QCOMPARE(loaded->target, JobTarget::Farm);
    QCOMPARE(loaded->state, JobState::Done);
    QCOMPARE(loaded->settings.value(QStringLiteral("crf")).toInt(), 18);
    QCOMPARE(loaded->created, QDateTime::fromString(QStringLiteral("2025-06-05T10:11:12"), Qt::ISODate));
    QVERIFY(!loaded->started.isValid());
    QCOMPARE(loaded->source.value(QStringLiteral("kind")).toString(), QStringLiteral("chapter"));
}

QTEST_GUILESS_MAIN(TestFarm)
#include "tst_farm.moc"
