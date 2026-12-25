#include <QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "app/crash/CrashStore.h"
#include "core/animation/EasingPresetStore.h"
#include "core/effects/EffectStackStore.h"
#include "core/text/TextPresetStore.h"

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QJsonObject readObject(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

} // namespace

class TestPresetStores : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_org = QCoreApplication::organizationName();
        m_app = QCoreApplication::applicationName();
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
        QCoreApplication::setApplicationName(QStringLiteral("DriftTestPresetStores"));
    }

    void cleanup()
    {
        QCoreApplication::setOrganizationName(m_org);
        QCoreApplication::setApplicationName(m_app);
    }

    // The file as QJsonDocument(...).toJson(Indented) wrote it: keys sorted, four-space indent.
    void textPresetsLoadLegacyFile()
    {
        drift::TextStyle style;
        style.fontFamily = QStringLiteral("Archivo Black");
        style.pixelSize = 77;
        const QJsonObject entry{
            {"id", "user:legacy"},
            {"label", "Neon"},
            {"sampleText", "Hello"},
            {"style", drift::textStyleToJson(style)},
            {"effects", QJsonArray{QJsonObject{{"id", "glow"}, {"params", QJsonObject{{"radius", 4.5}, {"mode", "soft"}}}}}},
        };
        QJsonObject extra = entry;
        extra.insert("category", "text");
        const QJsonObject root{{"version", 3}, {"future", true}, {"presets", QJsonArray{entry, extra}}};
        const QString path = drift::TextPresetStore::storePath();
        writeFile(path, QJsonDocument(root).toJson(QJsonDocument::Indented));

        drift::TextPresetStore &store = drift::TextPresetStore::instance();
        store.reload();
        const QList<drift::TextPreset> presets = store.presets();
        QCOMPARE(presets.size(), 2);
        QCOMPARE(presets.at(0).id, QStringLiteral("user:legacy"));
        QCOMPARE(presets.at(0).label, QStringLiteral("Neon"));
        QCOMPARE(presets.at(0).sampleText, QStringLiteral("Hello"));
        QCOMPARE(presets.at(0).style.pixelSize, 77);
        QCOMPARE(presets.at(0).style.fontFamily, QStringLiteral("Archivo Black"));
        QCOMPARE(presets.at(0).effects.size(), 1);
        QCOMPARE(presets.at(0).effects.at(0).id, QStringLiteral("glow"));
        QCOMPARE(presets.at(0).effects.at(0).params.value("radius").toDouble(), 4.5);
        QCOMPARE(presets.at(0).effects.at(0).params.value("mode").toString(), QStringLiteral("soft"));

        QVERIFY(store.rename(QStringLiteral("user:legacy"), QStringLiteral("Renamed")));
        const QJsonObject saved = readObject(path);
        QCOMPARE(saved.value("version").toInt(), 3);
        const QJsonObject first = saved.value("presets").toArray().first().toObject();
        QStringList keys = first.keys();
        keys.sort();
        QCOMPARE(keys, (QStringList{"effects", "id", "label", "sampleText", "style"}));
        QCOMPARE(first.value("label").toString(), QStringLiteral("Renamed"));

        store.reload();
        const QList<drift::TextPreset> again = store.presets();
        QCOMPARE(again.size(), 2);
        QCOMPARE(again.at(0).style.pixelSize, 77);
        QCOMPARE(again.at(0).effects.at(0).params.value("radius").toDouble(), 4.5);
        QFile::remove(path);
        store.reload();
    }

    void textPresetImportReadsExportShape()
    {
        drift::TextStyle style;
        style.pixelSize = 66;
        const QJsonObject exported{{"id", "user:other"}, {"label", "Shared"}, {"sampleText", "Hi"},
                                   {"style", drift::textStyleToJson(style)}};
        QTemporaryDir dir;
        const QString file = dir.filePath("shared.json");
        writeFile(file, QJsonDocument(exported).toJson(QJsonDocument::Indented));
        writeFile(file + ".bad", QJsonDocument(QJsonObject{{"label", "No style"}}).toJson());

        drift::TextPresetStore &store = drift::TextPresetStore::instance();
        QFile::remove(drift::TextPresetStore::storePath());
        store.reload();
        const QString id = store.importFromFile(file);
        QVERIFY(drift::isUserTextPresetId(id));
        QVERIFY(id != QStringLiteral("user:other"));
        QCOMPARE(store.presetForId(id)->style.pixelSize, 66);
        QVERIFY(store.importFromFile(file + ".bad").isEmpty());
        QFile::remove(drift::TextPresetStore::storePath());
        store.reload();
    }

    void effectStacksLoadLegacyFile()
    {
        drift::EffectStackPreset stack;
        stack.id = QStringLiteral("user:legacy");
        stack.label = QStringLiteral("Dreamy");
        stack.sourceDurationUs = 4000000;
        drift::Effect effect;
        effect.name = QStringLiteral("gblur");
        effect.parameters.insert(QStringLiteral("sigma"), 6.5);
        stack.effects.append(effect);
        const QJsonObject root{{"version", 1}, {"future", 2},
                               {"presets", QJsonArray{drift::effectStackToJson(stack)}}};
        const QString path = drift::EffectStackStore::storePath();
        writeFile(path, QJsonDocument(root).toJson(QJsonDocument::Indented));

        drift::EffectStackStore &store = drift::EffectStackStore::instance();
        store.reload();
        QCOMPARE(store.presets().size(), 1);
        const drift::EffectStackPreset loaded = store.presets().first();
        QCOMPARE(loaded.id, QStringLiteral("user:legacy"));
        QCOMPARE(loaded.label, QStringLiteral("Dreamy"));
        QCOMPARE(loaded.sourceDurationUs, drift::TimeUs(4000000));
        QCOMPARE(loaded.effects.size(), 1);
        QCOMPARE(loaded.effects.first().name, QStringLiteral("gblur"));
        QCOMPARE(loaded.effects.first().parameters.value("sigma").toDouble(), 6.5);
        QVERIFY(loaded.audioEffects.isEmpty());

        QVERIFY(store.rename(QStringLiteral("user:legacy"), QStringLiteral("Renamed")));
        const QJsonObject first = readObject(path).value("presets").toArray().first().toObject();
        QCOMPARE(first.value("drift").toString(), QStringLiteral("effectStack"));
        QCOMPARE(first.value("version").toInt(), 1);
        QCOMPARE(first.value("label").toString(), QStringLiteral("Renamed"));
        QCOMPARE(first.value("sourceDurationUs").toDouble(), 4000000.0);
        QVERIFY(first.value("audioEffects").isArray());

        const QString exportPath = QFileInfo(path).absolutePath() + "/export.drifteffects";
        QVERIFY(store.exportToFile(QStringLiteral("user:legacy"), exportPath));
        QVERIFY(!readObject(exportPath).contains("id"));
        QFile::remove(path);
        QFile::remove(exportPath);
        store.reload();
    }

    void easingPresetsLoadLegacyFile()
    {
        const QJsonObject root{
            {"version", 1},
            {"presets", QJsonArray{QJsonObject{{"id", "user:snap"}, {"label", "Snap"},
                                               {"spec", QJsonObject{{"kind", "bezier"}, {"x1", 0.1}, {"y1", 0.2},
                                                                    {"x2", 0.9}, {"y2", 1.0}}}},
                                   QJsonObject{{"id", "builtin:x"}, {"label", "Not user"}, {"spec", QJsonObject{}}}}},
        };
        const QString path = drift::EasingPresetStore::storePath();
        writeFile(path, QJsonDocument(root).toJson(QJsonDocument::Indented));

        drift::EasingPresetStore &store = drift::EasingPresetStore::instance();
        store.reload();
        QCOMPARE(store.all().size(), 1);
        const drift::UserEasingPreset preset = store.all().first();
        QCOMPARE(preset.id, QStringLiteral("user:snap"));
        QCOMPARE(preset.label, QStringLiteral("Snap"));
        QCOMPARE(preset.spec.kind, drift::EasingSpec::Kind::Bezier);
        QCOMPARE(preset.spec.x1, 0.1);
        QCOMPARE(preset.spec.y2, 1.0);

        QVERIFY(store.rename(QStringLiteral("user:snap"), QStringLiteral("Renamed")));
        const QJsonObject saved = readObject(path);
        QCOMPARE(saved.value("version").toInt(), 1);
        const QJsonObject first = saved.value("presets").toArray().first().toObject();
        QCOMPARE(first.value("label").toString(), QStringLiteral("Renamed"));
        QCOMPARE(first.value("spec").toObject().value("kind").toString(), QStringLiteral("bezier"));
        QCOMPARE(first.value("spec").toObject().value("x2").toDouble(), 0.9);
        QFile::remove(path);
        store.reload();
    }

    void crashStoreReadsHandlerOutput()
    {
        QTemporaryDir root;
        const QString dir = root.filePath("crashes/abc");
        writeFile(dir + "/crash.json",
                  "{\"code\":\"0xB\",\"module\":\"drift\",\"modulePath\":\"/opt/drift\",\"moduleVersion\":\"\","
                  "\"offset\":\"0x1F\",\"crashedAt\":\"2026-05-01T10:20:30Z\",\"uptimeSeconds\":42,"
                  "\"threadId\":7,\"appVersion\":\"1.2.3\"}");

        const drift::crash::CrashInfo info = drift::crash::readCrashInfo(dir);
        QVERIFY(info.valid());
        QCOMPARE(info.id, QStringLiteral("abc"));
        QCOMPARE(info.code, QStringLiteral("0xB"));
        QCOMPARE(info.module, QStringLiteral("drift"));
        QCOMPARE(info.modulePath, QStringLiteral("/opt/drift"));
        QCOMPARE(info.offset, QStringLiteral("0x1F"));
        QCOMPARE(info.appVersion, QStringLiteral("1.2.3"));
        QCOMPARE(info.crashedAt, QDateTime(QDate(2026, 5, 1), QTime(10, 20, 30), QTimeZone::UTC));
        QCOMPARE(info.uptimeSeconds, 42);

        writeFile(root.filePath("crashes/broken/crash.json"), "{\"code\":");
        QVERIFY(!drift::crash::readCrashInfo(root.filePath("crashes/broken")).valid());
    }

    void crashStoreUploadState()
    {
        QTemporaryDir root;
        const QString dir = root.filePath("crashes/abc");
        writeFile(dir + "/crash.json", "{\"code\":\"0xB\",\"crashedAt\":\"2026-05-01T10:20:30Z\"}");
        writeFile(dir + "/upload.json", "{\"attempts\":2}");

        const drift::crash::CrashStore store(root.path());
        const drift::crash::CrashInfo info = drift::crash::readCrashInfo(dir);
        const QDateTime now(QDate(2026, 5, 2), QTime(0, 0), QTimeZone::UTC);
        QCOMPARE(store.attempts(info), 2);
        QCOMPARE(store.pendingUploads(now).size(), 1);

        store.recordAttempt(info);
        QCOMPARE(store.attempts(info), 3);
        QCOMPARE(readObject(dir + "/upload.json").value("attempts").toInt(), 3);

        store.markDone(info);
        QVERIFY(readObject(dir + "/upload.json").value("done").toBool());
        QCOMPARE(readObject(dir + "/upload.json").value("attempts").toInt(), 3);
        QVERIFY(store.pendingUploads(now).isEmpty());
    }

private:
    QString m_org;
    QString m_app;
};

QTEST_MAIN(TestPresetStores)
#include "tst_presetstores.moc"
