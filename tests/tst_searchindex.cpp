#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "app/editor/SearchIndex.h"

namespace {

const char kSmallIndex[] = R"({
  "entries": [
    {"id": "op", "target": "panel:properties.transform#transform-opacity", "context": "TransformInspector",
     "source": "Opacity", "keywords": "transparency alpha fade", "needs": ["transformable"]},
    {"id": "fx", "target": "panel:assets.effects", "context": "AssetsPanel",
     "source": "Effects library", "keywords": "", "needs": []}
  ],
  "settingsPages": [
    {"id": "audio", "context": "SettingsPane", "source": "Audio", "keywords": "sound speakers"}
  ],
  "propertiesTabs": [
    {"id": "transform", "context": "PropertiesPanel", "source": "Transform", "needs": ["transformable"]}
  ]
})";

int rowOf(const SearchIndex &index, const QString &target)
{
    for (int i = 0; i < index.rowCount(); ++i) {
        if (index.data(index.index(i, 0), SearchIndex::TargetRole).toString() == target)
            return i;
    }
    return -1;
}

} // namespace

// Stands in for the editor's ClipView: SearchIndex reads the selected clip's fields by name.
struct FakeClipView
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind)
    Q_PROPERTY(QStringList caps MEMBER caps)
public:
    QString kind;
    QStringList caps;
};

class SearchIndexTest : public QObject
{
    Q_OBJECT

private slots:
    void scoreOrdering();
    void multiWordMatchesAcrossLabelAndSub();
    void jsonRowsAndTargets();
    void enabledFollowsSelection();
    void enabledRoleDoesNotShadowItemEnabled();
    void activateNavigatesOnlyWhenEnabled();
    void realIndexParses();
    void askRowRules();
    void askModeSuggestions();
};

void SearchIndexTest::scoreOrdering()
{
    const int exact = SearchIndex::score(QStringLiteral("zoom"), QStringLiteral("zoom"));
    const int prefix = SearchIndex::score(QStringLiteral("zoom in"), QStringLiteral("zoom"));
    const int wordStart = SearchIndex::score(QStringLiteral("fade zoom"), QStringLiteral("zoom"));
    const int substring = SearchIndex::score(QStringLiteral("xzoom"), QStringLiteral("zoom"));
    const int fuzzy = SearchIndex::score(QStringLiteral("zxbxo"), QStringLiteral("zo"));
    const int none = SearchIndex::score(QStringLiteral("abc"), QStringLiteral("zq"));

    QCOMPARE(exact, 1000);
    QCOMPARE(prefix, 800 - 7);
    QCOMPARE(wordStart, 600 - 5);
    QCOMPARE(substring, 400 - 1);
    QCOMPARE(fuzzy, 200 - 3 * 5);
    QCOMPARE(none, -1);
    QVERIFY(exact > prefix);
    QVERIFY(prefix > wordStart);
    QVERIFY(wordStart > substring);
    QVERIFY(substring > fuzzy);
    QVERIFY(fuzzy > none);
}

void SearchIndexTest::multiWordMatchesAcrossLabelAndSub()
{
    SearchIndex index;
    index.loadStaticJson(kSmallIndex);
    index.rebuild();
    index.setQuery(QStringLiteral("opacity transform"));
    QVERIFY(rowOf(index, QStringLiteral("panel:properties.transform#transform-opacity")) >= 0);
}

void SearchIndexTest::jsonRowsAndTargets()
{
    SearchIndex index;
    index.loadStaticJson(kSmallIndex);
    index.rebuild();

    index.setQuery(QStringLiteral("opacity"));
    const int opacity = rowOf(index, QStringLiteral("panel:properties.transform#transform-opacity"));
    QVERIFY(opacity >= 0);
    QCOMPARE(index.data(index.index(opacity, 0), SearchIndex::LabelRole).toString(), QStringLiteral("Opacity"));
    QCOMPARE(index.data(index.index(opacity, 0), SearchIndex::KindRole).toString(), QStringLiteral("control"));
    QCOMPARE(index.data(index.index(opacity, 0), SearchIndex::SubRole).toString(),
             QStringLiteral("properties.transform › Opacity"));

    index.setQuery(QStringLiteral("audio"));
    const int audio = rowOf(index, QStringLiteral("settings:audio"));
    QVERIFY(audio >= 0);
    QCOMPARE(index.data(index.index(audio, 0), SearchIndex::SubRole).toString(), QStringLiteral("Settings"));
    QCOMPARE(index.data(index.index(audio, 0), SearchIndex::KindRole).toString(), QStringLiteral("control"));

    index.setQuery(QString());
    QCOMPARE(index.rowCount(), 0);
}

