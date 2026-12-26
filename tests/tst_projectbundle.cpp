#include "LegacyBundle.h"
#include "core/base/ZipArchive.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"
#include "core/project/parts/SaveParts.h"
#include "core/project/media/ImageSequence.h"
#include "engine/project/ProjectBundle.h"
#include "engine/project/ProjectDependencies.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace drift::bundle;

// The bundle is written from scratch here; tests/data/save-format has files of earlier versions.

class TestProjectBundle : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void roundTripsMixedStorage();
    void dedupesRepeatedPaths();
    void namesDifferingOnlyInCaseStayApart();
    void keepsDocumentResourceLayout();
    void compressesTextButNotMedia();
    void rejectsImplausibleManifestSize();
    void skipsAlreadyExtractedBlobs();
    void degradesMissingMediaToReference();
    void rejectsNewerContainers();
    void rejectsCorruptBlob();
    void rejectsCorruptLegacyManifest();
    void rejectsOtherFiles();
    void readsLegacyContainer();
    void anyOneDamagedByteIsRepaired();
    void truncatedFileKeepsItsParts();
    void damagedIndexStillFindsMedia();
    void backupIsTheSameFromFileAndRequest();
    void failedWriteLeavesNothingBehind();
    void cancellingWriteKeepsPreviousFile();
    void collectsIntoTypedFolders();
    void collectReusesSameBytesAndSuffixesOthers();
    void collectMoveDeletesOriginals();
    void cancelledCollectMoveRestoresOriginals();
    void packagesImageSequenceFrames();
    void collectsImageSequenceIntoOneFolder();

private:
    QString writeSource(const QString &name, const QByteArray &content) const;
    // Five tiny PNGs named <dir>/render_0001.png ..; returns the sequence path for them.
    QString writeSequence(const QString &dir) const;
    // A bundle with one embedded .mp4 and one referenced .mp4, plus a face-track JSON.
    WriteRequest sampleRequest() const;
    void flipByte(const QString &path, qint64 offset) const;
    QTemporaryDir m_tmp;
};

void TestProjectBundle::init()
{
    QVERIFY(m_tmp.isValid());
}

QString TestProjectBundle::writeSource(const QString &name, const QByteArray &content) const
{
    const QString path = m_tmp.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(content);
    return path;
}

namespace {

drift::Project sampleProject()
{
    drift::Project project;
    project.setId(QStringLiteral("proj-1"));
    project.setName(QStringLiteral("Sample"));
    for (int t = 0; t < 2; ++t) {
        drift::Track track;
        track.type = drift::TrackType::Text;
        track.name = QStringLiteral("Titles %1").arg(t);
        track.number = t + 2; // a load numbers tracks that have none
        for (int i = 0; i < 3; ++i) {
            drift::Clip clip;
            clip.id = QStringLiteral("t%1-%2").arg(t).arg(i);
            clip.type = drift::ClipType::Text;
            clip.name = QStringLiteral("Title %1").arg(i);
            clip.timelineStart = drift::secondsToUs(2.0 * i);
            clip.timelineDuration = clip.srcOut = drift::secondsToUs(1.5);
            track.clips.append(clip);
        }
        project.tracks().append(track);
    }
    for (qsizetype t = 0; t < project.tracks().size(); ++t)
        project.tracks()[t].id = QStringLiteral("track-%1").arg(t);
    project.setCreatedAt(QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5), QTimeZone::UTC));
    project.setModifiedAt(project.createdAt());
    return project;
}

// The first part that differs, empty when none does: QCOMPARE prints only the start of a set.
QByteArray difference(const drift::parts::PartSet &actual, const drift::parts::PartSet &expected)
{
    if (actual.keys() != expected.keys())
        return "parts: " + actual.keys().join(QLatin1Char(' ')).toUtf8() + " / " + expected.keys().join(QLatin1Char(' ')).toUtf8();
    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
        const QByteArray &a = *actual.constFind(it.key());
        for (qsizetype i = 0; a != *it && i <= a.size(); ++i) {
            if (a.left(i + 1) != it->left(i + 1))
                return it.key().toUtf8() + ": " + a.mid(qMax<qsizetype>(0, i - 80), 160) + " / " + it->mid(qMax<qsizetype>(0, i - 80), 160);
        }
    }
    return {};
}

QByteArray bytesOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

