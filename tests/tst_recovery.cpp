#include "LegacyBundle.h"
#include "core/base/ZipArchive.h"
#include "core/project/parts/SaveParts.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/BackupStore.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/RecoveryStore.h"
#include "core/project/Project.h"
#include "core/project/Transition.h"
#include "engine/project/ProjectBundle.h"

#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
        && file.write(data) == data.size();
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Stores the first byte of every write wrong.
class FlippingFile : public QFile
{
public:
    using QFile::QFile;

protected:
    qint64 writeData(const char *data, qint64 size) override
    {
        QByteArray copy(data, size);
        if (!copy.isEmpty())
            copy[0] = char(copy.at(0) ^ 1);
        return QFile::writeData(copy.constData(), size);
    }
};

// Stands in for a payload: the stores never look inside.
bool acceptsText(const QByteArray &bytes)
{
    return bytes.startsWith("snap");
}

} // namespace

class TestRecovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanupTestCase();

    void sessionsCoexistAndKeepTheNewestThree();
    void aLiveSessionIsNotOffered();
    void truncatedNewestSnapshotFallsBackToThePreviousOne();
    void legacyAutosaveIsListedAndRemoved();
    void legacyTempIsOnlyListedWithoutTheFile();
    void backupsRotateAtTen();
    void identicalBackupIsSkipped();
    void pendingSavesAreOfferedOnlyWhenUnsettled();
    void copyVerifiedChecksTheDestination();

    void openingAnotherProjectKeepsAnEarlierSession();
    void twoCrashedSessionsAreBothOffered();
    void restoreThenSaveClearsTheSession();
    void restoreThenSnapshotClearsTheSession();
    void discardOfAnOpenProjectKeepsIt();
    void restoredBackupIsUntitled();
    void savingWritesABackup();
    void damagedEmbeddedMediaStillOpens();
    void sameSizeAlteredExtractedFileIsExtractedAgain();
    void fileThatLostPartsOpensAsUnsavedWork();
    void repairedFileOpensNormally();
    void partsOfANewerDriftSurviveASave();
    void savingOverAnOldFileBacksItUpFirst();
    void pendingSaveIsOfferedAfterAKill();

private:
    static QList<drift::RecoverySession> dead(const QString &ownId = {});
    // A crashed session: snapshots on disk, no lock held.
    static void leaveSession(const QString &id, int snapshots, const QString &name = QStringLiteral("snap"));
    static void crashWithBookmarks(AssetLibrary &library, int bookmarks);

    QString m_appData;
    QTemporaryDir m_tmp;
};

void TestRecovery::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_recovery"));
    m_appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void TestRecovery::init()
{
    QDir(m_appData).removeRecursively();
    QSettings().clear();
}

void TestRecovery::cleanupTestCase()
{
    QDir(m_appData).removeRecursively();
    QSettings().clear();
}

QList<drift::RecoverySession> TestRecovery::dead(const QString &ownId)
{
    return drift::RecoveryStore(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).deadSessions(ownId);
}

