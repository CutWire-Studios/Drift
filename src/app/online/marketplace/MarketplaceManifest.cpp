#include "app/online/marketplace/MarketplaceManifest.h"

#include "app/online/marketplace/MarketTransport.h"

#include "core/base/Json.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

#include <optional>

using namespace drift::market;

// Not in the anonymous namespace: Glaze reflects them, which needs linkage. The leaf gadgets
// (MarketFilter, MarketCategory, MarketAction, ...) are read as they are; these are the shapes
// whose wire form differs from the gadget. An absent key reads as an empty value.
namespace drift::market::wire {

struct Quota
{
    int limit{};
    QString window;
    std::optional<int> remaining;
};

struct Provider
{
    QString id;
    QString label;
    QStringList capabilities;
    QList<MarketFilter> filters;
    Quota quota;
};

struct Source
{
    QString kind;
    QString label;
    QString mediaKind;
    bool searchable{};
    bool canResolve{};
    QList<MarketCategory> categories;
    QList<Provider> providers;
    QStringList sorts;
};

struct Binding
{
    QString id;
    QString category;
    QString q;
    QString sort;
    QString period;
    QString provider;
    QVariantMap filters;
};

struct Section
{
    QString id;
    QString type;
    QString title;
    QString subtitle;
    QString image;
    QString text;
    QString tone;
    int limit{};
    bool searchable{};
    QString target;
    Binding source;
    MarketAction action;
    MarketAction seeAll;
};

struct Page
{
    QString id;
    QString title;
    QString icon;
    QMap<QString, QString> titles;
    QList<Section> sections;
};

struct Document
{
    int schema{};
    QVariantMap features;
    QMap<QString, Source> sources;
    QList<Page> pages;
};

// The same document read for MCP, which is shown each source as the server sent it.
struct SourcesPassthrough
{
    QVariantMap sources;
};

} // namespace drift::market::wire