void SearchIndexTest::enabledFollowsSelection()
{
    QObject editor;
    editor.setProperty("selectedTrack", -1);
    editor.setProperty("selectedClip", -1);
    editor.setProperty("selectedClipData", QVariant::fromValue(FakeClipView()));

    SearchIndex index;
    index.setSources(&editor, nullptr, nullptr, nullptr);
    index.loadStaticJson(kSmallIndex);
    index.rebuild();
    index.setQuery(QStringLiteral("opacity"));

    const QString target = QStringLiteral("panel:properties.transform#transform-opacity");
    int row = rowOf(index, target);
    QVERIFY(row >= 0);
    QVERIFY(!index.data(index.index(row, 0), SearchIndex::EnabledRole).toBool());
    QCOMPARE(index.data(index.index(row, 0), SearchIndex::HintRole).toString(),
             QStringLiteral("Select a clip to edit its Transform"));

    editor.setProperty("selectedClip", 0);
    editor.setProperty("selectedClipData",
                       QVariant::fromValue(FakeClipView{QStringLiteral("video"), {QStringLiteral("transformable")}}));
    index.rebuild();
    index.setQuery(QStringLiteral("opacity"));
    row = rowOf(index, target);
    QVERIFY(row >= 0);
    QVERIFY(index.data(index.index(row, 0), SearchIndex::EnabledRole).toBool());
    QVERIFY(index.data(index.index(row, 0), SearchIndex::HintRole).toString().isEmpty());
}

// #50: the row delegate takes each role as a required property of the same name, and a role named
// "enabled" shadowed Item.enabled (a QML warning on every start).
void SearchIndexTest::enabledRoleDoesNotShadowItemEnabled()
{
    SearchIndex index;
    const QHash<int, QByteArray> roles = index.roleNames();
    QCOMPARE(roles.value(SearchIndex::EnabledRole), QByteArray("available"));
    for (const QByteArray &name : roles)
        QVERIFY2(name != "enabled" && name != "visible" && name != "opacity", name.constData());
}

void SearchIndexTest::activateNavigatesOnlyWhenEnabled()
{
    QObject editor;
    editor.setProperty("selectedTrack", -1);
    editor.setProperty("selectedClip", -1);
    editor.setProperty("selectedClipData", QVariant::fromValue(FakeClipView()));

    SearchIndex index;
    index.setSources(&editor, nullptr, nullptr, nullptr);
    index.loadStaticJson(kSmallIndex);
    index.rebuild();
    QSignalSpy navigated(&index, &SearchIndex::navigateRequested);

    index.setQuery(QStringLiteral("opacity"));
    const int disabled = rowOf(index, QStringLiteral("panel:properties.transform#transform-opacity"));
    QVERIFY(disabled >= 0);
    QVERIFY(!index.activate(disabled));
    QCOMPARE(navigated.count(), 0);

    index.setQuery(QStringLiteral("effects library"));
    const int enabled = rowOf(index, QStringLiteral("panel:assets.effects"));
    QVERIFY(enabled >= 0);
    QVERIFY(index.activate(enabled));
    QCOMPARE(navigated.count(), 1);
    QCOMPARE(navigated.at(0).at(0).toString(), QStringLiteral("panel:assets.effects"));

    QVERIFY(!index.activate(-1));
    QVERIFY(!index.activate(index.rowCount()));
}

