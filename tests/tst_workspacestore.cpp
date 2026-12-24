#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

#include "app/editor/WorkspaceStore.h"

#include <algorithm>

class WorkspaceStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void builtinPresetInventory();
    void roundTripAndOverride();
    void rejectsDuplicatePanels();
    void acceptsTabPanelTypes();
    void sizesAreNormalizedAndSplitCollapses();
    void setSizesIsQuiet();
    void duplicateAndRemove();
    void migratesOldFractions();
    void colorPresetHasGradingPanels();
    void subtitlesPresetHasSubtitlePanels();
    void migratesCutTrimToSourceLab();
    void migratesSourceLabBinOverride();
    void findsWorkspaceWithPanel();
    void loadsSavedListInTodaysFormat();
    void dropsSavedSceneMakerOverrideOnce();

private:
    QString m_org;
    QString m_app;
};

namespace {

QVariantMap slot(const QString &type)
{
    return {{"panels", QVariantList{QVariantMap{{"type", type}}}}, {"active", 0}};
}

QVariantMap workspaceWith(const QVariantMap &root, const QString &id = {})
{
    return {{"id", id},
            {"name", "Test"},
            {"windows", QVariantList{QVariantMap{{"id", "main"}, {"root", root}}}}};
}

QVariantMap mainRoot(const QVariantMap &ws)
{
    return ws.value("windows").toList().first().toMap().value("root").toMap();
}

void collectPanelTypes(const QVariantMap &node, QStringList &out)
{
    for (const QVariant &child : node.value("children").toList())
        collectPanelTypes(child.toMap(), out);
    for (const QVariant &panel : node.value("panels").toList())
        out << panel.toMap().value("type").toString();
}

} // namespace

void WorkspaceStoreTest::init()
{
    m_org = QCoreApplication::organizationName();
    m_app = QCoreApplication::applicationName();
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("DriftTest"));
    QSettings().remove(QStringLiteral("ui"));
}

void WorkspaceStoreTest::cleanup()
{
    QSettings().remove(QStringLiteral("ui"));
    QCoreApplication::setOrganizationName(m_org);
    QCoreApplication::setApplicationName(m_app);
}

void WorkspaceStoreTest::builtinPresetInventory()
{
    struct Source
    {
        QString id;
        int order;
    };
    QList<Source> sources;
    QStringList sourceIds;
    const QStringList paths = QString::fromUtf8(DRIFT_TEST_WORKSPACE_FILES).split('|', Qt::SkipEmptyParts);
    QVERIFY(!paths.isEmpty());
    for (const QString &path : paths) {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(path));
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        const QString id = obj.value("id").toString();
        QVERIFY2(!id.isEmpty(), qPrintable(path));
        sources.append({id, obj.value("order").toInt(0)});
        sourceIds << id;
    }
    QCOMPARE(QSet<QString>(sourceIds.begin(), sourceIds.end()).size(), sourceIds.size());
    std::sort(sources.begin(), sources.end(), [](const Source &a, const Source &b) {
        return a.order != b.order ? a.order < b.order : a.id < b.id;
    });
    QStringList expected;
    for (const Source &src : sources)
        expected << src.id;

    QStringList embedded;
    for (const QString &name : QDir(QStringLiteral(":/workspaces")).entryList({QStringLiteral("*.json")})) {
        QFile file(QStringLiteral(":/workspaces/") + name);
        QVERIFY(file.open(QIODevice::ReadOnly));
        embedded << QJsonDocument::fromJson(file.readAll()).object().value("id").toString();
    }
    QStringList embeddedSorted = embedded;
    QStringList expectedSorted = expected;
    embeddedSorted.sort();
    expectedSorted.sort();
    QCOMPARE(embeddedSorted, expectedSorted);

    WorkspaceStore store;
    QStringList loaded;
    for (const QVariant &v : store.workspaces()) {
        const QVariantMap ws = v.toMap();
        QVERIFY2(ws.value("builtin").toBool(), qPrintable(ws.value("id").toString()));
        QCOMPARE(store.validate(ws), QString());
        loaded << ws.value("id").toString();
    }
    QCOMPARE(loaded, expected);
    QCOMPARE(QSet<QString>(loaded.begin(), loaded.end()).size(), loaded.size());
    QCOMPARE(store.activeId(), QStringLiteral("edit"));
    QCOMPARE(loaded.first(), QStringLiteral("edit"));
}