WriteRequest TestProjectBundle::sampleRequest() const
{
    WriteRequest request;
    request.parts = drift::parts::writeParts(sampleProject(), {});
    request.projectId = QStringLiteral("proj-1");
    request.title = QStringLiteral("Sample");
    request.author = QStringLiteral("Tester");
    request.description = QStringLiteral("A project");
    request.createdAt = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    request.modifiedAt = request.createdAt;

    AddonRef addon;
    addon.id = QStringLiteral("cinematic");
    addon.version = QStringLiteral("1.2.0");
    addon.name = QStringLiteral("Cinematic Effects");
    addon.kinds = {QStringLiteral("effects")};
    request.addons = {addon};

    MediaEntry embedded;
    embedded.originalPath = writeSource(QStringLiteral("a.mp4"), QByteArray(4096, '\x01'));
    embedded.role = MediaRole::Source;
    embedded.embedded = true;

    MediaEntry referenced;
    referenced.originalPath = writeSource(QStringLiteral("b.mp4"), QByteArray(2048, '\x02'));
    referenced.role = MediaRole::Source;
    referenced.embedded = false;

    MediaEntry faceTrack;
    faceTrack.originalPath =
        writeSource(QStringLiteral("face.json"), QByteArray(8192, 'x'));
    faceTrack.role = MediaRole::FaceTrack;
    faceTrack.embedded = true;

    request.media = {embedded, referenced, faceTrack};
    return request;
}

void TestProjectBundle::flipByte(const QString &path, qint64 offset) const
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.seek(offset < 0 ? file.size() + offset : offset));
    char byte = 0;
    QCOMPARE(file.read(&byte, 1), 1LL);
    byte = char(byte ^ 0xff);
    QVERIFY(file.seek(offset < 0 ? file.size() + offset : offset));
    QCOMPARE(file.write(&byte, 1), 1LL);
}

void TestProjectBundle::roundTripsMixedStorage()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("round.drift"));

    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QCOMPARE(info->projectId, QStringLiteral("proj-1"));
    QCOMPARE(info->title, QStringLiteral("Sample"));
    QCOMPARE(info->author, QStringLiteral("Tester"));
    QCOMPARE(info->description, QStringLiteral("A project"));
    QCOMPARE(info->createdAt, request.createdAt);
    const auto project = readProject(path);
    QVERIFY2(project.has_value(), project ? "" : qPrintable(project.error()));
    QVERIFY(project->report.isEmpty());
    QCOMPARE(difference(drift::parts::writeParts(project->project, {}), request.parts), QByteArray());
    QCOMPARE(info->addons.size(), 1);
    QCOMPARE(info->addons.first().id, QStringLiteral("cinematic"));
    QCOMPARE(info->addons.first().version, QStringLiteral("1.2.0"));
    QCOMPARE(info->addons.first().kinds, QStringList{QStringLiteral("effects")});
    QCOMPARE(info->media.size(), 3);
    QCOMPARE(info->embeddedBytes, 4096u + 8192u);

    const QString dest = m_tmp.filePath(QStringLiteral("out"));
    QHash<QString, QString> remap;
    { const auto bundleResult = extract(path, dest, {}, &remap); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    // Only the embedded entries move; the referenced one still points at the original file.
    QCOMPARE(remap.size(), 2);
    QVERIFY(remap.contains(request.media.at(0).originalPath));
    QVERIFY(!remap.contains(request.media.at(1).originalPath));
    QVERIFY(remap.contains(request.media.at(2).originalPath));

    for (const MediaEntry &entry : request.media) {
        if (!entry.embedded)
            continue;
        QFile original(entry.originalPath);
        QFile extracted(remap.value(entry.originalPath));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QVERIFY2(extracted.open(QIODevice::ReadOnly),
                 qPrintable(remap.value(entry.originalPath)));
        QCOMPARE(extracted.readAll(), original.readAll());
    }
}