namespace {

const QSet<QString> kSectionTypes = {
    QStringLiteral("hero"),         QStringLiteral("notice"),      QStringLiteral("shelf"),
    QStringLiteral("grid"),         QStringLiteral("chips"),       QStringLiteral("stock-browser"),
    QStringLiteral("sfx-browser"),  QStringLiteral("downloads"),
};
const QSet<QString> kSourceBound = {
    QStringLiteral("shelf"), QStringLiteral("grid"), QStringLiteral("chips"),
    QStringLiteral("stock-browser"), QStringLiteral("sfx-browser"),
};
const QSet<QString> kReservedPages = {QStringLiteral("item"), QStringLiteral("downloads")};

// The server writes an absent field as null (`"mediaKind":null`, `"children":null`,
// `"quota":null`), which Glaze refuses to read into a QString, list or struct. A null member
// keeps the field's default instead; otherwise this is drift::json::readTolerant().
struct ManifestReadOpts : drift::json::detail::ReadOpts
{
    bool skip_null_members_on_read = true;
};

constexpr ManifestReadOpts kManifestReadOpts = [] {
    ManifestReadOpts o{};
    o.null_terminated = false;
    o.error_on_unknown_keys = false;
    return o;
}();

QString normalizedLanguage(QString code)
{
    return code.replace(QLatin1Char('_'), QLatin1Char('-')).toLower();
}

QString localizedTitle(const wire::Page &page, const QString &language)
{
    const QString wanted = normalizedLanguage(language);
    if (wanted.isEmpty())
        return page.title;
    QString primary;
    for (auto it = page.titles.begin(); it != page.titles.end(); ++it) {
        const QString key = normalizedLanguage(it.key());
        if (key == wanted)
            return it.value();
        if (key == wanted.section(QLatin1Char('-'), 0, 0))
            primary = it.value();
    }
    return primary.isEmpty() ? page.title : primary;
}

MarketProvider providerFrom(const wire::Provider &wired)
{
    MarketProvider provider;
    provider.id = wired.id;
    provider.label = wired.label;
    provider.capabilities = wired.capabilities;
    provider.filters = wired.filters;
    provider.quota = {wired.quota.limit, wired.quota.window, wired.quota.remaining.has_value(),
                      wired.quota.remaining.value_or(0)};
    return provider;
}

MarketSource sourceFrom(const QString &id, const wire::Source &wired)
{
    MarketSource source;
    source.id = id;
    source.kind = wired.kind;
    source.label = wired.label;
    source.mediaKind = wired.mediaKind;
    source.searchable = wired.searchable;
    source.canResolve = wired.canResolve;
    source.categories = wired.categories;
    for (const wire::Provider &provider : wired.providers)
        source.providers.append(providerFrom(provider));
    source.sorts = wired.sorts;
    return source;
}

MarketSection sectionFrom(const wire::Section &wired)
{
    MarketSection section;
    section.id = wired.id;
    section.type = wired.type;
    section.title = wired.title;
    section.subtitle = wired.subtitle;
    section.image = wired.image;
    section.text = wired.text;
    section.tone = wired.tone;
    section.limit = wired.limit;
    section.searchable = wired.searchable;
    section.target = wired.target;
    section.source.id = wired.source.id;
    section.source.category = wired.source.category;
    section.source.q = wired.source.q;
    section.source.sort = wired.source.sort;
    section.source.period = wired.source.period;
    section.source.provider = wired.source.provider;
    for (auto it = wired.source.filters.begin(); it != wired.source.filters.end(); ++it)
        section.source.filters.append({it.key(), it.value()});
    section.action = wired.action;
    section.seeAll = wired.seeAll;
    return section;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

} // namespace

MarketQuota MarketQuota::fromJson(const QJsonObject &object)
{
    const QJsonValue remaining = object.value(QLatin1String("remaining"));
    const bool has = !remaining.isUndefined() && !remaining.isNull();
    return {object.value(QLatin1String("limit")).toVariant().toInt(), object.value(QLatin1String("window")).toVariant().toString(), has,
            has ? remaining.toVariant().toInt() : 0};
}

MarketplaceManifest::MarketplaceManifest(QObject *parent, MarketTransport *transport,
                                         const QString &cacheDir)
    : QObject(parent)
    , m_transport(transport ? transport : MarketTransport::instance())
    , m_cacheDir(cacheDir.isEmpty()
                     ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/marketplace")
                     : cacheDir)
{
    loadLocal();
}

QString MarketplaceManifest::cachePath() const
{
    return m_cacheDir + QStringLiteral("/manifest.json");
}

QString MarketplaceManifest::etagPath() const
{
    return m_cacheDir + QStringLiteral("/manifest.etag");
}

QString MarketplaceManifest::uiLanguage()
{
    const QString stored = QSettings().value(QStringLiteral("ui/language")).toString().trimmed();
    return stored.isEmpty() ? QLocale::system().name() : stored;
}

Expected<MarketLayout> MarketplaceManifest::parse(QByteArrayView json, const QString &language)
{
    wire::Document doc;
    const std::string_view text(json.data(), size_t(json.size()));
    if (const auto ec = glz::read<kManifestReadOpts>(doc, text))
        return std::unexpected(QString::fromStdString(glz::format_error(ec, text)));
    if (doc.schema != kSupportedSchema)
        return MarketLayout{};

    QSet<QString> keptPages;
    QList<wire::Page> kept;
    for (wire::Page &page : doc.pages) {
        if (page.id.isEmpty() || kReservedPages.contains(page.id) || keptPages.contains(page.id))
            continue;

        QList<wire::Section> candidates;
        QSet<QString> grids;
        for (wire::Section &section : page.sections) {
            if (!kSectionTypes.contains(section.type))
                continue;
            if (kSourceBound.contains(section.type) && !doc.sources.contains(section.source.id))
                continue;
            if (section.type == QLatin1String("grid"))
                grids.insert(section.id);
            candidates.append(std::move(section));
        }
        QList<wire::Section> sections;
        for (wire::Section &section : candidates) {
            if (section.type == QLatin1String("chips") && !grids.contains(section.target))
                continue;
            sections.append(std::move(section));
        }
        if (sections.isEmpty())
            continue;

        page.title = localizedTitle(page, language);
        page.sections = std::move(sections);
        keptPages.insert(page.id);
        kept.append(std::move(page));
    }

    MarketLayout layout;
    for (const wire::Page &page : std::as_const(kept)) {
        MarketPage out{page.id, page.title, page.icon, {}};
        for (const wire::Section &wired : page.sections) {
            MarketSection section = sectionFrom(wired);
            if (!keptPages.contains(section.seeAll.page))
                section.seeAll = {};
            if (section.action.type == QLatin1String("open-page") && !keptPages.contains(section.action.page))
                section.action = {};
            out.sections.append(section);
        }
        layout.pages.append(out);
    }
    if (layout.pages.isEmpty())
        return MarketLayout{};

    layout.featuresJson = QJsonObject::fromVariantMap(doc.features);
    for (auto it = doc.features.begin(); it != doc.features.end(); ++it)
        layout.features.append({it.key(), it.value()});
    for (auto it = doc.sources.begin(); it != doc.sources.end(); ++it)
        layout.sources.append(sourceFrom(it.key(), it.value()));
    if (const auto passthrough = drift::json::readTolerant<wire::SourcesPassthrough>(json))
        layout.sourcesJson = QJsonObject::fromVariantMap(passthrough->sources);
    return layout;
}

bool MarketplaceManifest::applyRaw(const QByteArray &raw)
{
    const auto layout = parse(raw, uiLanguage());
    if (!layout) {
        qWarning().noquote() << "Marketplace: unreadable manifest:" << layout.error();
        return false;
    }
    if (layout->pages.isEmpty())
        return false;
    m_raw = raw;
    m_pages = layout->pages;
    m_features = layout->features;
    m_featuresJson = layout->featuresJson;
    m_sources = layout->sources;
    m_sourcesJson = layout->sourcesJson;
    ++m_revision;
    emit changed();
    return true;
}

void MarketplaceManifest::loadLocal()
{
    const QByteArray cached = readFile(cachePath());
    if (!cached.isEmpty() && applyRaw(cached)) {
        QFile etag(etagPath());
        if (etag.open(QIODevice::ReadOnly))
            m_etag = etag.readAll().trimmed();
        return;
    }
    applyRaw(readFile(QStringLiteral(":/marketplace/default-manifest.json")));
}

void MarketplaceManifest::writeCache(const QByteArray &body, const QByteArray &etag) const
{
    QDir().mkpath(m_cacheDir);
    QSaveFile manifest(cachePath());
    if (manifest.open(QIODevice::WriteOnly)) {
        manifest.write(body);
        manifest.commit();
    }
    QSaveFile tag(etagPath());
    if (tag.open(QIODevice::WriteOnly)) {
        tag.write(etag);
        tag.commit();
    }
}

void MarketplaceManifest::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}

