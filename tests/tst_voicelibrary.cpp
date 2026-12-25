#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include "app/jobs/audio/VoiceLibrary.h"

class TestVoiceLibrary : public QObject
{
    Q_OBJECT

private slots:
    // voice.json as QJsonDocument(...).toJson(Indented) wrote it.
    void loadsLegacyMetaAndKeepsItsKeysOnRename()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
        QCoreApplication::setApplicationName(QStringLiteral("DriftTestVoices"));
        QDir voices(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("voices"));
        voices.removeRecursively();
        QVERIFY(QDir().mkpath(voices.filePath("abc")));
        QFile flac(voices.filePath("abc/reference.flac"));
        QVERIFY(flac.open(QIODevice::WriteOnly));
        flac.close();
        QFile meta(voices.filePath("abc/voice.json"));
        QVERIFY(meta.open(QIODevice::WriteOnly));
        meta.write("{\n    \"created\": \"2026-04-01T08:00:00Z\",\n    \"modelId\": \"tts.chatterbox-multilingual\",\n"
                   "    \"modelVersion\": \"1.0\",\n    \"name\": \"Anna\",\n    \"source\": \"mic\",\n    \"extra\": 1\n}\n");
        meta.close();

        VoiceLibrary library(nullptr, nullptr);
        QCOMPARE(library.rowCount(), 2);
        QCOMPARE(library.nameFor("abc"), QStringLiteral("Anna"));
        const QModelIndex row = library.index(library.indexOfId("abc"));
        QCOMPARE(library.data(row, VoiceLibrary::SourceRole).toString(), QStringLiteral("mic"));
        QCOMPARE(library.data(row, VoiceLibrary::CreatedRole).toDateTime(),
                 QDateTime(QDate(2026, 4, 1), QTime(8, 0), QTimeZone::UTC));

        library.rename("abc", "  Bea ");
        QVERIFY(meta.open(QIODevice::ReadOnly));
        const QJsonObject saved = QJsonDocument::fromJson(meta.readAll()).object();
        QCOMPARE(saved.value("name").toString(), QStringLiteral("Bea"));
        QCOMPARE(saved.value("source").toString(), QStringLiteral("mic"));
        QCOMPARE(saved.value("created").toString(), QStringLiteral("2026-04-01T08:00:00Z"));
        QCOMPARE(saved.value("modelId").toString(), QStringLiteral("tts.chatterbox-multilingual"));
        QCOMPARE(saved.value("modelVersion").toString(), QStringLiteral("1.0"));
        voices.removeRecursively();
    }
};

QTEST_MAIN(TestVoiceLibrary)
#include "tst_voicelibrary.moc"