void SearchIndexTest::realIndexParses()
{
    QFile file(QStringLiteral(DRIFT_SOURCE_DIR "/resources/search-index.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    QVERIFY(root.value(QLatin1String("entries")).toArray().size() > 100);

    SearchIndex index;
    index.loadStaticJson(bytes);
    index.rebuild();
    index.setQuery(QStringLiteral("settings"));
    QVERIFY(index.rowCount() > 0);
}

void SearchIndexTest::askRowRules()
{
    QObject editor;
    auto *preferences = new QObject(&editor);
    preferences->setProperty("commandBarEnabled", true);
    auto *bar = new QObject(&editor);
    bar->setProperty("available", true);
    editor.setProperty("preferences", QVariant::fromValue(preferences));
    editor.setProperty("commandBar", QVariant::fromValue(bar));
    SearchIndex index;
    index.loadStaticJson(kSmallIndex);
    index.setSources(&editor, nullptr, nullptr, nullptr);
    index.rebuild();

    const auto lastKind = [&] {
        return index.rowCount() ? index.data(index.index(index.rowCount() - 1, 0), SearchIndex::KindRole).toString()
                                : QString();
    };
    index.setQuery(QStringLiteral("make the effects library bigger please"));
    QCOMPARE(lastKind(), QStringLiteral("ask"));
    index.setQuery(QStringLiteral("opacity"));
    QVERIFY(lastKind() != QStringLiteral("ask"));
    index.setQuery(QStringLiteral("effects library"));
    QVERIFY(lastKind() != QStringLiteral("ask"));

    index.setQuery(QStringLiteral("> split"));
    QCOMPARE(index.rowCount(), 1);
    QCOMPARE(index.data(index.index(0, 0), SearchIndex::TargetRole).toString(), QStringLiteral("ask:split"));

    bar->setProperty("available", false);
    index.setQuery(QStringLiteral("> split"));
    QVERIFY(index.data(index.index(0, 0), SearchIndex::TargetRole).toString().startsWith(QLatin1String("extras:addon/")));

    preferences->setProperty("commandBarEnabled", false);
    index.setQuery(QStringLiteral("make the effects library bigger please"));
    QVERIFY(lastKind() != QStringLiteral("ask"));
}

void SearchIndexTest::askModeSuggestions()
{
    QObject editor;
    auto *bar = new QObject(&editor);
    bar->setProperty("available", true);
    editor.setProperty("commandBar", QVariant::fromValue(bar));
    editor.setProperty("selectedClip", -1);
    SearchIndex index;
    index.loadStaticJson(kSmallIndex);
    index.setSources(&editor, nullptr, nullptr, nullptr);
    index.rebuild();

    const auto kind = [&](int row) { return index.data(index.index(row, 0), SearchIndex::KindRole).toString(); };
    const auto target = [&](int row) { return index.data(index.index(row, 0), SearchIndex::TargetRole).toString(); };

    index.setAskQuery(QString());
    const int general = index.rowCount();
    QVERIFY(general > 0);
    QCOMPARE(kind(0), QStringLiteral("suggestion"));
    QVERIFY(target(0).startsWith(QLatin1String("ask:")));

    editor.setProperty("selectedClip", 2);
    index.setAskQuery(QString());
    QVERIFY(index.rowCount() > general);

    index.setAskQuery(QStringLiteral("fade"));
    QCOMPARE(kind(0), QStringLiteral("ask"));
    QCOMPARE(target(0), QStringLiteral("ask:fade"));
    QVERIFY(index.rowCount() >= 3);
    for (int row = 1; row < index.rowCount(); ++row)
        QVERIFY(index.data(index.index(row, 0), SearchIndex::LabelRole).toString().contains(QLatin1String("ade")));

    bar->setProperty("available", false);
    index.setAskQuery(QStringLiteral("fade"));
    QCOMPARE(index.rowCount(), 1);
    QVERIFY(target(0).startsWith(QLatin1String("extras:addon/")));

    // Leaving ask mode drops the extra rows.
    index.setQuery(QStringLiteral("opacity"));
    for (int row = 0; row < index.rowCount(); ++row)
        QVERIFY(kind(row) != QStringLiteral("suggestion"));
}

QTEST_MAIN(SearchIndexTest)
#include "tst_searchindex.moc"