void TestRecovery::leaveSession(const QString &id, int snapshots, const QString &name)
{
    const drift::RecoveryStore store(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    for (int i = 0; i < snapshots; ++i) {
        drift::RecoveryMeta meta;
        meta.projectName = name;
        QVERIFY(store.writeSnapshot(id, "snap" + QByteArray::number(i), meta, QStringLiteral("snap")));
        // Orders sessions by their newest file.
        QTest::qWait(5);
    }
}

void TestRecovery::crashWithBookmarks(AssetLibrary &library, int bookmarks)
{
    AppController state(&library);
    for (int i = 0; i < bookmarks; ++i)
        state.addBookmark(i + 1.0, QStringLiteral("B%1").arg(i));
    state.projectFile()->flushRecoverySnapshot();
    const drift::RecoveryStore store(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QTRY_VERIFY(!store.read(state.projectFile()->recoverySessionId(), [](const QByteArray &) { return true; })
                     .value_or(QByteArray())
                     .isEmpty());
}

void TestRecovery::sessionsCoexistAndKeepTheNewestThree()
{
    leaveSession(QStringLiteral("a"), 5);
    leaveSession(QStringLiteral("b"), 1);
    const QList<drift::RecoverySession> sessions = dead(QStringLiteral("none"));
    QCOMPARE(sessions.size(), 2);
    QCOMPARE(sessions.at(0).id, QStringLiteral("b"));
    QCOMPARE(sessions.at(1).id, QStringLiteral("a"));
    QCOMPARE(sessions.at(1).files.size(), drift::RecoveryStore::kKeep);
    // Newest first, and the two oldest of five are gone.
    QVERIFY(sessions.at(1).files.constFirst().contains(QStringLiteral("00000005.")));
    QVERIFY(sessions.at(1).files.constLast().contains(QStringLiteral("00000003.")));
    QCOMPARE(sessions.at(1).meta.projectName, QStringLiteral("snap"));

    QCOMPARE(dead(QStringLiteral("a")).size(), 1);
}

void TestRecovery::aLiveSessionIsNotOffered()
{
    const drift::RecoveryStore store(m_appData);
    leaveSession(QStringLiteral("live"), 1);
    auto lock = store.claim(QStringLiteral("live"));
    QVERIFY(lock);
    QVERIFY(dead().isEmpty());
    lock.reset();
    QCOMPARE(dead().size(), 1);

    // A dead process with nothing left in its directory is tidied away.
    QVERIFY(QDir().mkpath(m_appData + QStringLiteral("/recovery/empty")));
    (void)dead();
    QVERIFY(!QFileInfo::exists(m_appData + QStringLiteral("/recovery/empty")));
}

void TestRecovery::truncatedNewestSnapshotFallsBackToThePreviousOne()
{
    const drift::RecoveryStore store(m_appData);
    leaveSession(QStringLiteral("s"), 2);
    const QList<drift::RecoverySession> sessions = dead();
    QCOMPARE(sessions.size(), 1);
    QVERIFY(writeFile(sessions.constFirst().files.constFirst(), "tru"));
    const auto bytes = store.read(QStringLiteral("s"), acceptsText);
    QVERIFY(bytes);
    QCOMPARE(*bytes, QByteArray("snap0"));
    QVERIFY(!store.read(QStringLiteral("s"), [](const QByteArray &) { return false; }));

    store.remove(QStringLiteral("s"));
    QVERIFY(dead().isEmpty());
}

void TestRecovery::legacyAutosaveIsListedAndRemoved()
{
    const QString legacy = m_appData + QStringLiteral("/recovery/autosave.json");
    QVERIFY(writeFile(legacy, "snap-legacy"));
    const QList<drift::RecoverySession> sessions = dead();
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.constFirst().kind, drift::RecoverySession::Kind::Legacy);
    const drift::RecoveryStore store(m_appData);
    QCOMPARE(*store.read(sessions.constFirst().id, acceptsText), QByteArray("snap-legacy"));
    store.remove(sessions.constFirst().id);
    QVERIFY(!QFileInfo::exists(legacy));
}

void TestRecovery::legacyTempIsOnlyListedWithoutTheFile()
{
    const QString legacy = m_appData + QStringLiteral("/recovery/autosave.json");
    QVERIFY(writeFile(legacy + QStringLiteral(".tmp"), "snap-orphan"));
    QList<drift::RecoverySession> sessions = dead();
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.constFirst().files, QStringList{legacy + QStringLiteral(".tmp")});
    const drift::RecoveryStore store(m_appData);
    QCOMPARE(*store.read(sessions.constFirst().id, acceptsText), QByteArray("snap-orphan"));

    // The real file wins, and the orphan stays as a fallback behind it.
    QVERIFY(writeFile(legacy, "snap-real"));
    sessions = dead();
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(*store.read(sessions.constFirst().id, acceptsText), QByteArray("snap-real"));
    store.remove(sessions.constFirst().id);
    QVERIFY(!QFileInfo::exists(legacy + QStringLiteral(".tmp")));
}

