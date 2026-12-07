#include "app/online/marketplace/MarketplaceManifest.h"

#include "app/online/marketplace/MarketTransport.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

using namespace drift::market;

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

QString normalizedLanguage(QString code)
{
    return code.replace(QLatin1Char('_'), QLatin1Char('-')).toLower();
}

QString localizedTitle(const QJsonObject &page, const QString &language)
{
    const QString fallback = page.value(QStringLiteral("title")).toString();
    const QString wanted = normalizedLanguage(language);
    if (wanted.isEmpty())
        return fallback;
    const QJsonObject titles = page.value(QStringLiteral("titles")).toObject();
    QString primary;
    for (auto it = titles.begin(); it != titles.end(); ++it) {
        const QString key = normalizedLanguage(it.key());
        if (key == wanted)
            return it.value().toString();
        if (key == wanted.section(QLatin1Char('-'), 0, 0))
            primary = it.value().toString();
    }
    return primary.isEmpty() ? fallback : primary;
}

QString text(const QJsonObject &object, const char *key)
{
    return object.value(QLatin1String(key)).toVariant().toString();
}

QList<MarketCategory> categoriesFromJson(const QJsonArray &array)
{
    QList<MarketCategory> out;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        MarketCategory category{text(object, "id"), text(object, "label"), text(object, "mediaKind"), {}};
        for (const QJsonValue &child : object.value(QLatin1String("children")).toArray()) {
            const QJsonObject sub = child.toObject();
            category.children.append({text(sub, "id"), text(sub, "label"), text(sub, "mediaKind")});
        }
        out.append(category);
    }
    return out;
}

QList<MarketProvider> providersFromJson(const QJsonArray &array)
{
    QList<MarketProvider> out;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        MarketProvider provider;
        provider.id = text(object, "id");
        provider.label = text(object, "label");
        provider.capabilities = object.value(QLatin1String("capabilities")).toVariant().toStringList();
        for (const QJsonValue &f : object.value(QLatin1String("filters")).toArray()) {
            const QJsonObject filterObject = f.toObject();
            MarketFilter filter{text(filterObject, "id"), text(filterObject, "label"),
                                text(filterObject, "kind"), {}};
            for (const QJsonValue &o : filterObject.value(QLatin1String("options")).toArray())
                filter.options.append({text(o.toObject(), "id"), text(o.toObject(), "label")});
            provider.filters.append(filter);
        }
        provider.quota = MarketQuota::fromJson(object.value(QLatin1String("quota")).toObject());
        out.append(provider);
    }
    return out;
}

MarketSource sourceFromJson(const QString &id, const QJsonObject &object)
{
    MarketSource source;
    source.id = id;
    source.kind = text(object, "kind");
    source.label = text(object, "label");
    source.mediaKind = text(object, "mediaKind");
    source.searchable = object.value(QLatin1String("searchable")).toVariant().toBool();
    source.canResolve = object.value(QLatin1String("canResolve")).toVariant().toBool();
    source.categories = categoriesFromJson(object.value(QLatin1String("categories")).toArray());
    source.providers = providersFromJson(object.value(QLatin1String("providers")).toArray());
    source.sorts = object.value(QLatin1String("sorts")).toVariant().toStringList();
    return source;
}

MarketAction actionFromJson(const QJsonObject &object)
{
    return {text(object, "type"), text(object, "page"), text(object, "source"), text(object, "id"),
            text(object, "url")};
}