void TestProjectBundle::dedupesRepeatedPaths()
{
    WriteRequest request = sampleRequest();
    // A clip carries a copy of its asset's path, which is exactly this shape.
    MediaEntry duplicate = request.media.at(0);
    request.media.append(duplicate);

    const QString path = m_tmp.filePath(QStringLiteral("dedup.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QCOMPARE(info->media.size(), 4);
    QCOMPARE(info->media.at(0).blob, info->media.at(3).blob);
    QCOMPARE(info->media.at(0).fileName, info->media.at(3).fileName);
    // Two entries, one copy of the bytes: 4096 + 8192, not 4096 twice.
    QCOMPARE(info->embeddedBytes, 4096u + 8192u + 4096u);

    QDir dir(m_tmp.filePath(QStringLiteral("dedup-out")));
    QHash<QString, QString> remap;
    { const auto bundleResult = extract(path, dir.path(), {}, &remap); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    // Windows does not hide dot files, so the extraction index is listed on purpose everywhere.
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden, QDir::Name),
             (QStringList{QStringLiteral(".extracted.json"), QStringLiteral("a.mp4"), QStringLiteral("face.json")}));
}

// Windows and macOS disks would unpack "A.mp4" over "a.mp4".
void TestProjectBundle::namesDifferingOnlyInCaseStayApart()
{
    WriteRequest request = sampleRequest();
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("other")));
    MediaEntry upper = request.media.at(0);
    upper.originalPath = writeSource(QStringLiteral("other/A.mp4"), QByteArray(4096, '\x03'));
    request.media.append(upper);

    const QString path = m_tmp.filePath(QStringLiteral("case.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QCOMPARE(info->media.at(0).fileName, QStringLiteral("a.mp4"));
    QCOMPARE(info->media.at(3).fileName, QStringLiteral("A-2.mp4"));
}

void TestProjectBundle::keepsDocumentResourceLayout()
{
    // Two animations from different folders that both name images/img_0.png, one image also used
    // as standalone media, and a referenced document whose resource must stay behind with it.
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("a/images")));
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("b/images")));
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("c/images")));
    const QString docA = writeSource(QStringLiteral("a/anim.json"), "{\"a\":1}");
    const QString imgA = writeSource(QStringLiteral("a/images/img_0.png"), QByteArray(300, 'A'));
    const QString docB = writeSource(QStringLiteral("b/anim.json"), "{\"b\":2}");
    const QString imgB = writeSource(QStringLiteral("b/images/img_0.png"), QByteArray(200, 'B'));
    const QString docC = writeSource(QStringLiteral("c/anim.json"), "{\"c\":3}");
    const QString imgC = writeSource(QStringLiteral("c/images/img_0.png"), QByteArray(100, 'C'));

    const auto entry = [](const QString &path, const QString &resourceOf, bool embedded) {
        MediaEntry e;
        e.originalPath = path;
        e.resourceOf = resourceOf;
        e.embedded = embedded;
        return e;
    };
    WriteRequest request = sampleRequest();
    request.media = {entry(imgA, QString(), true), entry(docA, QString(), true),
                     entry(imgA, docA, true),      entry(docB, QString(), true),
                     entry(imgB, docB, true),      entry(docC, QString(), false),
                     entry(imgC, docC, true)};

    const QString path = m_tmp.filePath(QStringLiteral("layout.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QVERIFY(!info->media.at(6).embedded);
    QCOMPARE(info->media.at(6).resourceOf, docC);

    const QString dest = m_tmp.filePath(QStringLiteral("layout-out"));
    QHash<QString, QString> remap;
    { const auto bundleResult = extract(path, dest, {}, &remap); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    // Documents and standalone media are remapped; resources are found beside their document.
    QCOMPARE(remap.size(), 3);
    const auto readAt = [](const QString &file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const QString outA = remap.value(docA);
    const QString outB = remap.value(docB);
    QVERIFY(QFileInfo(outA).absolutePath() != QFileInfo(outB).absolutePath());
    QCOMPARE(readAt(outA), readAt(docA));
    QCOMPARE(readAt(outB), readAt(docB));
    QCOMPARE(readAt(QFileInfo(outA).absolutePath() + QStringLiteral("/images/img_0.png")), readAt(imgA));
    QCOMPARE(readAt(QFileInfo(outB).absolutePath() + QStringLiteral("/images/img_0.png")), readAt(imgB));
    QCOMPARE(readAt(remap.value(imgA)), readAt(imgA));
}

void TestProjectBundle::compressesTextButNotMedia()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("codec.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto entries = drift::zip::readEntries(file);
    QVERIFY(entries.has_value());
    QHash<QString, int> methods;
    for (const drift::zip::Entry &entry : *entries)
        methods.insert(entry.path, entry.method);
    QCOMPARE(methods.value(QStringLiteral("media/a.mp4"), -1), 0);
    QCOMPARE(methods.value(QStringLiteral("media/face.json"), -1), 8);
    QCOMPARE(entries->constFirst().path, QStringLiteral("manifest.json"));
}

void TestProjectBundle::rejectsImplausibleManifestSize()
{
    const QString path = m_tmp.filePath(QStringLiteral("big-claim.drift"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    file.write(legacyBundle(sampleProject().toJson()));
    // manifestRaw sits at offset 16; claim 4 GiB - 1, far past the decompressed ceiling.
    QVERIFY(file.seek(16));
    QCOMPARE(file.write(QByteArray(4, '\xff')), 4);
    file.close();
    const auto failedInfo = readManifest(path);
    QVERIFY(!failedInfo.has_value());
    QVERIFY(failedInfo.error().contains(QStringLiteral("implausible")));
}

void TestProjectBundle::skipsAlreadyExtractedBlobs()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("reopen.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const QString dest = m_tmp.filePath(QStringLiteral("reopen-out"));
    QHash<QString, QString> remap;
    { const auto bundleResult = extract(path, dest, {}, &remap); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const QString target = remap.value(request.media.at(0).originalPath);
    const QDateTime before = QFileInfo(target).lastModified();

    QHash<QString, QString> second;
    { const auto bundleResult = extract(path, dest, {}, &second); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    QCOMPARE(second, remap);
    QCOMPARE(QFileInfo(target).lastModified(), before);
}

void TestProjectBundle::degradesMissingMediaToReference()
{
    WriteRequest request = sampleRequest();
    MediaEntry gone;
    gone.originalPath = m_tmp.filePath(QStringLiteral("never-existed.mp4"));
    gone.role = MediaRole::Source;
    gone.embedded = true;
    request.media.append(gone);

    // Losing one file must not cost the user the edit itself.
    const QString path = m_tmp.filePath(QStringLiteral("missing.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QCOMPARE(info->media.size(), 4);
    QVERIFY(!info->media.at(3).embedded);
    QCOMPARE(info->media.at(3).originalPath, gone.originalPath);
}

void TestProjectBundle::rejectsNewerContainers()
{
    // A bumped minor of the old container still opens; a bumped major does not.
    const QJsonObject document = sampleProject().toJson();
    const QString minor = writeSource(QStringLiteral("minor.drift"), legacyBundle(document, {}, QStringLiteral("1.99.0")));
    { const auto minorInfo = readManifest(minor); QVERIFY2(minorInfo.has_value(), qPrintable(minorInfo.error_or(QString()))); }
    const QString major = writeSource(QStringLiteral("major.drift"), legacyBundle(document, {}, QStringLiteral("2.0.0")));
    const auto failedInfo = readManifest(major);
    QVERIFY(!failedInfo.has_value());
    QVERIFY(failedInfo.error().contains(QStringLiteral("newer version")));

    const QString path = m_tmp.filePath(QStringLiteral("newer.drift"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    drift::zip::Writer zip(&file);
    QVERIFY(zip.addFile(QStringLiteral("manifest.json"), "{\"format\": 2}"));
    QVERIFY(zip.finish());
    file.close();
    const auto newer = readManifest(path);
    QVERIFY(!newer.has_value());
    QVERIFY(newer.error().contains(QStringLiteral("newer version")));
    QVERIFY(!readProject(path).has_value());
}

void TestProjectBundle::rejectsCorruptBlob()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("badblob.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const qsizetype at = bytesOf(path).indexOf(QByteArray(4096, '\x01'));
    QVERIFY(at > 0);
    flipByte(path, at + 2048);

    const QString dest = m_tmp.filePath(QStringLiteral("badblob-out"));
    QHash<QString, QString> remap;
    const auto failedExtract = extract(path, dest, {}, &remap);
    QVERIFY(!failedExtract);
    QVERIFY(!failedExtract.error().isEmpty());
}

void TestProjectBundle::rejectsCorruptLegacyManifest()
{
    const QString path = writeSource(QStringLiteral("badmanifest.drift"), legacyBundle(sampleProject().toJson()));
    QVERIFY(readManifest(path).has_value());
    flipByte(path, 60); // inside the compressed manifest, past the 52-byte header

    const auto failedInfo = readManifest(path);
    QVERIFY(!failedInfo.has_value());
    QVERIFY(!failedInfo.error().isEmpty());
}

void TestProjectBundle::rejectsOtherFiles()
{
    for (const QByteArray &bytes : {QByteArray(), QByteArray("PK"), QByteArray(5000, 'x'),
                                    QJsonDocument(sampleProject().toJson()).toJson()})
        QVERIFY(!readManifest(writeSource(QStringLiteral("other.drift"), bytes)).has_value());

    QFile file(m_tmp.filePath(QStringLiteral("letter.docx")));
    QVERIFY(file.open(QIODevice::ReadWrite));
    drift::zip::Writer zip(&file);
    QVERIFY(zip.addFile(QStringLiteral("word/document.xml"), "<w/>"));
    QVERIFY(zip.finish());
    file.close();
    QVERIFY(!readManifest(file.fileName()).has_value());
    QVERIFY(!readProject(file.fileName()).has_value());
}

void TestProjectBundle::readsLegacyContainer()
{
    const QByteArray media(3000, 'm');
    const QString path = writeSource(QStringLiteral("legacy.drift"),
                                     legacyBundle(sampleProject().toJson(), {{QStringLiteral("/old/a.mp4"), QStringLiteral("a.mp4"), media}}));
    const auto info = readManifest(path);
    QVERIFY2(info.has_value(), qPrintable(info.error_or(QString())));
    QCOMPARE(info->projectId, QStringLiteral("proj-1"));
    const auto loaded = readProject(path);
    QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
    QCOMPARE(difference(drift::parts::writeParts(loaded->project, {}), sampleRequest().parts), QByteArray());

    QHash<QString, QString> remap;
    QVERIFY(extract(path, m_tmp.filePath(QStringLiteral("legacy-out")), {}, &remap).has_value());
    QCOMPARE(bytesOf(remap.value(QStringLiteral("/old/a.mp4"))), media);

    // Its backup is its document, which opens like any other.
    const auto backup = backupOf(path);
    QVERIFY(backup.has_value());
    QCOMPARE(backup->projectId, QStringLiteral("proj-1"));
    const auto restored = readProject(writeSource(QStringLiteral("legacy-backup"), backup->payload));
    QVERIFY(restored.has_value());
    QCOMPARE(difference(drift::parts::writeParts(restored->project, {}), sampleRequest().parts), QByteArray());
}

void TestProjectBundle::anyOneDamagedByteIsRepaired()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("flip.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const QByteArray sound = bytesOf(path);

    // A step that is no multiple of any record size, so headers, data and directory are all hit.
    const qsizetype step = qMax<qsizetype>(1, sound.size() / 400) | 1;
    for (qsizetype at = 0; at < sound.size(); at += step) {
        QByteArray damaged = sound;
        damaged[at] = char(damaged.at(at) ^ 0xff);
        QBuffer buffer(&damaged);
        QVERIFY(buffer.open(QIODevice::ReadOnly));
        const auto loaded = readProject(buffer);
        const QByteArray where = "byte " + QByteArray::number(at);
        QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(QString::fromLatin1(where) + loaded.error()));
        QVERIFY2(loaded->report.lost.isEmpty(), where);
        const QByteArray changed = difference(drift::parts::writeParts(loaded->project, {}), request.parts);
        QVERIFY2(changed.isEmpty(), (where + ": " + changed).constData());
    }
}

void TestProjectBundle::truncatedFileKeepsItsParts()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("cut.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const QByteArray sound = bytesOf(path);
    const qsizetype media = sound.indexOf(QByteArray(4096, '\x01'));
    QVERIFY(media > 0);

    for (const qsizetype size : {sound.size() - 1, sound.size() - 300, media + 4096, media + 10}) {
        QByteArray cut = sound.left(size);
        QBuffer buffer(&cut);
        QVERIFY(buffer.open(QIODevice::ReadOnly));
        const auto loaded = readProject(buffer);
        QVERIFY2(loaded.has_value(), loaded ? "" : qPrintable(loaded.error()));
        QVERIFY(loaded->report.lost.isEmpty());
        QVERIFY(!loaded->report.repaired.isEmpty());
        QCOMPARE(difference(drift::parts::writeParts(loaded->project, {}), request.parts), QByteArray());
    }
    for (qsizetype size = 0; size < media; size += qMax<qsizetype>(1, media / 60)) {
        QByteArray cut = sound.left(size);
        QBuffer buffer(&cut);
        QVERIFY(buffer.open(QIODevice::ReadOnly));
        const auto loaded = readProject(buffer);
        QVERIFY(!loaded.has_value() || !loaded->report.isEmpty());
    }
}

void TestProjectBundle::damagedIndexStillFindsMedia()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("noindex.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    QFile file(path);
    QVERIFY(file.resize(file.size() - 30));

    QHash<QString, QString> remap;
    QStringList damaged;
    QVERIFY(extract(path, m_tmp.filePath(QStringLiteral("noindex-out")), {}, &remap, {}, &damaged).has_value());
    QVERIFY(damaged.isEmpty());
    QCOMPARE(bytesOf(remap.value(request.media.at(0).originalPath)), QByteArray(4096, '\x01'));
}

void TestProjectBundle::backupIsTheSameFromFileAndRequest()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("backed.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const auto fromFile = backupOf(path);
    const auto fromRequest = backupOf(request);
    QVERIFY(fromFile.has_value() && fromRequest.has_value());
    QCOMPARE(fromFile->projectId, request.projectId);
    QCOMPARE(fromFile->payload, fromRequest->payload);
}

void TestProjectBundle::failedWriteLeavesNothingBehind()
{
    const QDir dir(m_tmp.filePath(QStringLiteral("clean")));
    QVERIFY(QDir().mkpath(dir.path()));
    const QString path = dir.filePath(QStringLiteral("a.drift"));
    QVERIFY(!write(path, sampleRequest(), [](qint64, qint64) { return false; }).has_value());
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden), QStringList());
    QVERIFY(write(path, sampleRequest(), {}).has_value());
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("a.drift")});

#ifdef Q_OS_UNIX
    // Replacing keeps the permissions, and a link stays one.
    const QFileDevice::Permissions shared = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup;
    QVERIFY(QFile::setPermissions(path, shared));
    const QString link = dir.filePath(QStringLiteral("link.drift"));
    QVERIFY(QFile::link(path, link));
    QVERIFY(write(link, sampleRequest(), {}).has_value());
    QVERIFY(QFileInfo(link).isSymLink());
    QCOMPARE(QFile::permissions(path) & (QFile::ReadOther | QFile::ReadGroup | QFile::WriteOwner), QFile::ReadGroup | QFile::WriteOwner);
#endif
}

void TestProjectBundle::cancellingWriteKeepsPreviousFile()
{
    const WriteRequest request = sampleRequest();
    const QString path = m_tmp.filePath(QStringLiteral("cancel.drift"));

    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    const QByteArray before = [&] {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    QVERIFY(!before.isEmpty());

    // The rewrite is staged beside it, so an abort must leave the good bundle in place.
    const auto cancelled = write(path, request, [](qint64, qint64) { return false; });
    QVERIFY(!cancelled);
    QCOMPARE(cancelled.error(), QStringLiteral("Cancelled"));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), before);
}

namespace {

MediaEntry collectEntry(const QString &path, const QString &resourceOf = QString(),
                        MediaRole role = MediaRole::Source)
{
    MediaEntry e;
    e.originalPath = path;
    e.resourceOf = resourceOf;
    e.role = role;
    return e;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

void TestProjectBundle::collectsIntoTypedFolders()
{
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("src/anim/images")));
    const QString clip = writeSource(QStringLiteral("src/clip.mp4"), QByteArray(500, 'v'));
    const QString doc = writeSource(QStringLiteral("src/anim/anim.json"), "{}");
    const QString img = writeSource(QStringLiteral("src/anim/images/img_0.png"), "png");
    const QString matte = writeSource(QStringLiteral("src/matte.mkv"), "matte");
    const QList<MediaEntry> media = {collectEntry(clip), collectEntry(doc), collectEntry(img, doc),
                                     collectEntry(matte, QString(), MediaRole::Matte),
                                     collectEntry(m_tmp.filePath(QStringLiteral("gone.mp4")))};
    const QHash<QString, QString> subfolders = {{clip, QStringLiteral("Video")},
                                                {matte, QStringLiteral("Derived")}};

    const QString dest = m_tmp.filePath(QStringLiteral("collect-typed"));
    QVERIFY(QDir().mkpath(dest));
    QHash<QString, QString> remap;
    { const auto collectResult = collectToFolder(media, subfolders, dest, false, {}, &remap, nullptr); QVERIFY2(collectResult, qPrintable(collectResult.error_or(QString()))); }

    // The missing file is skipped; the resource travels with its document but is not remapped.
    QCOMPARE(remap.size(), 3);
    QCOMPARE(remap.value(clip), QDir(dest).filePath(QStringLiteral("Video/clip.mp4")));
    QCOMPARE(remap.value(matte), QDir(dest).filePath(QStringLiteral("Derived/matte.mkv")));
    QCOMPARE(remap.value(doc), QDir(dest).filePath(QStringLiteral("Other/anim/anim.json")));
    QCOMPARE(readAll(QDir(dest).filePath(QStringLiteral("Other/anim/images/img_0.png"))),
             QByteArray("png"));
    QVERIFY(QFileInfo::exists(clip));
}

void TestProjectBundle::collectReusesSameBytesAndSuffixesOthers()
{
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("x")));
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("y")));
    const QString first = writeSource(QStringLiteral("x/take.mp4"), "first");
    const QString second = writeSource(QStringLiteral("y/take.mp4"), "other");
    const QHash<QString, QString> subfolders = {{first, QStringLiteral("Video")},
                                                {second, QStringLiteral("Video")}};
    const QString dest = m_tmp.filePath(QStringLiteral("collect-reuse"));
    QVERIFY(QDir().mkpath(dest));

    QHash<QString, QString> remap;
    { const auto collectResult = collectToFolder({collectEntry(first), collectEntry(second)}, subfolders, dest, false,
                             {}, &remap, nullptr); QVERIFY2(collectResult, qPrintable(collectResult.error_or(QString()))); }
    const QString firstOut = QDir(dest).filePath(QStringLiteral("Video/take.mp4"));
    const QString secondOut = QDir(dest).filePath(QStringLiteral("Video/take (2).mp4"));
    QCOMPARE(remap.value(first), firstOut);
    QCOMPARE(remap.value(second), secondOut);
    QCOMPARE(readAll(secondOut), QByteArray("other"));

    // Collecting again finds both already there instead of making a third and fourth copy.
    QHash<QString, QString> again;
    { const auto collectResult = collectToFolder({collectEntry(first), collectEntry(second)}, subfolders, dest, false,
                             {}, &again, nullptr); QVERIFY2(collectResult, qPrintable(collectResult.error_or(QString()))); }
    QCOMPARE(again, remap);
    QCOMPARE(QDir(QDir(dest).filePath(QStringLiteral("Video"))).entryList(QDir::Files).size(), 2);
}

void TestProjectBundle::collectMoveDeletesOriginals()
{
    QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("src/anim/images")));
    const QString clip = writeSource(QStringLiteral("src/clip.mp4"), "video");
    const QString doc = writeSource(QStringLiteral("src/anim/anim.json"), "{}");
    const QString img = writeSource(QStringLiteral("src/anim/images/img_0.png"), "png");
    // The image is also a bin asset in its own right, so the move needs it twice.
    const QList<MediaEntry> media = {collectEntry(doc), collectEntry(img, doc), collectEntry(img),
                                     collectEntry(clip)};
    const QHash<QString, QString> subfolders = {{clip, QStringLiteral("Video")},
                                                {img, QStringLiteral("Images")}};
    const QString dest = m_tmp.filePath(QStringLiteral("collect-move"));
    QVERIFY(QDir().mkpath(dest));

    QHash<QString, QString> remap;
    int undeleted = -1;
    { const auto collectResult = collectToFolder(media, subfolders, dest, true, {}, &remap, &undeleted); QVERIFY2(collectResult, qPrintable(collectResult.error_or(QString()))); }
    QCOMPARE(undeleted, 0);
    QVERIFY(!QFileInfo::exists(clip));
    QVERIFY(!QFileInfo::exists(doc));
    QVERIFY(!QFileInfo::exists(img));
    QCOMPARE(readAll(remap.value(clip)), QByteArray("video"));
    QCOMPARE(readAll(remap.value(img)), QByteArray("png"));
    QCOMPARE(readAll(QDir(dest).filePath(QStringLiteral("Other/anim/images/img_0.png"))),
             QByteArray("png"));
}