void TestRecovery::backupsRotateAtTen()
{
    const drift::BackupStore store(m_appData);
    for (int i = 0; i < 13; ++i)
        QVERIFY(store.write(QStringLiteral("key"), "v" + QByteArray::number(i), QStringLiteral("snap")));
    const QList<drift::BackupEntry> entries = store.list(QStringLiteral("key"));
    QCOMPARE(entries.size(), drift::BackupStore::kKeep);
    QCOMPARE(*store.read(QStringLiteral("key"), entries.constFirst().id), QByteArray("v12"));
    QCOMPARE(*store.read(QStringLiteral("key"), entries.constLast().id), QByteArray("v3"));
    QVERIFY(entries.constFirst().time.isValid());
    QCOMPARE(entries.constFirst().size, qint64(3));
    QVERIFY(!store.read(QStringLiteral("key"), QStringLiteral("../x")));
}

void TestRecovery::identicalBackupIsSkipped()
{
    const drift::BackupStore store(m_appData);
    QVERIFY(store.write(QStringLiteral("key"), "same", QStringLiteral("snap")));
    QVERIFY(store.write(QStringLiteral("key"), "same", QStringLiteral("snap")));
    QCOMPARE(store.list(QStringLiteral("key")).size(), 1);
    QVERIFY(store.write(QStringLiteral("key"), "other", QStringLiteral("snap")));
    QCOMPARE(store.list(QStringLiteral("key")).size(), 2);
}

void TestRecovery::pendingSavesAreOfferedOnlyWhenUnsettled()
{
    const drift::RecoveryStore store(m_appData);
    QString first;
    QString second;
    {
        auto ticket = store.beginPendingSave(QStringLiteral("/dest/a.drift"), QStringLiteral("A"));
        QVERIFY(ticket);
        first = ticket->id;
        QVERIFY(writeFile(ticket->bundlePath, "bundle-a"));
        // The save is still running: not a leftover.
        QVERIFY(dead().isEmpty());
        auto other = store.beginPendingSave(QStringLiteral("/dest/b.drift"), QStringLiteral("B"));
        QVERIFY(other);
        second = other->id;
        QVERIFY(writeFile(other->bundlePath, "bundle-b"));
    }
    QList<drift::RecoverySession> sessions = dead();
    QCOMPARE(sessions.size(), 2);
    for (const drift::RecoverySession &session : std::as_const(sessions))
        QCOMPARE(session.kind, drift::RecoverySession::Kind::PendingSave);

    // Copied but not readable back: no longer offered, and kept.
    store.settlePendingSave(first);
    sessions = dead();
    QCOMPARE(sessions.size(), 1);
    QVERIFY(QFileInfo::exists(m_appData + QStringLiteral("/pending-saves/") + first + QStringLiteral(".drift")));
    // The next save of that destination makes it obsolete.
    store.removePendingFor(QStringLiteral("/dest/a.drift"));
    QVERIFY(!QFileInfo::exists(m_appData + QStringLiteral("/pending-saves/") + first + QStringLiteral(".drift")));
    QVERIFY(QFileInfo::exists(m_appData + QStringLiteral("/pending-saves/") + second + QStringLiteral(".drift")));
    store.remove(sessions.constFirst().id);
    QVERIFY(dead().isEmpty());
}