void MarketplaceManifest::setStatus(const QString &error, bool offline)
{
    if (m_error == error && m_offline == offline)
        return;
    m_error = error;
    m_offline = offline;
    emit errorChanged();
}

void MarketplaceManifest::refresh()
{
    if (m_loading)
        return;
    if (!MarketTransport::configured()) {
        setStatus(MarketTransport::fallbackMessageForCode(QStringLiteral("invalid_client")), true);
        return;
    }
    setLoading(true);
    Call *call = m_transport->send("GET", QStringLiteral("/marketplace"), {}, {}, m_etag);
    m_call = call;
    connect(call, &Call::finished, this, [this](const Response &response) {
        setLoading(false);
        if (response.notModified()) {
            applyRaw(m_raw);
            setStatus({}, false);
            return;
        }
        if (!response.ok() || !parse(response.body)) {
            setStatus(response.problem().message, true);
            return;
        }
        if (applyRaw(response.body)) {
            m_etag = response.etag;
            writeCache(response.body, m_etag);
            setStatus({}, false);
            return;
        }
        m_etag.clear();
        m_raw = {};
        applyRaw(readFile(QStringLiteral(":/marketplace/default-manifest.json")));
        setStatus({}, false);
    });
}

MarketSource MarketplaceManifest::source(const QString &id) const
{
    for (const MarketSource &source : m_sources) {
        if (source.id == id)
            return source;
    }
    return {};
}

QVariant MarketplaceManifest::feature(const QString &key, const QVariant &fallback) const
{
    return m_featuresJson.contains(key) ? m_featuresJson.value(key).toVariant() : fallback;
}

MarketPage MarketplaceManifest::page(const QString &id) const
{
    for (const MarketPage &page : m_pages) {
        if (page.id == id)
            return page;
    }
    return {};
}

void MarketplaceManifest::requestOpen(const QString &page, const QString &tab,
                                      const QString &source, const QString &itemId)
{
    emit openRequested(page, tab, source, itemId);
}

#include "moc_MarketplaceManifest.cpp"