void TestProjectBundle::cancelledCollectMoveRestoresOriginals()
{
    const QString a = writeSource(QStringLiteral("a.mp4"), QByteArray(100, 'a'));
    const QString b = writeSource(QStringLiteral("b.mp4"), QByteArray(100, 'b'));
    const QString dest = m_tmp.filePath(QStringLiteral("collect-cancel"));
    QVERIFY(QDir().mkpath(dest));

    int calls = 0;
    const auto cancelSecond = [&calls](qint64, qint64) { return ++calls < 2; };
    QHash<QString, QString> remap;
    QVERIFY(!collectToFolder({collectEntry(a), collectEntry(b)}, {}, dest, true, cancelSecond,
                             &remap, nullptr));
    QVERIFY(remap.isEmpty());
    QCOMPARE(readAll(a), QByteArray(100, 'a'));
    QCOMPARE(readAll(b), QByteArray(100, 'b'));
    QVERIFY(!QFileInfo::exists(QDir(dest).filePath(QStringLiteral("Other/a.mp4"))));
    QVERIFY(!QFileInfo::exists(QDir(dest).filePath(QStringLiteral("Other/b.mp4"))));
}

QString TestProjectBundle::writeSequence(const QString &dir) const
{
    QDir().mkpath(m_tmp.filePath(dir));
    for (int i = 1; i <= 5; ++i) {
        QImage image(4, 4, QImage::Format_RGB32);
        image.fill(QColor(i * 40, 0, 0));
        image.save(m_tmp.filePath(dir + QStringLiteral("/render_") + QStringLiteral("%1").arg(i, 4, 10, QLatin1Char('0'))
                                  + QStringLiteral(".png")));
    }
    drift::ImageSequence sequence;
    sequence.pattern = m_tmp.filePath(dir) + QStringLiteral("/render_%04d.png");
    sequence.start = 1;
    sequence.fpsNum = 24;
    return drift::imageSequencePath(sequence);
}