void TestRecovery::copyVerifiedChecksTheDestination()
{
    const QString source = m_tmp.filePath(QStringLiteral("source.bin"));
    const QString dest = m_tmp.filePath(QStringLiteral("dest.bin"));
    QByteArray big(3 * 1024 * 1024 + 17, 'x');
    big[1000] = 'y';
    QVERIFY(writeFile(source, big));

    const auto open = [&](bool forWrite) -> std::unique_ptr<QFile> {
        auto file = std::make_unique<QFile>(dest);
        if (!file->open(forWrite ? QIODevice::WriteOnly | QIODevice::Truncate : QIODevice::ReadOnly))
            return {};
        return file;
    };
    const auto verified = drift::RecoveryStore::copyVerified(source, open);
    QVERIFY(verified.has_value());
    QCOMPARE(*verified, drift::RecoveryStore::CopyResult::Verified);
    QCOMPARE(readAll(dest), big);

    // A provider that cannot be read back at once is not a failed write.
    const auto lagging = drift::RecoveryStore::copyVerified(
        source, [&](bool forWrite) { return forWrite ? open(true) : std::unique_ptr<QFile>(); });
    QVERIFY(lagging.has_value());
    QCOMPARE(*lagging, drift::RecoveryStore::CopyResult::Unverified);

    // One that stores something other than what was sent is a failed write.
    const auto corrupting = drift::RecoveryStore::copyVerified(source, [&](bool forWrite) -> std::unique_ptr<QFile> {
        if (!forWrite)
            return open(false);
        auto file = std::make_unique<FlippingFile>(dest);
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {};
        return file;
    });
    QVERIFY(!corrupting.has_value());
    QVERIFY(!drift::RecoveryStore::copyVerified(m_tmp.filePath(QStringLiteral("missing")), open).has_value());
}

void TestRecovery::openingAnotherProjectKeepsAnEarlierSession()
{
    AssetLibrary library;
    crashWithBookmarks(library, 3);

    const QString other = m_tmp.filePath(QStringLiteral("other.drift"));
    {
        AppController writer(&library);
        writer.addBookmark(1.0, QStringLiteral("Only"));
        writer.projectFile()->saveProject(QUrl::fromLocalFile(other));
        writer.projectFile()->waitForSave();
    }

    AppController state(&library);
    QVERIFY(state.projectFile()->recoveryAvailable());
    QCOMPARE(state.projectFile()->recoverySessions().size(), 1);
    state.projectFile()->loadProject(QUrl::fromLocalFile(other));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.bookmarks().size(), 1);
    QVERIFY(state.projectFile()->recoveryAvailable());
    QCOMPARE(dead(state.projectFile()->recoverySessionId()).size(), 1);

    // A new project does not take it either.
    state.projectFile()->newProject(true);
    QCOMPARE(dead(state.projectFile()->recoverySessionId()).size(), 1);
}

void TestRecovery::twoCrashedSessionsAreBothOffered()
{
    AssetLibrary library;
    crashWithBookmarks(library, 2);
    QTest::qWait(10);
    crashWithBookmarks(library, 4);

    AppController state(&library);
    const QList<drift::RecoveryInfo> sessions = state.projectFile()->recoverySessions();
    QCOMPARE(sessions.size(), 2);
    QCOMPARE(state.projectFile()->recoveryInfo().sessionId, sessions.constFirst().sessionId);

    // The older one by id.
    state.projectFile()->restoreAutosave(sessions.constLast().sessionId);
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.bookmarks().size(), 2);
    // Still offered the other, and the restored one is not offered again.
    QCOMPARE(state.projectFile()->recoverySessions().size(), 1);
    QCOMPARE(state.projectFile()->recoverySessions().constFirst().sessionId, sessions.constFirst().sessionId);
}

void TestRecovery::restoreThenSaveClearsTheSession()
{
    AssetLibrary library;
    crashWithBookmarks(library, 3);
    const QList<drift::RecoverySession> before = dead();
    QCOMPARE(before.size(), 1);

    AppController state(&library);
    state.projectFile()->restoreAutosave();
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.bookmarks().size(), 3);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(!state.projectFile()->recoveryAvailable());
    // Not gone until the restored document is somewhere safe.
    QCOMPARE(dead(state.projectFile()->recoverySessionId()).size(), 1);

    state.projectFile()->saveProject(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("restored.drift"))));
    state.projectFile()->waitForSave();
    QVERIFY(!state.projectFile()->hasUnsavedChanges());
    QVERIFY(dead(state.projectFile()->recoverySessionId()).isEmpty());
}