MarketSection sectionFromJson(const QJsonObject &object)
{
    MarketSection section;
    section.id = text(object, "id");
    section.type = text(object, "type");
    section.title = text(object, "title");
    section.subtitle = text(object, "subtitle");
    section.image = text(object, "image");
    section.text = text(object, "text");
    section.tone = text(object, "tone");
    section.limit = object.value(QLatin1String("limit")).toVariant().toInt();
    section.searchable = object.value(QLatin1String("searchable")).toVariant().toBool();
    section.target = text(object, "target");
    const QJsonObject binding = object.value(QLatin1String("source")).toObject();
    section.source.id = text(binding, "id");
    section.source.category = text(binding, "category");
    section.source.q = text(binding, "q");
    section.source.sort = text(binding, "sort");
    section.source.period = text(binding, "period");
    section.source.provider = text(binding, "provider");
    const QJsonObject filters = binding.value(QLatin1String("filters")).toObject();
    for (auto it = filters.begin(); it != filters.end(); ++it)
        section.source.filters.append({it.key(), it.value().toVariant()});
    section.action = actionFromJson(object.value(QLatin1String("action")).toObject());
    section.seeAll = actionFromJson(object.value(QLatin1String("seeAll")).toObject());
    return section;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace

MarketQuota MarketQuota::fromJson(const QJsonObject &object)
{
    const QJsonValue remaining = object.value(QLatin1String("remaining"));
    const bool has = !remaining.isUndefined() && !remaining.isNull();
    return {object.value(QLatin1String("limit")).toVariant().toInt(), text(object, "window"), has,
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

QVariantMap MarketplaceManifest::prune(const QJsonObject &manifest, const QString &language)
{
    if (manifest.value(QStringLiteral("schema")).toInt() != kSupportedSchema)
        return {};

    const QJsonObject sources = manifest.value(QStringLiteral("sources")).toObject();
    QVariantList pages;
    QSet<QString> keptPages;
    QJsonArray prunedPages;

    for (const QJsonValue &pageValue : manifest.value(QStringLiteral("pages")).toArray()) {
        QJsonObject page = pageValue.toObject();
        const QString pageId = page.value(QStringLiteral("id")).toString();
        if (pageId.isEmpty() || kReservedPages.contains(pageId) || keptPages.contains(pageId))
            continue;

        QJsonArray kept;
        QSet<QString> grids;
        for (const QJsonValue &sectionValue : page.value(QStringLiteral("sections")).toArray()) {
            const QJsonObject section = sectionValue.toObject();
            const QString type = section.value(QStringLiteral("type")).toString();
            if (!kSectionTypes.contains(type))
                continue;
            if (kSourceBound.contains(type)) {
                const QString sourceId = section.value(QStringLiteral("source")).toObject()
                                             .value(QStringLiteral("id")).toString();
                if (!sources.contains(sourceId))
                    continue;
            }
            if (type == QLatin1String("grid"))
                grids.insert(section.value(QStringLiteral("id")).toString());
            kept.append(section);
        }
        QJsonArray sections;
        for (const QJsonValue &value : kept) {
            const QJsonObject section = value.toObject();
            if (section.value(QStringLiteral("type")).toString() == QLatin1String("chips")
                && !grids.contains(section.value(QStringLiteral("target")).toString()))
                continue;
            sections.append(section);
        }
        if (sections.isEmpty())
            continue;

        page.remove(QStringLiteral("titles"));
        page.insert(QStringLiteral("title"), localizedTitle(pageValue.toObject(), language));
        page.insert(QStringLiteral("sections"), sections);
        keptPages.insert(pageId);
        prunedPages.append(page);
    }

    for (const QJsonValue &pageValue : std::as_const(prunedPages)) {
        QJsonObject page = pageValue.toObject();
        QJsonArray sections;
        for (const QJsonValue &sectionValue : page.value(QStringLiteral("sections")).toArray()) {
            QJsonObject section = sectionValue.toObject();
            const QJsonObject seeAll = section.value(QStringLiteral("seeAll")).toObject();
            if (!seeAll.isEmpty() && !keptPages.contains(seeAll.value(QStringLiteral("page")).toString()))
                section.remove(QStringLiteral("seeAll"));
            const QJsonObject action = section.value(QStringLiteral("action")).toObject();
            if (action.value(QStringLiteral("type")).toString() == QLatin1String("open-page")
                && !keptPages.contains(action.value(QStringLiteral("page")).toString()))
                section.remove(QStringLiteral("action"));
            sections.append(section);
        }
        page.insert(QStringLiteral("sections"), sections);
        pages.append(page.toVariantMap());
    }

    if (pages.isEmpty())
        return {};
    QVariantMap out;
    out.insert(QStringLiteral("schema"), kSupportedSchema);
    out.insert(QStringLiteral("features"), manifest.value(QStringLiteral("features")).toObject().toVariantMap());
    out.insert(QStringLiteral("sources"), sources.toVariantMap());
    out.insert(QStringLiteral("pages"), pages);
    return out;
}

bool MarketplaceManifest::applyRaw(const QJsonObject &raw)
{
    const QVariantMap pruned = prune(raw, uiLanguage());
    if (pruned.isEmpty())
        return false;
    m_raw = raw;
    const QJsonObject out = QJsonObject::fromVariantMap(pruned);
    m_pages.clear();
    for (const QJsonValue &value : out.value(QStringLiteral("pages")).toArray()) {
        const QJsonObject object = value.toObject();
        MarketPage page{text(object, "id"), text(object, "title"), text(object, "icon"), {}};
        for (const QJsonValue &section : object.value(QStringLiteral("sections")).toArray())
            page.sections.append(sectionFromJson(section.toObject()));
        m_pages.append(page);
    }
    m_featuresJson = out.value(QStringLiteral("features")).toObject();
    m_features.clear();
    for (auto it = m_featuresJson.begin(); it != m_featuresJson.end(); ++it)
        m_features.append({it.key(), it.value().toVariant()});
    m_sourcesJson = out.value(QStringLiteral("sources")).toObject();
    m_sources.clear();
    for (auto it = m_sourcesJson.begin(); it != m_sourcesJson.end(); ++it)
        m_sources.append(sourceFromJson(it.key(), it.value().toObject()));
    ++m_revision;
    emit changed();
    return true;
}

void MarketplaceManifest::loadLocal()
{
    const QJsonObject cached = readJson(cachePath());
    if (!cached.isEmpty() && applyRaw(cached)) {
        QFile etag(etagPath());
        if (etag.open(QIODevice::ReadOnly))
            m_etag = etag.readAll().trimmed();
        return;
    }
    applyRaw(readJson(QStringLiteral(":/marketplace/default-manifest.json")));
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
        const QJsonObject raw = QJsonDocument::fromJson(response.body).object();
        if (!response.ok() || raw.isEmpty()) {
            setStatus(response.problem().message, true);
            return;
        }
        if (applyRaw(raw)) {
            m_etag = response.etag;
            writeCache(response.body, m_etag);
            setStatus({}, false);
            return;
        }
        m_etag.clear();
        m_raw = {};
        applyRaw(readJson(QStringLiteral(":/marketplace/default-manifest.json")));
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