void TestProjectBundle::packagesImageSequenceFrames()
{
    const QString sequencePath = writeSequence(QStringLiteral("seq-pack"));
    const auto sequence = drift::parseImageSequencePath(sequencePath);
    QVERIFY(sequence.has_value());

    WriteRequest request = sampleRequest();
    request.media.clear();
    MediaEntry entry;
    entry.originalPath = sequencePath;
    entry.embedded = true;
    request.media.append(entry);
    for (const QString &frame : drift::imageSequenceFrames(*sequence)) {
        MediaEntry resource;
        resource.originalPath = frame;
        resource.resourceOf = sequencePath;
        resource.embedded = true;
        request.media.append(resource);
    }
    QCOMPARE(request.media.size(), 6);

    const QString path = m_tmp.filePath(QStringLiteral("seq.drift"));
    { const auto bundleResult = write(path, request, {}); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }

    const QString dest = m_tmp.filePath(QStringLiteral("seq-out"));
    QHash<QString, QString> remap;
    { const auto bundleResult = extract(path, dest, {}, &remap); QVERIFY2(bundleResult, qPrintable(bundleResult.error_or(QString()))); }
    QCOMPARE(remap.size(), 1);
    const auto unpacked = drift::parseImageSequencePath(remap.value(sequencePath));
    QVERIFY(unpacked.has_value());
    QCOMPARE(unpacked->start, 1);
    QCOMPARE(unpacked->fpsNum, 24);
    QCOMPARE(QFileInfo(unpacked->pattern).fileName(), QStringLiteral("render_%04d.png"));
    const QStringList frames = drift::imageSequenceFrames(*unpacked);
    QCOMPARE(frames.size(), 5);
    const QStringList originals = drift::imageSequenceFrames(*sequence);
    for (int i = 0; i < frames.size(); ++i)
        QCOMPARE(readAll(frames.at(i)), readAll(originals.at(i)));
}