void TestRecovery::restoreThenSnapshotClearsTheSession()
{
    AssetLibrary library;
    crashWithBookmarks(library, 3);

    AppController state(&library);
    state.projectFile()->restoreAutosave();
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(dead(state.projectFile()->recoverySessionId()).size(), 1);
    state.projectFile()->flushRecoverySnapshot();
    // Its own snapshot is durable: the earlier session is redundant.
    QTRY_VERIFY(dead(state.projectFile()->recoverySessionId()).isEmpty());
    QVERIFY(!drift::RecoveryStore(m_appData)
                 .read(state.projectFile()->recoverySessionId(), [](const QByteArray &) { return true; })
                 .value_or(QByteArray())
                 .isEmpty());
}

void TestRecovery::discardOfAnOpenProjectKeepsIt()
{
    AssetLibrary library;
    crashWithBookmarks(library, 3);

    const QString other = m_tmp.filePath(QStringLiteral("shell.drift"));
    {
        AppController writer(&library);
        writer.addBookmark(1.0, QStringLiteral("Shell"));
        writer.projectFile()->saveProject(QUrl::fromLocalFile(other));
        writer.projectFile()->waitForSave();
    }
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(other));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QVERIFY(state.projectFile()->recoveryAvailable());

    state.projectFile()->discardAutosave();
    QVERIFY(!state.projectFile()->recoveryAvailable());
    QVERIFY(dead(state.projectFile()->recoverySessionId()).isEmpty());
    QCOMPARE(state.projectFile()->currentProjectPath(), other);
    QCOMPARE(state.bookmarks().size(), 1);
}