void WorkspaceStoreTest::roundTripAndOverride()
{
    WorkspaceStore store;
    QSignalSpy edited(&store, &WorkspaceStore::activeWorkspaceEdited);
    QVariantMap ws = store.workspace("edit");
    ws["name"] = "Mine";
    QCOMPARE(store.saveWorkspace(ws), QString());
    QCOMPARE(edited.count(), 1);

    WorkspaceStore reloaded;
    const QVariantMap again = reloaded.workspace("edit");
    QCOMPARE(again.value("name").toString(), QStringLiteral("Mine"));
    QVERIFY(again.value("modified").toBool());
    QVERIFY(again.value("builtin").toBool());
    QCOMPARE(reloaded.workspaces().size(), 15);

    reloaded.resetPreset("edit");
    QCOMPARE(reloaded.workspace("edit").value("name").toString(), QStringLiteral("Edit"));
}

void WorkspaceStoreTest::rejectsDuplicatePanels()
{
    WorkspaceStore store;
    const QVariantMap root{{"split", "h"},
                           {"children", QVariantList{slot("preview"), slot("preview")}}};
    QVERIFY(!store.saveWorkspace(workspaceWith(root)).isEmpty());
    QVERIFY(!store.saveWorkspace(workspaceWith(slot("bogus"))).isEmpty());
    QCOMPARE(store.workspaces().size(), 15);
}

void WorkspaceStoreTest::acceptsTabPanelTypes()
{
    WorkspaceStore store;
    const QVariantMap ok{{"split", "h"},
                         {"children", QVariantList{slot("assets.effects"), slot("properties.transform"),
                                                   slot("assets")}}};
    QCOMPARE(store.validate(workspaceWith(ok)), QString());
    const QVariantMap dup{{"split", "h"},
                          {"children", QVariantList{slot("assets.effects"), slot("assets.effects")}}};
    QVERIFY(!store.validate(workspaceWith(dup)).isEmpty());
    QVERIFY(!store.validate(workspaceWith(slot("assets.nope"))).isEmpty());

    int tabTypes = 0;
    for (const QVariant &v : store.panelTypes()) {
        const QVariantMap t = v.toMap();
        if (t.value("group").toString() == "panel")
            continue;
        ++tabTypes;
        QVERIFY(t.value("type").toString().startsWith(t.value("group").toString() + "."));
        QVERIFY(!t.value("tab").toString().isEmpty());
    }
    QCOMPARE(tabTypes, 34);
}

void WorkspaceStoreTest::sizesAreNormalizedAndSplitCollapses()
{
    WorkspaceStore store;
    const QVariantMap root{{"split", "h"},
                           {"children", QVariantList{slot("preview"), slot("timeline")}},
                           {"sizes", QVariantList{1.0}}};
    QCOMPARE(store.saveWorkspace(workspaceWith(root, "custom-x")), QString());
    const QVariantList sizes = mainRoot(store.workspace("custom-x")).value("sizes").toList();
    QCOMPARE(sizes.size(), 2);
    QCOMPARE(sizes.at(0).toDouble(), 0.5);

    const QVariantMap single{{"split", "v"}, {"children", QVariantList{slot("preview")}}};
    QCOMPARE(store.saveWorkspace(workspaceWith(single, "custom-y")), QString());
    QVERIFY(mainRoot(store.workspace("custom-y")).contains("panels"));
}

void WorkspaceStoreTest::setSizesIsQuiet()
{
    WorkspaceStore store;
    QSignalSpy edited(&store, &WorkspaceStore::activeWorkspaceEdited);
    QSignalSpy changed(&store, &WorkspaceStore::workspacesChanged);
    store.setSizes("edit", "main", {0}, {1.0, 2.0, 1.0});
    QCOMPARE(edited.count(), 0);
    QCOMPARE(changed.count(), 0);

    WorkspaceStore reloaded;
    const QVariantMap row = mainRoot(reloaded.workspace("edit")).value("children").toList().first().toMap();
    QCOMPARE(row.value("sizes").toList().at(1).toDouble(), 0.5);
    QVERIFY(reloaded.workspace("edit").value("modified").toBool());
}

void WorkspaceStoreTest::duplicateAndRemove()
{
    WorkspaceStore store;
    const QString id = store.duplicate("edit");
    QVERIFY(!id.isEmpty());
    QVERIFY(!store.workspace(id).value("builtin").toBool());
    QVERIFY(!store.remove("edit"));
    store.setActiveId(id);
    QCOMPARE(store.activeId(), id);
    QVERIFY(store.remove(id));
    QCOMPARE(store.activeId(), QStringLiteral("edit"));
}