void TestProjectBundle::collectsImageSequenceIntoOneFolder()
{
    const QString sequencePath = writeSequence(QStringLiteral("seq-src"));
    const auto sequence = drift::parseImageSequencePath(sequencePath);
    QVERIFY(sequence.has_value());
    const QStringList originals = drift::imageSequenceFrames(*sequence);
    QCOMPARE(originals.size(), 5);
    QList<QByteArray> bytes;
    for (const QString &frame : originals)
        bytes.append(readAll(frame));

    QList<MediaEntry> media = {collectEntry(sequencePath)};
    for (const QString &frame : originals)
        media.append(collectEntry(frame, sequencePath));
    const QHash<QString, QString> subfolders = {{sequencePath, QStringLiteral("Video")}};

    const auto check = [&](const QString &dest, const QString &folderName) {
        QHash<QString, QString> remap;
        int undeleted = -1;
        { const auto collectResult = collectToFolder(media, subfolders, dest, dest.contains(QLatin1String("move")),
                                 {}, &remap, &undeleted); QVERIFY2(collectResult, qPrintable(collectResult.error_or(QString()))); }
        QCOMPARE(remap.size(), 1);
        const auto moved = drift::parseImageSequencePath(remap.value(sequencePath));
        QVERIFY(moved.has_value());
        QCOMPARE(moved->start, 1);
        QCOMPARE(moved->fpsNum, 24);
        QCOMPARE(moved->pattern,
                 QDir(dest).filePath(QStringLiteral("Video/") + folderName + QStringLiteral("/render_%04d.png")));
        const QStringList frames = drift::imageSequenceFrames(*moved);
        QCOMPARE(frames.size(), 5);
        for (int i = 0; i < frames.size(); ++i)
            QCOMPARE(readAll(frames.at(i)), bytes.at(i));
    };

    const QString copyDest = m_tmp.filePath(QStringLiteral("seq-collect-copy"));
    QVERIFY(QDir().mkpath(copyDest));
    check(copyDest, QStringLiteral("render"));
    for (const QString &frame : originals)
        QVERIFY(QFileInfo::exists(frame));

    // The folder name is taken by identical frames, so collecting again reuses it...
    check(copyDest, QStringLiteral("render"));

    // ...and a different sequence with the same pattern gets a folder of its own, not renamed frames.
    QImage other(4, 4, QImage::Format_RGB32);
    other.fill(Qt::green);
    QVERIFY(other.save(originals.at(2)));
    bytes[2] = readAll(originals.at(2));
    check(copyDest, QStringLiteral("render (2)"));

    const QString moveDest = m_tmp.filePath(QStringLiteral("seq-collect-move"));
    QVERIFY(QDir().mkpath(moveDest));
    check(moveDest, QStringLiteral("render"));
    for (const QString &frame : originals)
        QVERIFY(!QFileInfo::exists(frame));
}

QTEST_MAIN(TestProjectBundle)
#include "tst_projectbundle.moc"