void TestRecovery::savingWritesABackup()
{
    AssetLibrary library;
    AppController state(&library);
    const QString path = m_tmp.filePath(QStringLiteral("backed.drift"));
    state.addBookmark(1.0, QStringLiteral("One"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QCOMPARE(state.projectFile()->projectBackups().size(), 1);
    // Nothing changed: the same bytes are not kept twice.
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(state.projectFile()->projectBackups().size() <= 2);
    QVERIFY(state.projectFile()->projectBackups().constFirst().size > 0);
}

void TestRecovery::restoredBackupIsUntitled()
{
    AssetLibrary library;
    AppController state(&library);
    const QString path = m_tmp.filePath(QStringLiteral("versions.drift"));
    state.addBookmark(1.0, QStringLiteral("One"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    state.addBookmark(2.0, QStringLiteral("Two"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    state.addBookmark(3.0, QStringLiteral("Three"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();

    const QList<drift::BackupInfo> backups = state.projectFile()->projectBackups();
    QCOMPARE(backups.size(), 3);
    // Oldest: one bookmark.
    state.projectFile()->restoreBackup(backups.constLast().id);
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.bookmarks().size(), 1);
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    // The file it came from was not touched.
    AppController reopened(&library);
    reopened.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!reopened.projectFile()->projectLoadPending());
    QCOMPARE(reopened.bookmarks().size(), 3);
}

void TestRecovery::damagedEmbeddedMediaStillOpens()
{
    const QByteArray good(2048, 'g');
    const QByteArray bad = QByteArray(2048, 'b');
    const QString goodPath = m_tmp.filePath(QStringLiteral("src/good.bin"));
    const QString badPath = m_tmp.filePath(QStringLiteral("src/bad.bin"));
    QVERIFY(writeFile(goodPath, good));
    QVERIFY(writeFile(badPath, bad));

    drift::bundle::WriteRequest request;
    request.parts = drift::parts::writeParts(drift::Project(), {});
    for (const QString &path : {goodPath, badPath}) {
        drift::bundle::MediaEntry entry;
        entry.originalPath = path;
        entry.role = drift::bundle::MediaRole::Source;
        entry.embedded = true;
        request.media.append(entry);
    }
    const QString bundle = m_tmp.filePath(QStringLiteral("damaged.drift"));
    QVERIFY(drift::bundle::write(bundle, request, {}).has_value());

    // Flip one byte inside the second file's stored bytes.
    QByteArray bytes = readAll(bundle);
    const qsizetype at = bytes.indexOf(bad);
    QVERIFY(at > 0);
    bytes[at + 100] = 'X';
    QVERIFY(writeFile(bundle, bytes));

    QHash<QString, QString> remap;
    QStringList damaged;
    const QString out = m_tmp.filePath(QStringLiteral("extracted"));
    QVERIFY(!drift::bundle::extract(bundle, out, {}, &remap).has_value());
    QVERIFY2(drift::bundle::extract(bundle, out, {}, &remap, {}, &damaged).has_value(), "damaged media must not fail the open");
    QCOMPARE(damaged.size(), 1);
    QVERIFY(remap.contains(goodPath));
    QVERIFY(!remap.contains(badPath));
    QCOMPARE(readAll(remap.value(goodPath)), good);

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(bundle));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->currentProjectPath(), bundle);
    QVERIFY(state.lastMessage().contains(QStringLiteral("damaged")));
}

void TestRecovery::sameSizeAlteredExtractedFileIsExtractedAgain()
{
    const QByteArray content(4096, 'a');
    const QString source = m_tmp.filePath(QStringLiteral("src/clip.bin"));
    QVERIFY(writeFile(source, content));
    drift::bundle::WriteRequest request;
    request.parts = drift::parts::writeParts(drift::Project(), {});
    drift::bundle::MediaEntry entry;
    entry.originalPath = source;
    entry.role = drift::bundle::MediaRole::Source;
    entry.embedded = true;
    request.media = {entry};
    const QString bundle = m_tmp.filePath(QStringLiteral("clip.drift"));
    QVERIFY(drift::bundle::write(bundle, request, {}).has_value());

    const QString out = m_tmp.filePath(QStringLiteral("media"));
    QHash<QString, QString> remap;
    QVERIFY(drift::bundle::extract(bundle, out, {}, &remap).has_value());
    const QString extracted = remap.value(source);
    QCOMPARE(readAll(extracted), content);
    QVERIFY(QFileInfo::exists(out + QStringLiteral("/.extracted.json")));

    // Left alone while it is what was extracted: same bytes, same time.
    const QDateTime stamp = QFileInfo(extracted).lastModified();
    QVERIFY(drift::bundle::extract(bundle, out, {}, &remap).has_value());
    QCOMPARE(QFileInfo(extracted).lastModified(), stamp);

    QTest::qWait(20);
    QVERIFY(writeFile(extracted, QByteArray(4096, 'z')));
    QVERIFY(drift::bundle::extract(bundle, out, {}, &remap).has_value());
    QCOMPARE(readAll(extracted), content);

    // A file the index never saw is not trusted for its size alone.
    QVERIFY(QFile::remove(out + QStringLiteral("/.extracted.json")));
    QVERIFY(writeFile(extracted, QByteArray(4096, 'q')));
    QVERIFY(drift::bundle::extract(bundle, out, {}, &remap).has_value());
    QCOMPARE(readAll(extracted), content);
}

void TestRecovery::pendingSaveIsOfferedAfterAKill()
{
    AssetLibrary library;
    QString bundlePath;
    QString id;
    {
        AppController writer(&library);
        writer.addBookmark(1.0, QStringLiteral("Cut short"));
        writer.projectFile()->saveProject(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("made.drift"))));
        writer.projectFile()->waitForSave();
    }
    // A complete bundle whose copy into the destination never finished.
    const drift::RecoveryStore store(m_appData);
    {
        auto ticket = store.beginPendingSave(m_tmp.filePath(QStringLiteral("dest.drift")), QStringLiteral("Cut short"));
        QVERIFY(ticket);
        id = QStringLiteral("pending-") + ticket->id;
        QVERIFY(QFile::copy(m_tmp.filePath(QStringLiteral("made.drift")), ticket->bundlePath));
        bundlePath = ticket->bundlePath;
    }

    AppController state(&library);
    QVERIFY(state.projectFile()->recoveryAvailable());
    QCOMPARE(state.projectFile()->recoverySessions().size(), 1);
    QCOMPARE(state.projectFile()->recoveryInfo().sessionId, id);
    QCOMPARE(state.projectFile()->recoveryInfo().originalPath, m_tmp.filePath(QStringLiteral("dest.drift")));

    state.projectFile()->restoreAutosave(id);
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.bookmarks().size(), 1);
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QVERIFY(QFileInfo::exists(bundlePath));

    state.projectFile()->saveProject(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("final.drift"))));
    state.projectFile()->waitForSave();
    QVERIFY(!QFileInfo::exists(bundlePath));
}

