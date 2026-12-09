#include "engine/packages/assets/StickerCatalog.h"
#include "engine/packages/effects/EffectTemplateCatalog.h"
#include "engine/packages/looks/LookCatalog.h"
#include "engine/packages/looks/LookImport.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

class TestPackageCatalogs : public QObject
{
    Q_OBJECT
private slots:
    void shippedEffectTemplatesLoad();
    void stickerPackManifest();
    void lookManifestAndRename();
};

void TestPackageCatalogs::shippedEffectTemplatesLoad()
{
    const QString root = QStringLiteral(DRIFT_TEST_EFFECT_TEMPLATES_DIR);
    const QStringList dirs = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QVERIFY(!dirs.isEmpty());

    reloadEffectTemplateCatalog({root});
    QCOMPARE(effectTemplateCatalog().size(), dirs.size());
    for (const EffectTemplateEntry &entry : effectTemplateCatalog()) {
        QVERIFY2(!entry.id.isEmpty(), "template without id");
        QVERIFY2(!entry.layers.isEmpty() || !entry.tracks.isEmpty(), qPrintable(entry.id));
    }
}

void TestPackageCatalogs::stickerPackManifest()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString pack = tmp.filePath(QStringLiteral("pack"));
    writeFile(pack + QStringLiteral("/a.png"), "png");
    writeFile(pack + QStringLiteral("/pack.json"), R"({
        "id": "demo", "name": "Demo", "license": "CC0", "order": 3, "futureKey": [1, 2],
        "categories": [{"id": "fun", "label": "Fun"}],
        "stickers": [
            {"id": "a", "file": "a.png", "label": "A", "category": "fun"},
            {"id": "gone", "file": "missing.png"}
        ]})");

    reloadStickerCatalog({tmp.path()});
    const auto &packs = stickerPacks();
    QCOMPARE(packs.size(), 1);
    QCOMPARE(packs.first().id, QStringLiteral("demo"));
    QCOMPARE(packs.first().order, 3);
    QCOMPARE(packs.first().categories.size(), 1);
    QCOMPARE(packs.first().stickers.size(), 1);
    QCOMPARE(packs.first().stickers.first().id, QStringLiteral("demo/a"));
    QCOMPARE(packs.first().stickers.first().category, QStringLiteral("fun"));
}

void TestPackageCatalogs::lookManifestAndRename()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    writeFile(tmp.filePath(QStringLiteral("warm_glow/look.cube")), "LUT_3D_SIZE 2\n");
    writeFile(tmp.filePath(QStringLiteral("warm_glow/look.json")),
              R"({"name": " Warm Glow ", "category": "Film", "description": "d", "order": 2, "extra": true})");
    writeFile(tmp.filePath(QStringLiteral("plain/look.cube")), "LUT_3D_SIZE 2\n");
    writeFile(tmp.filePath(QStringLiteral("plain/look.json")), "not json");

    drift::reloadLookCatalog({tmp.path()});
    const auto warm = drift::lookForId(QStringLiteral("warm_glow"));
    QVERIFY(warm.has_value());
    QCOMPARE(warm->label, QStringLiteral("Warm Glow"));
    QCOMPARE(warm->category, QStringLiteral("Film"));
    QCOMPARE(warm->description, QStringLiteral("d"));
    QCOMPARE(warm->order, 2);
    QVERIFY(drift::lookForId(QStringLiteral("plain")).has_value());

    // Only user-installed looks can be renamed, and the rename keeps keys it does not own.
    const QString id = QStringLiteral("user.keep");
    writeFile(tmp.filePath(id + QStringLiteral("/look.cube")), "LUT_3D_SIZE 2\n");
    writeFile(tmp.filePath(id + QStringLiteral("/look.json")), R"({"name": "Old", "extra": 7})");
    QVERIFY(drift::renameUserLook(id, QStringLiteral("New"), tmp.path()));
    QFile file(tmp.filePath(id + QStringLiteral("/look.json")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray text = file.readAll();
    QVERIFY2(text.contains("\"New\""), text.constData());
    QVERIFY2(text.contains("\"extra\""), text.constData());
}

QTEST_MAIN(TestPackageCatalogs)
#include "tst_packagecatalogs.moc"