void WorkspaceStoreTest::migratesOldFractions()
{
    QSettings settings;
    settings.setValue("ui/layout/landscape/assets", 0.2);
    settings.setValue("ui/layout/landscape/properties", 0.3);
    settings.setValue("ui/layout/landscape/editorRow", 0.6);
    settings.setValue("ui/layout/portrait/preview", 0.3);

    WorkspaceStore store;
    const QVariantMap root = mainRoot(store.workspace("edit"));
    QCOMPARE(root.value("sizes").toList().at(0).toDouble(), 0.6);
    const QVariantList row = root.value("children").toList().first().toMap().value("sizes").toList();
    QCOMPARE(row.at(0).toDouble(), 0.2);
    QCOMPARE(row.at(2).toDouble(), 0.3);
    QVERIFY(store.workspace("edit").value("modified").toBool());

    const QVariantMap portrait = mainRoot(store.workspace("edit-portrait"));
    QCOMPARE(portrait.value("sizes").toList().at(1).toDouble(), 0.3);
    QVERIFY(settings.contains("ui/workspaces/list"));
    QVERIFY(settings.contains("ui/layout/landscape/assets"));
}

void WorkspaceStoreTest::colorPresetHasGradingPanels()
{
    WorkspaceStore store;
    QStringList types;
    collectPanelTypes(mainRoot(store.workspace("color")), types);
    QVERIFY(types.contains("color"));
    QVERIFY(types.contains("looks"));
    QVERIFY(types.contains("scopes"));
}

void WorkspaceStoreTest::subtitlesPresetHasSubtitlePanels()
{
    WorkspaceStore store;
    QStringList types;
    collectPanelTypes(mainRoot(store.workspace("subtitles")), types);
    for (const char *type : {"subtitles", "subtitleLane", "subtitleText", "subtitleTiming", "timeline"})
        QVERIFY2(types.contains(QLatin1String(type)), type);

    QStringList known;
    for (const QVariant &v : store.panelTypes())
        known << v.toMap().value("type").toString();
    for (const QString &type : types)
        QVERIFY2(known.contains(type), qPrintable(type));
}

void WorkspaceStoreTest::migratesCutTrimToSourceLab()
{
    const QJsonArray list{QJsonObject::fromVariantMap(workspaceWith(slot("preview"), "cut-trim"))};
    QSettings().setValue("ui/workspaces/list",
                         QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)));
    QSettings().setValue("ui/workspaces/active", "cut-trim");

    WorkspaceStore store;
    for (const QVariant &v : store.workspaces())
        QVERIFY(v.toMap().value("id").toString() != QLatin1String("cut-trim"));
    QCOMPARE(store.activeId(), QStringLiteral("source-lab"));
    QCOMPARE(QSettings().value("ui/workspaces/active").toString(), QStringLiteral("source-lab"));
    QVERIFY(QSettings().value("ui/workspaces/migratedSourceLab").toBool());
    QCOMPARE(store.workspaces().size(), 15);

    const QVariantMap preset = store.workspace("source-lab");
    QCOMPARE(preset.value("name").toString(), QStringLiteral("Source Lab"));
    QVERIFY(preset.value("builtin").toBool());
}

void WorkspaceStoreTest::migratesSourceLabBinOverride()
{
    const QJsonArray list{QJsonObject::fromVariantMap(workspaceWith(slot("assets.media"), "source-lab"))};
    QSettings().setValue("ui/workspaces/list",
                         QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)));

    WorkspaceStore store;
    QVERIFY(QSettings().value("ui/workspaces/migratedSourceLabBin").toBool());
    const QVariantMap ws = store.workspace("source-lab");
    QVERIFY(!ws.value("modified").toBool());
    QVERIFY(ws.value("builtin").toBool());
}

void WorkspaceStoreTest::findsWorkspaceWithPanel()
{
    WorkspaceStore store;
    QCOMPARE(store.workspaceWithPanel("preview"), store.activeId());
    QCOMPARE(store.workspaceWithPanel("color"), QStringLiteral("color"));
    QVERIFY(store.workspaceWithPanel("no-such-panel").isEmpty());

    QVERIFY(store.saveWorkspace(workspaceWith(slot("sourceViewer"), "custom-1")).isEmpty());
    QCOMPARE(store.workspaceWithPanel("sourceViewer"), QStringLiteral("custom-1"));
    store.setActiveId(QStringLiteral("custom-1"));
    QCOMPARE(store.workspaceWithPanel("sourceViewer"), QStringLiteral("custom-1"));
}

void WorkspaceStoreTest::dropsSavedSceneMakerOverrideOnce()
{
    QVariantMap override = workspaceWith(slot("proceduralEditor"), "procedural");
    override.insert("modified", true);
    const QJsonArray list{QJsonObject::fromVariantMap(override)};
    const QString saved = QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
    QSettings().setValue("ui/workspaces/list", saved);
    {
        const WorkspaceStore store;
        QVERIFY(QSettings().value("ui/workspaces/migratedSceneGraph").toBool());
        QVERIFY(!store.workspace("procedural").value("modified").toBool());
    }

    // A layout customised afterwards stays.
    QSettings().setValue("ui/workspaces/list", saved);
    const WorkspaceStore store;
    QVERIFY(store.workspace("procedural").value("modified").toBool());
}