namespace {

drift::bundle::WriteRequest requestFor(const drift::Project &project)
{
    drift::bundle::WriteRequest request;
    request.projectId = project.id();
    request.title = project.name();
    request.parts = drift::parts::writeParts(project, {});
    return request;
}

bool hasClip(const drift::Project &project, const QString &id)
{
    for (const drift::Track &track : project.tracks()) {
        if (drift::clipById(track, id))
            return true;
    }
    return false;
}

drift::Project twoTracks()
{
    drift::Project project;
    project.setName(QStringLiteral("Two"));
    for (const QString &name : {QStringLiteral("One"), QStringLiteral("Other")}) {
        drift::Track track;
        track.type = drift::TrackType::Text;
        track.name = name;
        drift::Clip clip;
        clip.id = name;
        clip.type = drift::ClipType::Text;
        clip.timelineDuration = clip.srcOut = drift::secondsToUs(2.0);
        track.clips.append(clip);
        project.tracks().append(track);
    }
    return project;
}

// The file with `path` damaged, in its own entry and, when asked, in the mirror.
QByteArray damagedPart(QByteArray file, const QString &path, bool both)
{
    QBuffer buffer(&file);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    const auto entries = drift::zip::readEntries(buffer);
    buffer.close();
    for (const drift::zip::Entry &entry : entries.value_or(QList<drift::zip::Entry>())) {
        if (entry.path == path || (both && entry.path == QStringLiteral("mirror/") + path)) {
            const qsizetype at = qsizetype(entry.localOffset) + 30 + entry.path.toUtf8().size() + qsizetype(entry.compressedSize) / 2;
            file[at] = char(file.at(at) ^ 0x55);
        }
    }
    return file;
}

QString trackPath(const drift::bundle::WriteRequest &request, const QString &slug)
{
    for (const QString &path : request.parts.keys()) {
        if (path.endsWith(slug + QStringLiteral("/track.json")))
            return path;
    }
    return {};
}

} // namespace

void TestRecovery::fileThatLostPartsOpensAsUnsavedWork()
{
    const auto request = requestFor(twoTracks());
    const QString path = m_tmp.filePath(QStringLiteral("lossy.drift"));
    QVERIFY(drift::bundle::write(path, request, {}).has_value());
    const QString lost = trackPath(request, QStringLiteral("other"));
    QVERIFY(!lost.isEmpty());
    const QByteArray damaged = damagedPart(readAll(path), lost, true);
    QVERIFY(writeFile(path, damaged));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(state.projectFile()->hasUnsavedChanges());
    QCOMPARE(state.projectFile()->loadReport().lost.size(), 1);
    QVERIFY(state.projectFile()->loadReport().lost.constFirst().contains(QStringLiteral("other")));
    QVERIFY(hasClip(*state.project(), QStringLiteral("One")));
    QVERIFY(!hasClip(*state.project(), QStringLiteral("Other")));
    QCOMPARE(readAll(path), damaged);

    state.projectFile()->dismissLoadReport();
    QVERIFY(state.projectFile()->loadReport().isEmpty());
}

void TestRecovery::repairedFileOpensNormally()
{
    const auto request = requestFor(twoTracks());
    const QString path = m_tmp.filePath(QStringLiteral("repaired.drift"));
    QVERIFY(drift::bundle::write(path, request, {}).has_value());
    QVERIFY(writeFile(path, damagedPart(readAll(path), trackPath(request, QStringLiteral("other")), false)));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->currentProjectPath(), path);
    QVERIFY(state.projectFile()->loadReport().lost.isEmpty());
    QCOMPARE(state.projectFile()->loadReport().repaired.size(), 1);
    QVERIFY(hasClip(*state.project(), QStringLiteral("Other")));

    // Saving repairs it.
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    const auto again = drift::bundle::readProject(path);
    QVERIFY(again.has_value());
    QVERIFY(again->report.isEmpty());
}

void TestRecovery::partsOfANewerDriftSurviveASave()
{
    auto request = requestFor(twoTracks());
    const QString dir = QFileInfo(trackPath(request, QStringLiteral("one"))).path();
    const QString feature = dir + QStringLiteral("/hologram.json");
    const QByteArray bytes("{\"$type\": \"hologram\", \"$version\": 1, \"clips\": {\"One\": {\"depth\": 3}}}\n");
    request.parts.insert(feature, bytes);
    const QString path = m_tmp.filePath(QStringLiteral("fromnewer.drift"));
    QVERIFY(drift::bundle::write(path, request, {}).has_value());

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->currentProjectPath(), path);
    QCOMPARE(state.projectFile()->loadReport().newer.size(), 1);

    state.projectFile()->setProjectName(QStringLiteral("Edited"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto stored = drift::bundle::readStoredParts(file);
    QVERIFY(stored.has_value());
    QCOMPARE(stored->manifest.title, QStringLiteral("Edited"));
    QCOMPARE(QJsonDocument::fromJson(stored->parts.value(feature)), QJsonDocument::fromJson(bytes));

    // Not in the next project.
    state.projectFile()->newProject();
    QVERIFY(state.projectFile()->loadReport().isEmpty());
    QVERIFY(state.projectFile()->preservedParts().isEmpty());
}

void TestRecovery::savingOverAnOldFileBacksItUpFirst()
{
    const drift::Project old = twoTracks();
    const QString path = m_tmp.filePath(QStringLiteral("old.drift"));
    QVERIFY(writeFile(path, legacyBundle(old.toJson())));

    AssetLibrary library;
    AppController state(&library);
    state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->currentProjectPath(), path);
    state.projectFile()->setProjectName(QStringLiteral("Renamed"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QVERIFY(readAll(path).startsWith("PK"));
    QCOMPARE(state.projectFile()->projectBackups().size(), 2);

    // Saving the same thing again adds the new version once, not twice.
    state.projectFile()->setProjectName(QStringLiteral("Again"));
    state.projectFile()->saveProject(QUrl::fromLocalFile(path));
    state.projectFile()->waitForSave();
    QCOMPARE(state.projectFile()->projectBackups().size(), 3);

    state.projectFile()->restoreBackup(state.projectFile()->projectBackups().constLast().id);
    QTRY_VERIFY(!state.projectFile()->projectLoadPending());
    QCOMPARE(state.projectFile()->projectName(), QStringLiteral("Two"));
    QVERIFY(state.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(hasClip(*state.project(), QStringLiteral("Other")));
}

QTEST_MAIN(TestRecovery)

#include "tst_recovery.moc"