// The list as the old code persisted it: QJsonDocument::Compact of QJsonObject::fromVariantMap, so
// keys are sorted and a null root and unknown keys can be present.
void WorkspaceStoreTest::loadsSavedListInTodaysFormat()
{
    QSettings().setValue("ui/workspaces/migratedSourceLab", true);
    QSettings().setValue("ui/workspaces/migratedSourceLabBin", true);
    QSettings().setValue("ui/workspaces/migratedSceneGraph", true);
    QSettings().setValue(
        "ui/workspaces/list",
        QStringLiteral(
            R"([{"builtin":false,"future":1,"id":"custom-7","name":"Mine","windows":[)"
            R"({"id":"main","root":{"active":1,"children":[)"
            R"({"active":0,"panels":[{"type":"assets","tab":"media","extra":true}]},)"
            R"({"active":0,"panels":[{"type":"preview"}]}],"sizes":[0.25,0.75],"split":"h"}},)"
            R"({"fullscreen":true,"geometry":[10,20,640,480],"id":"w2","root":{"active":0,"panels":[{"type":"timeline"}]},)"
            R"("screen":"DP-1","title":"Second"}]},)"
            R"({"builtin":true,"id":"edit","modified":true,"name":"Mine too","order":0,"portraitAlternative":"edit-portrait",)"
            R"("windows":[{"id":"main","root":{"active":0,"panels":[{"type":"preview"}]}}]}])"));

    WorkspaceStore store;
    const QVariantMap ws = store.workspace("custom-7");
    QCOMPARE(ws.value("name").toString(), QStringLiteral("Mine"));
    QVERIFY(!ws.value("builtin").toBool());
    const QVariantList windows = ws.value("windows").toList();
    QCOMPARE(windows.size(), 2);
    const QVariantMap root = windows.at(0).toMap().value("root").toMap();
    QCOMPARE(root.value("split").toString(), QStringLiteral("h"));
    QCOMPARE(root.value("sizes").toList().at(1).toDouble(), 0.75);
    QCOMPARE(root.value("children").toList().first().toMap().value("panels").toList().first().toMap().value("tab").toString(),
             QStringLiteral("media"));
    const QVariantMap second = windows.at(1).toMap();
    QCOMPARE(second.value("title").toString(), QStringLiteral("Second"));
    QCOMPARE(second.value("screen").toString(), QStringLiteral("DP-1"));
    QCOMPARE(second.value("geometry").toList().at(2).toInt(), 640);
    QVERIFY(second.value("fullscreen").toBool());

    const QVariantMap edit = store.workspace("edit");
    QCOMPARE(edit.value("name").toString(), QStringLiteral("Mine too"));
    QVERIFY(edit.value("builtin").toBool());
    QVERIFY(edit.value("modified").toBool());
    QCOMPARE(edit.value("portraitAlternative").toString(), QStringLiteral("edit-portrait"));
    QCOMPARE(store.workspace("no-such").value("id").toString(), QString());

    store.setWindowGeometry("custom-7", "w2", QRect(1, 2, 300, 200), "HDMI-1");
    store.setSizes("custom-7", "main", {}, {1.0, 1.0});
    store.rename("custom-7", "Renamed");

    const QJsonArray saved =
        QJsonDocument::fromJson(QSettings().value("ui/workspaces/list").toString().toUtf8()).array();
    QCOMPARE(saved.size(), 2);
    const QJsonObject custom = saved.at(0).toObject();
    QCOMPARE(custom.value("name").toString(), QStringLiteral("Renamed"));
    QVERIFY(!custom.contains("modified"));
    const QJsonArray savedWindows = custom.value("windows").toArray();
    QCOMPARE(savedWindows.at(0).toObject().value("root").toObject().value("sizes").toArray().at(1).toDouble(), 0.5);
    const QJsonObject savedSecond = savedWindows.at(1).toObject();
    QCOMPARE(savedSecond.value("geometry").toArray().at(3).toInt(), 200);
    QCOMPARE(savedSecond.value("screen").toString(), QStringLiteral("HDMI-1"));
    QCOMPARE(savedSecond.value("title").toString(), QStringLiteral("Second"));
    QVERIFY(savedSecond.value("fullscreen").toBool());

    WorkspaceStore reloaded;
    QCOMPARE(reloaded.workspace("custom-7").value("name").toString(), QStringLiteral("Renamed"));
}

QTEST_MAIN(WorkspaceStoreTest)
#include "tst_workspacestore.moc"
