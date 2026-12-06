#include "app/online/addons/AddonManager.h"

#include "app/online/addons/AddonEndpoint.h"
#include "core/base/VersionCompare.h"
#include "engine/addons/AddonPackage.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/platform/AndroidUri.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/effects/EffectPackageLoader.h"
#include "engine/packages/effects/EffectTemplateCatalog.h"
#include "engine/packages/looks/LookCatalog.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/face/props/FacePropCatalog.h"
#include "engine/ml/runtime/OrtRuntime.h"
#include "engine/render2d/pdf/PdfClipRenderer.h"
#include "engine/render2d/pdf/PdfiumRuntime.h"
#include "engine/packages/assets/StickerCatalog.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "ui/theme/ThemeManager.h"
#include "engine/packages/transitions/TransitionPackageLoader.h"
#include "engine/packages/animations/AnimationPackageLoader.h"
#include "core/base/ZipArchive.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QCoreApplication>
#include <QMetaMethod>
#include <QThread>
#include <QJsonArray>
#include <QLocale>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrent>

#include <algorithm>
#include <atomic>
#include <tuple>
#include <utility>

using namespace drift::addon;

namespace {

constexpr qint64 kIndexMaxAgeSeconds = 6 * 60 * 60;
// Large models make parallel downloads slow each other down, so one at a time.
constexpr int kMaxConcurrentDownloads = 1;

// The packs every install is nudged to keep as addons so shader/audio fixes can ship without an
// app release. Order matches the Extras category order (video → transitions → audio).
const QStringList kEssentialAddonIds = {
    QStringLiteral("effects.core"),
    QStringLiteral("transitions.core"),
    QStringLiteral("audioeffects.core"),
};

// First-run Quick Setup list: the essentials plus the content packs it offers on top.
const QStringList kQuickSetupRequiredIds = {
    QStringLiteral("effects.core"),
    QStringLiteral("transitions.core"),
    QStringLiteral("audioeffects.core"),
    QStringLiteral("effects.trending"),
    QStringLiteral("fonts.essentials"),
    QStringLiteral("looks.essentials"),
};
const QStringList kQuickSetupOptionalIds = {
    QStringLiteral("stickers.harmonyos"),
};

QString cachedIndexPath()
{
    return QDir(addonsDir()).filePath(QStringLiteral("index.json"));
}

QString cachedCatalogPath()
{
    return QDir(addonsDir()).filePath(QStringLiteral("catalog.json"));
}

QString settingsKey(const char *name)
{
    return QLatin1String("addons/") + QLatin1String(name);
}

QStringList kindsOf(const QJsonObject &addon)
{
    QStringList kinds;
    for (const QJsonValue &value : addon.value(QStringLiteral("provides")).toArray()) {
        const QString kind = value.toObject().value(QStringLiteral("kind")).toString();
        if (!kind.isEmpty())
            kinds.append(kind);
    }
    if (kinds.isEmpty())
        kinds.append(addon.value(QStringLiteral("kind")).toString());
    return kinds;
}

} // namespace

// Everything in flight for one addon. Held by shared_ptr so the extraction lambda can read the
// cancel flag after the manager has dropped its own reference.
struct AddonManager::Transfer
{
    QString id;
    QString version;
    QString packagePath;
    QPointer<QNetworkReply> reply;
    QFile file;
    std::atomic_bool cancelled{false};
    bool extracting = false;
};

AddonManager::AddonManager(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this))
{
    QDir().mkpath(addonDownloadCacheDir());
    sweepDownloadCache();

    connect(this, &AddonManager::catalogChanged, this, &AddonManager::queueChanged);
    loadCatalog();

    // Serve whatever we already know immediately, then go and check.
    QFile cached(cachedIndexPath());
    if (cached.open(QIODevice::ReadOnly)) {
        const bool validCache = applyIndex(cached.readAll(), true);
        cached.close();
        if (!validCache)
            QFile::remove(cachedIndexPath());
    }

    refresh();

    drift::ort::setProviderFailureHandler([this](const QString &failed, const QString &error) {
        return askForOtherAcceleration(failed, error);
    });
    // A load paused on the question must not outlive the window that would answer it.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        QMutexLocker lock(&m_askMutex);
        m_quitting = true; // NOLINT(clang-analyzer-core.NullDereference): this is never null in a connected member lambda
        m_askAnswered.wakeAll();
    });
}

AddonManager::~AddonManager()
{
    drift::ort::setProviderFailureHandler({});
}

QString AddonManager::status() const
{
    return m_status;
}

bool AddonManager::refreshing() const
{
    return m_refreshing;
}

bool AddonManager::remindEssential() const
{
    return QSettings().value(settingsKey("remindEssential"), true).toBool();
}

void AddonManager::setRemindEssential(bool remind)
{
    if (remind == remindEssential())
        return;
    QSettings().setValue(settingsKey("remindEssential"), remind);
    emit remindEssentialChanged();
}

bool AddonManager::remindUpdates() const
{
    return QSettings().value(settingsKey("remindUpdates"), true).toBool();
}

void AddonManager::setRemindUpdates(bool remind)
{
    if (remind == remindUpdates())
        return;
    QSettings().setValue(settingsKey("remindUpdates"), remind);
    emit remindUpdatesChanged();
}

void AddonManager::setStatus(const QString &status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void AddonManager::setRefreshing(bool refreshing)
{
    if (m_refreshing == refreshing)
        return;
    m_refreshing = refreshing;
    emit refreshingChanged();
}

QVariantList AddonManager::catalog() const
{
    QVariantList rows;
    const QList<AddonCatalog::IndexRow> index = indexRows();
    const QString platformKey = currentPlatform();
    const QString mediaBase = mediaBaseUrl();
    const QList<InstalledAddon> &installedList = installedAddons();

    const auto requirementRows = [&](const QJsonObject &entry) {
        QVariantList out;
        for (const QJsonValue &value : entry.value(QStringLiteral("requires")).toArray()) {
            const QJsonObject requirement = value.toObject();
            const QString kind = requirement.value(QStringLiteral("kind")).toString();
            QString provider = requirement.value(QStringLiteral("id")).toString();
            bool installed = !provider.isEmpty() && installedAddon(provider);
            if (provider.isEmpty()) {
                for (const InstalledAddon &candidate : installedList) {
                    const bool provides = std::any_of(candidate.provides.cbegin(), candidate.provides.cend(),
                                                      [&](const InstalledProvide &p) { return p.kind == kind; });
                    if (provides) {
                        provider = candidate.id;
                        installed = true;
                        break;
                    }
                }
            }
            if (provider.isEmpty())
                provider = AddonCatalog::pickProvider(requirement, index, platformKey).value_or(QString());
            out.append(QVariantMap{
                {QStringLiteral("id"), provider},
                {QStringLiteral("name"), provider.isEmpty() ? kind : addonName(provider)},
                {QStringLiteral("kind"), kind},
                {QStringLiteral("installed"), installed},
                {QStringLiteral("reason"), requirement.value(QStringLiteral("reason")).toString()},
            });
        }
        return out;
    };
    const auto recommendRows = [&](const QJsonObject &entry) {
        QVariantList out;
        for (const QJsonValue &value : entry.value(QStringLiteral("recommends")).toArray()) {
            const QJsonObject recommendation = value.toObject();
            const QString target = recommendation.value(QStringLiteral("id")).toString();
            out.append(QVariantMap{
                {QStringLiteral("id"), target},
                {QStringLiteral("name"), addonName(target)},
                {QStringLiteral("reason"), recommendation.value(QStringLiteral("reason")).toString()},
                {QStringLiteral("installed"), installedAddon(target) != nullptr},
            });
        }
        return out;
    };
    const auto imageRows = [&](const QJsonObject &entry) {
        QVariantList out;
        for (const QJsonValue &value : entry.value(QStringLiteral("images")).toArray()) {
            const QJsonObject image = value.toObject();
            out.append(QVariantMap{
                {QStringLiteral("src"), mediaBase + image.value(QStringLiteral("src")).toString()},
                {QStringLiteral("caption"), image.value(QStringLiteral("caption")).toString()},
                {QStringLiteral("width"), image.value(QStringLiteral("width")).toInt()},
                {QStringLiteral("height"), image.value(QStringLiteral("height")).toInt()},
            });
        }
        return out;
    };
    const auto storeFields = [&](QVariantMap &row, const QJsonObject &entry, const QString &id) {
        // The catalog can rename or re-describe an addon without a repack, so its text wins over
        // what the package carries.
        for (const QLatin1String key : {QLatin1String("name"), QLatin1String("description"),
                                        QLatin1String("details")}) {
            const QString text = entry.value(key).toString();
            if (!text.isEmpty())
                row.insert(key, text);
        }
        const QString description = row.value(QStringLiteral("description")).toString();
        const QString tagline = entry.value(QStringLiteral("tagline")).toString();
        const QJsonArray categories = entry.value(QStringLiteral("categories")).toArray();
        row.insert(QStringLiteral("categories"),
                   entry.isEmpty() ? QVariant(QStringList{QStringLiteral("other")})
                                   : QVariant(categories.toVariantList()));
        row.insert(QStringLiteral("tagline"), tagline.isEmpty() ? description : tagline);
        row.insert(QStringLiteral("summary"), entry.value(QStringLiteral("summary")).toString());
        row.insert(QStringLiteral("useCases"), entry.value(QStringLiteral("useCases")).toArray().toVariantList());
        row.insert(QStringLiteral("howTo"), entry.value(QStringLiteral("howTo")).toArray().toVariantList());
        row.insert(QStringLiteral("unlocks"), entry.value(QStringLiteral("unlocks")).toArray().toVariantList());
        row.insert(QStringLiteral("requires"), requirementRows(entry));
        row.insert(QStringLiteral("recommends"), recommendRows(entry));
        row.insert(QStringLiteral("images"), imageRows(entry));
        row.insert(QStringLiteral("icon"), entry.value(QStringLiteral("icon")).toString());
        row.insert(QStringLiteral("accent"), entry.value(QStringLiteral("accent")).toString());
        row.insert(QStringLiteral("keywords"), entry.value(QStringLiteral("keywords")).toArray().toVariantList());
        row.insert(QStringLiteral("links"), entry.value(QStringLiteral("links")).toArray().toVariantList());
        const QString match = entry.value(QStringLiteral("match")).toString();
        row.insert(QStringLiteral("family"), match.isEmpty() ? id : match);
        row.insert(QStringLiteral("order"), entry.value(QStringLiteral("order")).toInt(1000));
    };

    for (const QJsonObject &addon : m_remote) {
        const QString id = addon.value(QStringLiteral("id")).toString();
        const QJsonObject storeEntry = m_catalog.entryFor(id);
        if (storeEntry.value(QStringLiteral("hidden")).toBool())
            continue;
        const QString version = addon.value(QStringLiteral("version")).toString();
        const InstalledAddon *installed = installedAddon(id);
        const QString minAppVersion = addon.value(QStringLiteral("minAppVersion")).toString();
        const bool needsNewerApp = !minAppVersion.isEmpty()
                                   && drift::compareVersions(QStringLiteral(DRIFT_VERSION), minAppVersion) < 0;

        QString state = QStringLiteral("available");
        if (const auto transfer = m_transfers.value(id))
            state = transfer->extracting ? QStringLiteral("installing") : QStringLiteral("downloading");
        else if (m_queue.contains(id) || m_awaitingFreshIndex.contains(id))
            state = QStringLiteral("queued");
        else if (m_failures.contains(id))
            state = QStringLiteral("failed");
        else if (installed)
            state = !needsNewerApp && drift::compareVersions(installed->version, version) < 0
                        ? QStringLiteral("update-available")
                        : QStringLiteral("installed");
        else if (needsNewerApp)
            state = QStringLiteral("needs-newer-app");

        int items = 0;
        for (const QJsonValue &value : addon.value(QStringLiteral("provides")).toArray())
            items += value.toObject().value(QStringLiteral("items")).toInt();

        const QJsonArray platforms = addon.value(QStringLiteral("platforms")).toArray();
        const QString platform = platforms.isEmpty() ? QString() : platforms.at(0).toString();

        QVariantMap row{
            {QStringLiteral("id"), id},
            {QStringLiteral("unofficial"), installed && installed->unofficial},
            {QStringLiteral("system"), installed && installed->system},
            {QStringLiteral("name"), addon.value(QStringLiteral("name")).toString()},
            {QStringLiteral("description"), addon.value(QStringLiteral("description")).toString()},
            {QStringLiteral("details"), addon.value(QStringLiteral("details")).toString()},
            {QStringLiteral("author"), addon.value(QStringLiteral("author")).toString()},
            {QStringLiteral("license"), addon.value(QStringLiteral("license")).toString()},
            {QStringLiteral("kind"), addon.value(QStringLiteral("kind")).toString()},
            // A pack can provide several kinds; `kind` is only the headline one. The category
            // filter needs all of them or an Acceleration pack that also ships an EP disappears.
            {QStringLiteral("kinds"), kindsOf(addon)},
            {QStringLiteral("version"), version},
            {QStringLiteral("installedVersion"), installed ? installed->version : QString()},
            {QStringLiteral("downloadSize"), addon.value(QStringLiteral("downloadSize")).toDouble()},
            {QStringLiteral("installedSize"), addon.value(QStringLiteral("installedSize")).toDouble()},
            {QStringLiteral("items"), items},
            {QStringLiteral("state"), state},
            {QStringLiteral("error"), m_failures.value(id)},
            {QStringLiteral("platform"), platform},
            {QStringLiteral("minAppVersion"), minAppVersion},
        };
        storeFields(row, storeEntry, id);
        rows.append(row);
    }

    // Installed from a file or the custom folder, and unknown to the store.
    for (const InstalledAddon &installed : installedAddons()) {
        const bool inIndex = std::any_of(m_remote.cbegin(), m_remote.cend(), [&](const QJsonObject &addon) {
            return addon.value(QStringLiteral("id")).toString() == installed.id;
        });
        if (inIndex)
            continue;
        QStringList kinds;
        for (const InstalledProvide &provide : installed.provides)
            kinds.append(provide.kind);
        QVariantMap row{
            {QStringLiteral("id"), installed.id},
            // Baked into the install rather than added from a file by the user.
            {QStringLiteral("custom"), !installed.system},
            {QStringLiteral("system"), installed.system},
            {QStringLiteral("unofficial"), installed.unofficial},
            {QStringLiteral("name"), installed.name},
            {QStringLiteral("description"), QString()},
            {QStringLiteral("details"), QString()},
            {QStringLiteral("author"), QString()},
            {QStringLiteral("license"), QString()},
            {QStringLiteral("kind"), kinds.value(0)},
            {QStringLiteral("kinds"), kinds},
            {QStringLiteral("version"), installed.version},
            {QStringLiteral("installedVersion"), installed.version},
            {QStringLiteral("downloadSize"), 0.0},
            {QStringLiteral("installedSize"), double(installed.sizeBytes)},
            {QStringLiteral("items"), 0},
            {QStringLiteral("state"), QStringLiteral("installed")},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("platform"), QString()},
            {QStringLiteral("minAppVersion"), QString()},
        };
        storeFields(row, QJsonObject(), installed.id);
        row.insert(QStringLiteral("categories"), QStringList());
        rows.append(row);
    }
    return rows;
}

QVariantList AddonManager::categories() const
{
    QList<QJsonObject> sorted;
    for (const QJsonValue &value : m_catalog.categories())
        sorted.append(value.toObject());
    std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(QStringLiteral("order")).toInt() < b.value(QStringLiteral("order")).toInt();
    });
    QVariantList out;
    for (const QJsonObject &category : sorted)
        out.append(category.toVariantMap());

    const QVariantList rows = catalog();
    const bool usesOther = std::any_of(rows.cbegin(), rows.cend(), [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("categories")).toStringList().contains(QStringLiteral("other"));
    });
    if (usesOther)
        out.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("other")},
                               {QStringLiteral("title"), QStringLiteral("Other")}});
    return out;
}

QVariantList AddonManager::collections() const
{
    QSet<QString> present;
    for (const QVariant &row : catalog())
        present.insert(row.toMap().value(QStringLiteral("id")).toString());
    QVariantList out;
    for (const QJsonValue &value : m_catalog.collections()) {
        QJsonObject collection = value.toObject();
        QJsonArray kept;
        for (const QJsonValue &id : collection.value(QStringLiteral("addons")).toArray()) {
            if (present.contains(id.toString()))
                kept.append(id);
        }
        if (kept.isEmpty())
            continue;
        collection.insert(QStringLiteral("addons"), kept);
        out.append(collection.toVariantMap());
    }
    return out;
}

QVariantMap AddonManager::queue() const
{
    QStringList ids;
    if (!m_extractingId.isEmpty())
        ids.append(m_extractingId);
    QStringList running = m_transfers.keys();
    running.sort();
    for (const QString &id : running) {
        if (!ids.contains(id))
            ids.append(id);
    }
    ids += m_awaitingFreshIndex;
    ids += m_queue;

    double size = 0;
    for (const QJsonObject &addon : m_remote) {
        if (ids.contains(addon.value(QStringLiteral("id")).toString()))
            size += addon.value(QStringLiteral("downloadSize")).toDouble();
    }
    return {
        {QStringLiteral("ids"), ids},
        {QStringLiteral("count"), int(ids.size())},
        {QStringLiteral("downloadSize"), size},
        {QStringLiteral("active"), !m_transfers.isEmpty() || !m_awaitingFreshIndex.isEmpty()},
    };
}

QVariantMap AddonManager::entry(const QString &id) const
{
    for (const QVariant &row : catalog()) {
        if (row.toMap().value(QStringLiteral("id")).toString() == id)
            return row.toMap();
    }
    return {};
}

QString AddonManager::addonName(const QString &id) const
{
    if (const QString name = m_catalog.entryFor(id).value(QStringLiteral("name")).toString();
        !name.isEmpty())
        return name;
    for (const QJsonObject &addon : m_remote) {
        if (addon.value(QStringLiteral("id")).toString() == id)
            return addon.value(QStringLiteral("name")).toString();
    }
    if (const InstalledAddon *installed = installedAddon(id))
        return installed->name;
    return id;
}

QList<AddonCatalog::IndexRow> AddonManager::indexRows() const
{
    QList<AddonCatalog::IndexRow> rows;
    for (const QJsonObject &addon : m_remote)
        rows.append({addon.value(QStringLiteral("id")).toString(), kindsOf(addon)});
    return rows;
}

bool AddonManager::pendingId(const QString &id) const
{
    return m_transfers.contains(id) || m_queue.contains(id) || m_awaitingFreshIndex.contains(id);
}

void AddonManager::loadCatalog()
{
    for (const QString &path : {cachedCatalogPath(), QStringLiteral(":/addons/default-catalog.json")}) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly) && applyCatalog(file.readAll()))
            return;
    }
}

bool AddonManager::applyCatalog(const QByteArray &json)
{
    const AddonCatalog parsed = AddonCatalog::parse(QJsonDocument::fromJson(json).object());
    if (!parsed.valid())
        return false;
    m_catalog = parsed;
    emit catalogChanged();
    return true;
}

void AddonManager::fetchCatalog(bool force)
{
    const QString url = catalogUrl();
    if (m_catalogFetching || url.isEmpty())
        return;
    const QFileInfo cached(cachedCatalogPath());
    if (!force && cached.exists()
        && cached.lastModified().secsTo(QDateTime::currentDateTime()) < kIndexMaxAgeSeconds)
        return;

    m_catalogFetching = true;
    QNetworkRequest request{QUrl(url)};
    request.setRawHeader("Accept-Language", QLocale().bcp47Name().toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    const QString etag = QSettings().value(settingsKey("catalogEtag")).toString();
    if (cached.exists() && !etag.isEmpty())
        request.setRawHeader("If-None-Match", etag.toUtf8());

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_catalogFetching = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 304) {
            QFile(cachedCatalogPath()).setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
            return;
        }
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QByteArray body = reply->readAll();
        if (!applyCatalog(body))
            return;
        QSaveFile cache(cachedCatalogPath());
        if (cache.open(QIODevice::WriteOnly)) {
            cache.write(body);
            cache.commit();
        }
        QSettings().setValue(settingsKey("catalogEtag"), QString::fromUtf8(reply->rawHeader("ETag")));
    });
}

bool AddonManager::hasKind(const QString &kind) const
{
    return !addonRootsForKind(kind).isEmpty();
}

QString AddonManager::firstAddonForKind(const QString &kind) const
{
    for (const QJsonObject &addon : m_remote) {
        if (kindsOf(addon).contains(kind))
            return addon.value(QStringLiteral("id")).toString();
    }
    return {};
}

QVariantList AddonManager::missingEssentialAddons() const
{
    QVariantList rows;
    for (const QString &id : kEssentialAddonIds) {
        if (installedAddon(id))
            continue;
        for (const QJsonObject &addon : m_remote) {
            if (addon.value(QStringLiteral("id")).toString() != id)
                continue;
            const QString description =
                m_catalog.entryFor(id).value(QStringLiteral("description")).toString();
            rows.append(QVariantMap{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), addonName(id)},
                {QStringLiteral("version"), addon.value(QStringLiteral("version")).toString()},
                {QStringLiteral("description"),
                 description.isEmpty() ? addon.value(QStringLiteral("description")).toString()
                                       : description},
                {QStringLiteral("downloadSize"), addon.value(QStringLiteral("downloadSize")).toDouble()},
            });
            break;
        }
    }
    return rows;
}

QVariantList AddonManager::quickSetupAddons() const
{
    const QVariantList rows = catalog();
    QVariantList entries;
    const auto append = [&](const QString &id, bool required) {
        QVariantMap entry{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), id},
            {QStringLiteral("description"), QString()},
            {QStringLiteral("sizeBytes"), 0.0},
            {QStringLiteral("state"), installedAddon(id) ? QStringLiteral("installed") : QStringLiteral("available")},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("installed"), installedAddon(id) != nullptr},
            {QStringLiteral("required"), required},
        };
        for (const QVariant &row : rows) {
            const QVariantMap map = row.toMap();
            if (map.value(QStringLiteral("id")).toString() != id)
                continue;
            const QString state = map.value(QStringLiteral("state")).toString();
            entry[QStringLiteral("name")] = map.value(QStringLiteral("name"));
            entry[QStringLiteral("description")] = map.value(QStringLiteral("description"));
            entry[QStringLiteral("sizeBytes")] = map.value(QStringLiteral("downloadSize"));
            entry[QStringLiteral("state")] = state;
            entry[QStringLiteral("error")] = map.value(QStringLiteral("error"));
            entry[QStringLiteral("installed")] = state == QLatin1String("installed")
                                                 || state == QLatin1String("update-available");
            break;
        }
        entries.append(entry);
    };
    for (const QString &id : kQuickSetupRequiredIds)
        append(id, true);
    for (const QString &id : kQuickSetupOptionalIds)
        append(id, false);
    return entries;
}

QVariantList AddonManager::updatableAddons() const
{
    QVariantList rows;
    for (const QVariant &row : catalog()) {
        const QVariantMap map = row.toMap();
        if (map.value(QStringLiteral("state")).toString() != QLatin1String("update-available"))
            continue;
        rows.append(QVariantMap{
            {QStringLiteral("id"), map.value(QStringLiteral("id"))},
            {QStringLiteral("name"), map.value(QStringLiteral("name"))},
            {QStringLiteral("version"), map.value(QStringLiteral("version"))},
            {QStringLiteral("installedVersion"), map.value(QStringLiteral("installedVersion"))},
            {QStringLiteral("downloadSize"), map.value(QStringLiteral("downloadSize"))},
        });
    }
    return rows;
}

bool AddonManager::runtimeAvailable() const
{
    return drift::ort::available();
}

QVariantList AddonManager::accelerationOptions() const
{
    // "auto" and "cpu" are always offered: auto is the default, and CPU is what every runtime can
    // do, so being able to pick it is how a user rules the GPU out when chasing a bad result.
    const QStringList installed = drift::ort::selectableVariants();
    const auto row = [&](const QString &value, const QString &label) {
        return QVariantMap{{QStringLiteral("value"), value},
                           {QStringLiteral("label"), label},
                           {QStringLiteral("available"), value == QLatin1String("auto")
                                                             || installed.contains(value)}};
    };

    QVariantList rows{row(QStringLiteral("auto"), tr("Automatic (recommended)")),
                      row(QStringLiteral("cpu"), tr("Processor (CPU)"))};
    for (const QString &variant : installed) {
        if (variant == QLatin1String("cpu"))
            continue;
        if (variant == QLatin1String("cuda"))
            rows.append(row(variant, tr("NVIDIA CUDA")));
        else if (variant == QLatin1String("migraphx"))
#ifdef Q_OS_WIN
            // On Windows this is the MIGraphX provider Windows ML installs, not a ROCm build.
            rows.append(row(variant, tr("AMD MIGraphX (Windows ML)")));
#else
            rows.append(row(variant, tr("AMD ROCm (MIGraphX)")));
#endif
        else if (variant == QLatin1String("directml"))
            rows.append(row(variant, tr("Windows ML (DirectX 12)")));
        else if (variant == QLatin1String("webgpu"))
            rows.append(row(variant, tr("WebGPU (any graphics card)")));
        else
            rows.append(row(variant, variant.toUpper()));
    }
    return rows;
}

QString AddonManager::acceleration() const
{
    return drift::ort::preferredVariant();
}

void AddonManager::setAcceleration(const QString &variant)
{
    if (variant == drift::ort::preferredVariant())
        return;
    drift::ort::setPreferredVariant(variant);

    // Sessions are built per use and read the preference then, so switching to a plugin EP takes
    // effect immediately — it layers onto the core already loaded. Switching to a *different core*
    // does not: that library is loaded once per process.
    const QString active = drift::ort::activeVariant();
    const QString core = drift::ort::coreVariantFor(variant);
    if (!active.isEmpty() && core != active && variant != QLatin1String("auto")) {
        for (const drift::ort::RuntimeInfo &runtime : drift::ort::installedRuntimes()) {
            if (runtime.variant == core) {
                m_runtimeRestartRequired = true;
                break;
            }
        }
    }
    emit kindChanged(QString::fromLatin1(drift::ort::kRuntimeKind));
}

QString AddonManager::accelerationProblem() const
{
    const QString wanted = drift::ort::preferredVariant();
    if (wanted == QLatin1String("cpu"))
        return {};
    QString core = drift::ort::activeVariant();
    if (core.isEmpty()) {
        const QList<drift::ort::RuntimeInfo> runtimes = drift::ort::installedRuntimes();
        if (runtimes.isEmpty())
            return {};
        core = runtimes.first().variant;
    }
    const QString variant = drift::ort::variantExplicit() ? wanted : core;
    return drift::ort::providerSetupProblem(variant);
}

bool AddonManager::runtimeRestartRequired() const
{
    return m_runtimeRestartRequired;
}

QVariantList AddonManager::fallbackAccelerationOptions(const QString &failed) const
{
    const QString active = drift::ort::activeVariant();
    QVariantList rows;
    for (const QVariant &option : accelerationOptions()) {
        const QVariantMap row = option.toMap();
        const QString value = row.value(QStringLiteral("value")).toString();
        if (value == failed || !row.value(QStringLiteral("available")).toBool())
            continue;
        // A different core only loads on the next launch, which is no use to the job waiting.
        const bool usableNow = value == QLatin1String("auto") || value == QLatin1String("cpu")
            || drift::ort::coreVariantFor(value) == active
            || !drift::ort::pluginEpNameForVariant(value).isEmpty();
        if (usableNow)
            rows.append(row);
    }
    return rows;
}

QString AddonManager::askForOtherAcceleration(const QString &failed, const QString &error)
{
    // Blocking here would freeze the dialog that answers, so loads on the GUI thread just report.
    if (QThread::currentThread() == thread()) {
        QMetaObject::invokeMethod(this, [this, failed, error] {
            emit accelerationFailed(failed, error, false);
        }, Qt::QueuedConnection);
        return {};
    }
    // Headless runs have nobody to ask.
    if (!isSignalConnected(QMetaMethod::fromSignal(&AddonManager::accelerationFailed)))
        return {};

    QMutexLocker lock(&m_askMutex);
    if (m_quitting)
        return {};
    m_askAnswer.reset();
    QMetaObject::invokeMethod(this, [this, failed, error] {
        emit accelerationFailed(failed, error, true);
    }, Qt::QueuedConnection);
    while (!m_askAnswer && !m_quitting)
        m_askAnswered.wait(&m_askMutex);
    return m_quitting ? QString() : *m_askAnswer;
}

void AddonManager::answerAccelerationFailure(const QString &variant)
{
    if (!variant.isEmpty())
        setAcceleration(variant);
    QMutexLocker lock(&m_askMutex);
    m_askAnswer = variant;
    m_askAnswered.wakeAll();
}

void AddonManager::refresh(bool force)
{
    if (m_refreshing)
        return;

    if (!addonServiceConfigured()) {
        setStatus(QStringLiteral("Downloads aren’t available in this version."));
        return;
    }

    fetchCatalog(force);

    if (!force) {
        const QFileInfo cached(cachedIndexPath());
        if (cached.exists() && cached.lastModified().secsTo(QDateTime::currentDateTime()) < kIndexMaxAgeSeconds)
            return;
    }

    setRefreshing(true);
    QNetworkRequest request{QUrl(kIndexUrl)};
    request.setRawHeader("X-Drift-Client", kClientToken.toUtf8());
    // The index can hold several builds of one addon; the Worker picks the one this version installs.
    request.setRawHeader("X-Drift-Version", QByteArrayLiteral(DRIFT_VERSION));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        setRefreshing(false);

        if (reply->error() != QNetworkReply::NoError) {
            // Non-fatal: whatever is installed keeps working, and the cached index still lists it.
            const QString error =
                QStringLiteral("Couldn’t reach the download store: %1").arg(reply->errorString());
            qWarning() << "AddonManager: index refresh failed —" << reply->errorString()
                       << "HTTP status" << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
            setStatus(error);

            // Nothing else retries installs queued on this refresh; fail them or they stall at 0%.
            const QStringList waiting = std::exchange(m_awaitingFreshIndex, {});
            for (const QString &id : waiting) {
                m_failures.insert(id, error);
                emit transferFailed(id, error);
                settle(id, Outcome::Failed);
            }
            if (!waiting.isEmpty())
                emit catalogChanged();
            return;
        }

        const QByteArray body = reply->readAll();
        if (!applyIndex(body, false)) {
            // A 200 response can still be an HTML error or a malformed index.
            // Keep the last valid catalog and let queued installs fail visibly.
            const QString error = status();
            const QStringList waiting = std::exchange(m_awaitingFreshIndex, {});
            for (const QString &id : waiting) {
                m_failures.insert(id, error);
                emit transferFailed(id, error);
                settle(id, Outcome::Failed);
            }
            if (!waiting.isEmpty())
                emit catalogChanged();
            return;
        }
        QSaveFile cache(cachedIndexPath());
        if (cache.open(QIODevice::WriteOnly)) {
            cache.write(body);
            cache.commit();
        }
        setStatus(QString());

        const QStringList waiting = std::exchange(m_awaitingFreshIndex, {});
        for (const QString &id : waiting)
            startDownload(id);
        pump();
    });
}

bool AddonManager::applyIndex(const QByteArray &json, bool fromCache)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.value(QStringLiteral("schema")).toInt() != 1
        || !root.value(QStringLiteral("addons")).isArray()) {
        if (!fromCache)
            setStatus(QStringLiteral("The download store returned something this version can’t read."));
        return false;
    }

    // One index serves every platform, so rows that carry native code declare which ones they are
    // for and the rest are dropped before they ever reach the UI. An absent or empty list means
    // content that runs anywhere, which is everything except the Acceleration addons.
    const QString platform = currentPlatform();
    m_remote.clear();
    for (const QJsonValue &value : root.value(QStringLiteral("addons")).toArray()) {
        const QJsonObject addon = value.toObject();
        const QJsonArray platforms = addon.value(QStringLiteral("platforms")).toArray();
        if (!platforms.isEmpty() && !platforms.contains(QJsonValue(platform)))
            continue;
        m_remote.append(addon);
    }

    emit catalogChanged();
    return true;
}

void AddonManager::install(const QString &id)
{
    installMany({id});
}

AddonCatalog::Plan AddonManager::planFor(const QStringList &ids) const
{
    QSet<QString> installedIds;
    QSet<QString> installedKinds;
    for (const InstalledAddon &installed : installedAddons()) {
        installedIds.insert(installed.id);
        for (const InstalledProvide &provide : installed.provides)
            installedKinds.insert(provide.kind);
    }

    QStringList wanted;
    for (const QString &id : ids) {
        if (wanted.contains(id) || pendingId(id))
            continue;
        const auto remote = std::find_if(m_remote.cbegin(), m_remote.cend(), [&](const QJsonObject &addon) {
            return addon.value(QStringLiteral("id")).toString() == id;
        });
        if (remote == m_remote.cend())
            continue;
        const QString minAppVersion = remote->value(QStringLiteral("minAppVersion")).toString();
        if (!minAppVersion.isEmpty() && drift::compareVersions(QStringLiteral(DRIFT_VERSION), minAppVersion) < 0)
            continue;
        const InstalledAddon *installed = installedAddon(id);
        if (installed
            && drift::compareVersions(installed->version, remote->value(QStringLiteral("version")).toString()) >= 0)
            continue;
        wanted.append(id);
    }

    AddonCatalog::Plan plan =
        m_catalog.resolve(wanted, indexRows(), installedIds, installedKinds, currentPlatform());
    // Dependencies already on their way stay in `needs`, so the dependent still waits for them.
    plan.ids.erase(std::remove_if(plan.ids.begin(), plan.ids.end(),
                                  [&](const QString &id) { return pendingId(id); }),
                   plan.ids.end());
    plan.added.erase(std::remove_if(plan.added.begin(), plan.added.end(),
                                    [&](const AddonCatalog::Added &a) { return pendingId(a.id); }),
                     plan.added.end());
    return plan;
}

QVariantMap AddonManager::planInstall(const QStringList &ids) const
{
    const AddonCatalog::Plan plan = planFor(ids);
    QVariantList added;
    for (const AddonCatalog::Added &a : plan.added) {
        added.append(QVariantMap{{QStringLiteral("id"), a.id},
                                 {QStringLiteral("name"), addonName(a.id)},
                                 {QStringLiteral("reason"), a.reason},
                                 {QStringLiteral("forName"), addonName(a.forId)}});
    }
    QVariantList missing;
    for (const AddonCatalog::Missing &m : plan.missing) {
        missing.append(QVariantMap{{QStringLiteral("forId"), m.forId},
                                   {QStringLiteral("forName"), addonName(m.forId)},
                                   {QStringLiteral("requirement"), m.requirement}});
    }
    double size = 0;
    for (const QJsonObject &addon : m_remote) {
        if (plan.ids.contains(addon.value(QStringLiteral("id")).toString()))
            size += addon.value(QStringLiteral("downloadSize")).toDouble();
    }
    return {
        {QStringLiteral("ids"), plan.ids},
        {QStringLiteral("added"), added},
        {QStringLiteral("missing"), missing},
        {QStringLiteral("downloadSize"), size},
        {QStringLiteral("count"), int(plan.ids.size())},
    };
}

void AddonManager::installMany(const QStringList &ids)
{
    if (!addonServiceConfigured())
        return;

    const AddonCatalog::Plan plan = planFor(ids);
    if (plan.ids.isEmpty())
        return;
    for (const QString &id : plan.ids) {
        m_failures.remove(id);
        // A failed refresh never consumes the 403 retry, so a fresh attempt must re-arm it.
        m_retried.remove(id);
        m_needs.insert(id, plan.needs.value(id));
        m_queue.append(id);
        emit progressChanged(id, 0.0, QStringLiteral("queued"));
    }
    emit catalogChanged();
    pump();
}

void AddonManager::pump()
{
    while (true) {
        int used = int(m_awaitingFreshIndex.size());
        for (const auto &transfer : std::as_const(m_transfers)) {
            if (!transfer->extracting)
                ++used;
        }
        if (used >= kMaxConcurrentDownloads)
            return;

        int pick = -1;
        for (int i = 0; i < m_queue.size() && pick < 0; ++i) {
            const QStringList needs = m_needs.value(m_queue.at(i));
            const bool blocked = std::any_of(needs.cbegin(), needs.cend(), [&](const QString &need) {
                return need != m_queue.at(i) && pendingId(need);
            });
            if (!blocked)
                pick = i;
        }
        if (pick < 0)
            return;

        const QString id = m_queue.takeAt(pick);
        // The in-flight refresh may replace an expired download URL; wait for it instead of racing.
        if (m_refreshing) {
            m_awaitingFreshIndex.append(id);
            emit catalogChanged();
        } else {
            startDownload(id);
        }
    }
}

void AddonManager::settle(const QString &id, Outcome outcome)
{
    m_needs.remove(id);
    if (outcome != Outcome::Succeeded) {
        QStringList dead{id};
        while (!dead.isEmpty()) {
            const QString gone = dead.takeFirst();
            const QStringList waiting = m_queue;
            for (const QString &queued : waiting) {
                if (!m_needs.value(queued).contains(gone))
                    continue;
                m_queue.removeAll(queued);
                m_needs.remove(queued);
                QString reason = QStringLiteral("Cancelled");
                if (outcome == Outcome::Failed) {
                    reason = QStringLiteral("Needs %1").arg(addonName(gone));
                    m_failures.insert(queued, reason);
                }
                emit transferFailed(queued, reason);
                dead.append(queued);
            }
        }
    }
    emit catalogChanged();
    pump();
}

void AddonManager::queueExtract(const QString &id)
{
    if (m_extractingId.isEmpty()) {
        beginExtract(id, m_transfers.value(id)->packagePath);
        return;
    }
    m_extractWaiting.append(id);
    emit catalogChanged();
}

void AddonManager::startNextExtract()
{
    if (!m_extractingId.isEmpty() || m_extractWaiting.isEmpty())
        return;
    const QString id = m_extractWaiting.takeFirst();
    beginExtract(id, m_transfers.value(id)->packagePath);
}

void AddonManager::startDownload(const QString &id)
{
    QJsonObject addon;
    for (const QJsonObject &candidate : m_remote) {
        if (candidate.value(QStringLiteral("id")).toString() == id) {
            addon = candidate;
            break;
        }
    }

    const QString url = addon.value(QStringLiteral("url")).toString();
    if (url.isEmpty()) {
        if (!m_awaitingFreshIndex.contains(id))
            m_awaitingFreshIndex.append(id);
        refresh(true);
        return;
    }

    auto transfer = std::make_shared<Transfer>();
    transfer->id = id;
    transfer->version = addon.value(QStringLiteral("version")).toString();
    transfer->packagePath = QDir(addonDownloadCacheDir())
                                .filePath(QStringLiteral("%1-%2.driftpkg").arg(id, transfer->version));

    // Resume where a previous attempt stopped rather than re-fetching hundreds of megabytes.
    const QString partial = transfer->packagePath + QStringLiteral(".part");
    const qint64 have = QFileInfo(partial).size();
    transfer->file.setFileName(partial);
    if (!transfer->file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        failTransfer(id, QStringLiteral("Cannot write to the download cache"));
        return;
    }

    QNetworkRequest request{QUrl(url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    if (have > 0)
        request.setRawHeader("Range", QByteArrayLiteral("bytes=") + QByteArray::number(have) + "-");

    transfer->reply = m_network->get(request);
    m_transfers.insert(id, transfer);
    emit catalogChanged();

    QNetworkReply *reply = transfer->reply;
    const double total = addon.value(QStringLiteral("downloadSize")).toDouble();

    connect(reply, &QNetworkReply::readyRead, this, [this, transfer] {
        if (!transfer->reply)
            return;
        // An error body (e.g. an expired link's 403 JSON) would corrupt the .part a retry resumes.
        const int status =
            transfer->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray chunk = transfer->reply->readAll();
        if (status != 0 && (status < 200 || status >= 300))
            return;
        transfer->file.write(chunk);
    });
    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, id, have, total](qint64 received, qint64) {
                const double done = double(have + received);
                emit progressChanged(id, total > 0 ? qMin(1.0, done / total) : 0.0,
                                     QStringLiteral("Downloading"));
            });
    connect(reply, &QNetworkReply::finished, this, [this, id] { finishDownload(id); });
}

void AddonManager::finishDownload(const QString &id)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;

    QNetworkReply *reply = transfer->reply;
    if (!reply)
        return;
    reply->deleteLater();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray tail = reply->readAll();
    // A small error body can arrive only here, never through readyRead.
    if (status == 0 || (status >= 200 && status < 300))
        transfer->file.write(tail);
    transfer->file.close();

    if (transfer->cancelled) {
        m_transfers.remove(id);
        emit transferFailed(id, QStringLiteral("Cancelled"));
        settle(id, Outcome::Cancelled);
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        m_transfers.remove(id);

        // A rejected ticket means the index we started from has gone stale, not that anything is
        // wrong with the addon — fetch a fresh one and pick the download back up where it stopped.
        if (status == 403 && !m_retried.contains(id)) {
            m_retried.insert(id);
            m_awaitingFreshIndex.append(id);
            emit catalogChanged();
            refresh(true);
            return;
        }

        m_transfers.insert(id, transfer);
        // The .part file is deliberately left in place so the next attempt resumes.
        failTransfer(id, reply->errorString());
        return;
    }
    m_retried.remove(id);

    const QString partial = transfer->packagePath + QStringLiteral(".part");
    QFile::remove(transfer->packagePath);
    if (!QFile::rename(partial, transfer->packagePath)) {
        failTransfer(id, QStringLiteral("Could not finalise the download"));
        return;
    }

    queueExtract(id);
}

void AddonManager::beginExtract(const QString &id, const QString &packagePath)
{
    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;

    transfer->extracting = true;
    m_extractingId = id;
    emit catalogChanged();
    emit progressChanged(id, 0.0, QStringLiteral("Installing"));

    const QString destination = addonInstallDir(id);

    // Verification and decompression are seconds of work on a large model, so they never run on
    // the GUI thread. The lambda owns a copy of the shared_ptr, so the cancel flag stays alive.
    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this,
            [this, id, packagePath, watcher] {
                watcher->deleteLater();
                const auto [ok, message] = watcher->result();
                const auto finished = m_transfers.value(id);
                m_transfers.remove(id);
                m_extractingId.clear();
                QFile::remove(packagePath);

                if (!ok) {
                    if (finished && finished->cancelled) {
                        emit transferFailed(id, QStringLiteral("Cancelled"));
                        settle(id, Outcome::Cancelled);
                    } else {
                        m_failures.insert(id, message);
                        setStatus(message);
                        emit transferFailed(id, message);
                        settle(id, Outcome::Failed);
                    }
                    startNextExtract();
                    return;
                }

                reloadAddonRegistry();
                const InstalledAddon *installed = installedAddon(id);
                QStringList kinds;
                if (installed) {
                    for (const InstalledProvide &provide : installed->provides)
                        kinds.append(provide.kind);
                }
                reloadForKinds(kinds);
                emit catalogChanged();
                emit transferSucceeded(id);
                settle(id, Outcome::Succeeded);
                startNextExtract();
            });

    watcher->setFuture(QtConcurrent::run([transfer, packagePath, destination]() -> QPair<bool, QString> {
        PackageInfo info;
        const auto installed = drift::addon::install(
            packagePath, destination,
            [transfer](qint64, qint64) { return !transfer->cancelled; }, &info);
        if (!installed)
            return {false, installed.error()};
        if (const auto recorded = recordInstalledAddon(info); !recorded)
            return {false, recorded.error()};
        return {true, QString()};
    }));
}

void AddonManager::failTransfer(const QString &id, const QString &message)
{
    m_transfers.remove(id);
    m_failures.insert(id, message);
    setStatus(message);
    emit catalogChanged();
    emit transferFailed(id, message);
    settle(id, Outcome::Failed);
}

void AddonManager::cancel(const QString &id)
{
    if (m_queue.removeAll(id) > 0 || m_awaitingFreshIndex.removeAll(id) > 0) {
        emit transferFailed(id, QStringLiteral("Cancelled"));
        settle(id, Outcome::Cancelled);
        return;
    }

    const auto transfer = m_transfers.value(id);
    if (!transfer)
        return;
    if (m_extractWaiting.removeAll(id) > 0) {
        m_transfers.remove(id);
        QFile::remove(transfer->packagePath);
        emit transferFailed(id, QStringLiteral("Cancelled"));
        settle(id, Outcome::Cancelled);
        return;
    }

    transfer->cancelled = true;
    if (transfer->reply)
        transfer->reply->abort(); // the finished handler tidies up
}

void AddonManager::uninstall(const QString &id)
{
    const InstalledAddon *installed = installedAddon(id);
    if (!installed)
        return;
    // The system root is read-only and shared by every user of the install (a container image,
    // a distro package): the files cannot be deleted from here, and dropping the registry entry
    // alone would not remove anything either.
    if (installed->system) {
        setStatus(tr("%1 is part of this Drift installation and cannot be removed.")
                      .arg(installed->name.isEmpty() ? id : installed->name));
        return;
    }

    QStringList kinds;
    for (const InstalledProvide &provide : installed->provides)
        kinds.append(provide.kind);
    const bool custom = installed->custom;

    QDir(installed->dir).removeRecursively();
    if (!custom)
        (void)forgetInstalledAddon(id);
    reloadAddonRegistry();
    reloadForKinds(kinds);
    m_failures.remove(id);
    emit catalogChanged();
}

void AddonManager::reloadForKinds(const QStringList &kinds)
{
    for (const QString &kind : kinds) {
        // reloadFontCatalog touches QFontDatabase, so it has to be here on the GUI thread rather
        // than on the extraction worker — same constraint as the call in main().
        if (kind == QLatin1String("fonts")) {
            reloadFontCatalog();
            ThemeManager::shared()->refreshFonts();
        } else if (kind == QLatin1String("stickers"))
            reloadStickerCatalog();
        else if (kind == QLatin1String("face-props"))
            reloadFacePropCatalog();
        else if (kind == QLatin1String("emoji-font"))
            reloadEmojiCatalog();
        else if (kind == QLatin1String("effects"))
            reloadEffectCatalog();
        else if (kind == QLatin1String("transitions"))
            reloadTransitionCatalog();
        else if (kind == QLatin1String("animations"))
            reloadAnimationCatalog();
        else if (kind == QLatin1String("audio-effects"))
            reloadAudioEffectCatalog();
        else if (kind == QLatin1String("effect-templates"))
            reloadEffectTemplateCatalog();
        else if (kind == QLatin1String("looks"))
            drift::reloadLookCatalog();
        else if (kind == QLatin1String(drift::ort::kRuntimeKind)
                 || kind == QLatin1String(drift::ort::kPluginEpKind)) {
            // Nothing to reload. But a runtime that has already been loaded stays loaded for the
            // life of the process, so an install or removal only lands on the next launch —
            // whereas installing the first one, before anything has loaded, works immediately.
            if (!drift::ort::activeVariant().isEmpty())
                m_runtimeRestartRequired = true;
        } else if (kind == QLatin1String(drift::pdfium::kPdfiumKind)) {
            // Placeholders drawn before the install must not outlive it.
            drift::clearPdfRenderCaches();
            // Same as the runtimes: a loaded library stays loaded for the life of the process.
            if (drift::pdfium::loaded())
                m_runtimeRestartRequired = true;
        }
        // whisper-model, sam2-model, face-model and object-model need nothing: sessions are
        // created lazily on next use.
        emit kindChanged(kind);
    }
}

QVariantMap AddonManager::inspectUserPackage(const QUrl &url)
{
    QFile::remove(m_userPackagePath);
    m_userPackagePath.clear();
    m_userPackageZipFolder.clear();

    // Staged locally first: the installer seeks and checks the file size, which a content:// URI
    // does not reliably support.
    const auto source = AndroidUri::openForRead(url);
    if (!source)
        return {{QStringLiteral("error"), tr("Could not open that file.")}};
    const QString staged = QDir(addonDownloadCacheDir()).filePath(QStringLiteral("user-import.driftfx"));
    QFile out(staged);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(source->readAll()) < 0)
        return {{QStringLiteral("error"), tr("Could not read that file.")}};
    out.close();

    const auto info = readManifest(staged, Container::User);
    if (!info) {
        QFile::remove(staged);
        return {{QStringLiteral("error"), tr("This is not a Drift effect file (%1).").arg(info.error())}};
    }
    m_userPackagePath = staged;
    const PackageProvide &provide = info->provides.first();
    return {
        {QStringLiteral("id"), info->id},
        {QStringLiteral("folder"), info->files.first().path.mid(provide.root.size() + 1).section(QLatin1Char('/'), 0, 0)},
        {QStringLiteral("name"), info->name},
        {QStringLiteral("kind"), info->provides.first().kind},
        {QStringLiteral("version"), info->version},
        {QStringLiteral("author"), info->author},
        {QStringLiteral("description"), info->description},
    };
}

bool AddonManager::isUserPackage(const QUrl &url) const
{
    const auto file = AndroidUri::openForRead(url);
    return file && file->read(8) == QByteArrayLiteral("DRIFTFX\0");
}

namespace {

// name, kind, error
using UserPackageResult = std::tuple<QString, QString, QString>;

// The catalogs skip a package they cannot parse without a word, so one that would install and
// then never show up is refused instead. Shaders are not compiled here: that needs the GL thread.
QString validateCustomEffect(const QString &kind, const QString &dir)
{
    QString error;
    if (kind == QLatin1String("effects"))
        EffectPackageLoader::loadPackage(dir, &error);
    else if (kind == QLatin1String("transitions"))
        TransitionPackageLoader::loadPackage(dir, &error);
    else if (kind == QLatin1String("animations"))
        AnimationPackageLoader::loadPackage(dir, &error);
    else if (const auto loaded = loadAudioEffectPackage(dir); !loaded)
        error = loaded.error();
    return error.isEmpty() ? QString() : QStringLiteral("Drift cannot read it: %1").arg(error);
}

UserPackageResult extractUserPackage(const QString &packagePath, const QString &appData)
{
    const auto manifest = readManifest(packagePath, Container::User);
    if (!manifest)
        return {QString(), QString(), manifest.error()};
    const PackageProvide provide = manifest->provides.first();
    const QString folder = manifest->files.first().path.mid(provide.root.size() + 1).section(QLatin1Char('/'), 0, 0);

    // Extracted next to its final home so the last step is a rename on the same filesystem.
    // The user folders (<AppData>/effects, <AppData>/transitions) are the same roots the
    // catalogs already scan for unsigned packages.
    const QDir kindDir(QDir(appData).filePath(provide.kind));
    const QString staging = kindDir.filePath(QStringLiteral(".import-") + folder);
    PackageInfo info;
    if (const auto installed = drift::addon::install(packagePath, staging, {}, &info, Container::User); !installed)
        return {manifest->name, provide.kind, installed.error()};

    const QString extracted = QDir(staging).filePath(provide.root + QLatin1Char('/') + folder);
    if (const QString invalid = validateCustomEffect(provide.kind, extracted); !invalid.isEmpty()) {
        QDir(staging).removeRecursively();
        return {info.name, provide.kind, invalid};
    }
    const QString destination = kindDir.filePath(folder);
    QDir(destination).removeRecursively();
    const bool moved = QDir().rename(extracted, destination);
    QDir(staging).removeRecursively();
    if (!moved)
        return {info.name, provide.kind, QStringLiteral("cannot move %1 into place").arg(folder)};
    return {info.name, provide.kind, QString()};
}

// A zip from Drift Forge: <folder>/ holds the files that go into <AppData>/<kind>/<folder>.
UserPackageResult extractForgeZip(const QString &zipPath, const QString &folder, const QString &kind,
                                  const QString &name, const QString &appData)
{
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly))
        return {name, kind, zip.errorString()};
    const auto zipEntries = drift::zip::readEntries(zip);
    const QList<drift::zip::Entry> entries = zipEntries.value_or(QList<drift::zip::Entry>());
    if (entries.isEmpty())
        return {name, kind, zipEntries ? QStringLiteral("the zip is empty") : zipEntries.error()};

    const QDir kindDir(QDir(appData).filePath(kind));
    const QString staging = kindDir.filePath(QStringLiteral(".import-") + folder);
    QDir(staging).removeRecursively();
    const auto fail = [&](const QString &message) -> UserPackageResult {
        QDir(staging).removeRecursively();
        return {name, kind, message};
    };
    const QString prefix = folder + QLatin1Char('/');
    for (const drift::zip::Entry &entry : entries) {
        if (entry.isDir || !entry.path.startsWith(prefix))
            continue;
        QByteArray bytes;
        if (!drift::zip::extractEntry(zip, entry, bytes))
            return fail(QStringLiteral("cannot extract %1").arg(entry.path));
        const QString target = QDir(staging).filePath(entry.path.mid(prefix.size()));
        if (!QDir().mkpath(QFileInfo(target).absolutePath()))
            return fail(QStringLiteral("cannot create %1").arg(QFileInfo(target).absolutePath()));
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes) != bytes.size())
            return fail(QStringLiteral("cannot write %1").arg(target));
    }

    if (const QString invalid = validateCustomEffect(kind, staging); !invalid.isEmpty())
        return fail(invalid);
    const QString destination = kindDir.filePath(folder);
    QDir(destination).removeRecursively();
    if (!QDir().rename(staging, destination))
        return fail(QStringLiteral("cannot move %1 into place").arg(folder));
    return {name, kind, QString()};
}

} // namespace

void AddonManager::installUserPackage()
{
    if (m_userPackagePath.isEmpty())
        return;
    const QString packagePath = std::exchange(m_userPackagePath, QString());
    const QString zipFolder = std::exchange(m_userPackageZipFolder, QString());
    const QString zipKind = m_userPackageZipKind;
    const QString zipName = m_userPackageZipName;
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    auto *watcher = new QFutureWatcher<UserPackageResult>(this);
    connect(watcher, &QFutureWatcher<UserPackageResult>::finished, this, [this, watcher, packagePath] {
        watcher->deleteLater();
        QFile::remove(packagePath);
        const auto [name, kind, error] = watcher->result();
        if (error.isEmpty())
            reloadForKinds({kind});
        emit userPackageInstalled(name, error);
    });

    watcher->setFuture(QtConcurrent::run([=] {
        return zipFolder.isEmpty() ? extractUserPackage(packagePath, appData)
                                   : extractForgeZip(packagePath, zipFolder, zipKind, zipName, appData);
    }));
}

QString AddonManager::installUserPackageFile(const QString &path)
{
    const auto [name, kind, error] =
        extractUserPackage(path, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    if (error.isEmpty())
        reloadForKinds({kind});
    return error;
}

QVariantMap AddonManager::inspectAddonFile(const QUrl &url)
{
    if (m_addonFileBusy)
        return {{QStringLiteral("error"), tr("Another addon is still installing.")}};
    discardAddonFile();

    QString path;
    {
        const auto source = AndroidUri::openForRead(url);
        if (!source)
            return {{QStringLiteral("error"), tr("Could not open that file.")}};
        const QByteArray head = source->peek(8);
        if (head == QByteArrayLiteral("DRIFTFX\0")) {
            QVariantMap info = inspectUserPackage(url);
            info.insert(QStringLiteral("type"), QStringLiteral("driftfx"));
            return info;
        }
        if (head == QByteArrayLiteral("DRIFTPKG"))
            m_addonFileType = QStringLiteral("driftpkg");
        else if (drift::zip::looksLikeZip(head))
            m_addonFileType = QStringLiteral("zip");
        else
            return {{QStringLiteral("error"), tr("This is not a Drift addon, a .driftfx or a Drift Forge zip.")}};

        if (url.isLocalFile()) {
            path = url.toLocalFile();
        } else {
            // Staged locally: both readers seek, which a content:// URI does not reliably support.
            path = QDir(addonDownloadCacheDir()).filePath(QStringLiteral("addon-import.") + m_addonFileType);
            QFile out(path);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return {{QStringLiteral("error"), tr("Could not read that file.")}};
            while (!source->atEnd()) {
                const QByteArray chunk = source->read(1 << 20);
                if (chunk.isEmpty() || out.write(chunk) != chunk.size()) {
                    out.close();
                    QFile::remove(path);
                    return {{QStringLiteral("error"), tr("Could not read that file.")}};
                }
            }
            m_addonFileOwned = true;
        }
    }
    m_addonFilePath = path;

    QString error;
    std::optional<PackageInfo> info;
    if (m_addonFileType == QLatin1String("driftpkg")) {
        if (auto manifest = readManifest(path))
            info = *manifest;
        else
            error = manifest.error();
    } else {
        QFile zip(path);
        QList<drift::zip::Entry> entries;
        if (zip.open(QIODevice::ReadOnly)) {
            if (auto zipEntries = drift::zip::readEntries(zip))
                entries = *zipEntries;
            else
                error = zipEntries.error();
        }
        // manifest.json at the top, or inside the single folder a zipped folder unpacks to.
        const drift::zip::Entry *manifest = nullptr;
        for (const drift::zip::Entry &entry : entries) {
            if (entry.isDir || !entry.path.endsWith(QLatin1String("manifest.json")))
                continue;
            if (entry.path == QLatin1String("manifest.json")) {
                manifest = &entry;
                break;
            }
            if (!manifest && entry.path.count(QLatin1Char('/')) == 1
                && entry.path.section(QLatin1Char('/'), 1) == QLatin1String("manifest.json")) {
                manifest = &entry;
            }
        }
        if (manifest) {
            m_addonFileZipPrefix = manifest->path.left(manifest->path.size() - int(qstrlen("manifest.json")));
            QByteArray json;
            if (drift::zip::extractEntry(zip, *manifest, json)) {
                if (auto folderManifest = parseFolderManifest(json))
                    info = *folderManifest;
                else
                    error = folderManifest.error();
            } else
                error = QStringLiteral("cannot read manifest.json");
        } else if (error.isEmpty()) {
            // No manifest.json: maybe a zip from Drift Forge, one folder holding a single
            // effect.json, transition.json, animation.json or audio-effect.json. It installs like a .driftfx.
            static const std::pair<QLatin1String, QLatin1String> kForgeManifests[] = {
                {QLatin1String("effect.json"), QLatin1String("effects")},
                {QLatin1String("transition.json"), QLatin1String("transitions")},
                {QLatin1String("animation.json"), QLatin1String("animations")},
                {QLatin1String("audio-effect.json"), QLatin1String("audio-effects")},
            };
            const drift::zip::Entry *forge = nullptr;
            QString kind;
            int found = 0;
            for (const drift::zip::Entry &entry : entries) {
                if (entry.isDir || entry.path.count(QLatin1Char('/')) != 1)
                    continue;
                const QString folder = entry.path.section(QLatin1Char('/'), 0, 0);
                if (folder.isEmpty() || folder == QLatin1String(".") || folder == QLatin1String(".."))
                    continue;
                const QString file = entry.path.section(QLatin1Char('/'), 1);
                for (const auto &[manifestName, manifestKind] : kForgeManifests) {
                    if (file == manifestName) {
                        forge = &entry;
                        kind = manifestKind;
                        ++found;
                    }
                }
            }
            if (found == 1) {
                const QString folder = forge->path.section(QLatin1Char('/'), 0, 0);
                QByteArray json;
                const QJsonObject effect = drift::zip::extractEntry(zip, *forge, json)
                    ? QJsonDocument::fromJson(json).object() : QJsonObject();
                QJsonObject meta;
                for (const drift::zip::Entry &entry : entries) {
                    QByteArray forgeJson;
                    if (entry.path == folder + QLatin1String("/forge.json")
                        && drift::zip::extractEntry(zip, entry, forgeJson))
                        meta = QJsonDocument::fromJson(forgeJson).object().value(QStringLiteral("meta")).toObject();
                }
                zip.close();
                const QString minAppVersion = effect.value(QStringLiteral("minAppVersion")).toString();
                if (effect.isEmpty()) {
                    error = QStringLiteral("cannot read %1").arg(forge->path);
                } else if (!minAppVersion.isEmpty()
                           && drift::compareVersions(QStringLiteral(DRIFT_VERSION), minAppVersion) < 0) {
                    error = QStringLiteral("it requires Drift %1 or newer, but this is %2")
                                .arg(minAppVersion, QStringLiteral(DRIFT_VERSION));
                } else {
                    // Copied, since installUserPackage() deletes its file when done.
                    QFile::remove(m_userPackagePath);
                    const QString staged = QDir(addonDownloadCacheDir()).filePath(QStringLiteral("user-import.zip"));
                    QFile::remove(staged);
                    const bool copied = QFile::copy(path, staged);
                    discardAddonFile();
                    if (!copied)
                        return {{QStringLiteral("error"), tr("Could not read that file.")}};
                    const QString id = effect.value(QStringLiteral("id")).toString(folder);
                    m_userPackagePath = staged;
                    m_userPackageZipFolder = folder;
                    m_userPackageZipKind = kind;
                    m_userPackageZipName = effect.value(QStringLiteral("displayName")).toString(id);
                    return {
                        {QStringLiteral("type"), QStringLiteral("driftfx")},
                        {QStringLiteral("id"), id},
                        {QStringLiteral("folder"), folder},
                        {QStringLiteral("name"), m_userPackageZipName},
                        {QStringLiteral("kind"), kind},
                        {QStringLiteral("version"), meta.value(QStringLiteral("version")).toString()},
                        {QStringLiteral("author"), meta.value(QStringLiteral("author")).toString()},
                        {QStringLiteral("description"), effect.value(QStringLiteral("description")).toString()},
                    };
                }
            } else if (found > 1) {
                error = QStringLiteral("it holds more than one effect; install them one at a time");
            } else {
                error = QStringLiteral("it is neither an addon (no manifest.json) nor a Drift Forge export "
                                       "(no folder with effect.json, transition.json, animation.json or audio-effect.json)");
            }
        }
    }

    const auto compatible = info ? checkCompatible(*info) : Expected<>();
    if (!info || !compatible) {
        discardAddonFile();
        return {{QStringLiteral("error"), tr("Drift cannot use this file: %1.").arg(info ? compatible.error() : error)}};
    }

    m_addonFileId = info->id;
    m_addonFileName = info->name.isEmpty() ? info->id : info->name;

    QString replaces;
    if (const InstalledAddon *existing = installedAddon(info->id)) {
        replaces = existing->name;
    } else {
        for (const QJsonObject &addon : m_remote) {
            if (addon.value(QStringLiteral("id")).toString() == info->id)
                replaces = addon.value(QStringLiteral("name")).toString();
        }
    }

    return {
        {QStringLiteral("type"), m_addonFileType},
        {QStringLiteral("name"), m_addonFileName},
        {QStringLiteral("version"), info->version},
        {QStringLiteral("author"), info->author},
        {QStringLiteral("description"), info->description},
        {QStringLiteral("nativeCode"), hasNativeCode(*info)},
        {QStringLiteral("replaces"), replaces},
    };
}

void AddonManager::installAddonFile(bool acceptUnverified)
{
    if (m_addonFilePath.isEmpty() || m_addonFileBusy)
        return;
    // A zip is never signed, so there is nothing to check before asking.
    if (m_addonFileType == QLatin1String("zip") && !acceptUnverified) {
        emit addonFileNeedsConfirmation();
        return;
    }

    m_addonFileBusy = true;
    const QString path = m_addonFilePath;
    const QString type = m_addonFileType;
    const QString prefix = m_addonFileZipPrefix;
    const QString id = m_addonFileId;
    const QString name = m_addonFileName;

    // An addon of the same id elsewhere would shadow the new one or be shadowed by it: the
    // registry lists installed.json first and skips a custom folder whose id is taken.
    QString previousDir;
    bool previousCustom = false;
    QStringList kinds;
    if (const InstalledAddon *existing = installedAddon(id)) {
        // A system copy stays where it is: the new one goes in the user root and shadows it.
        if (!existing->system)
            previousDir = existing->dir;
        previousCustom = existing->custom;
        for (const InstalledProvide &provide : existing->provides)
            kinds.append(provide.kind);
    }

    enum class Outcome { Installed, NeedsConfirmation, Failed };
    using Result = std::tuple<Outcome, QStringList, QString>; // outcome, kinds, error
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, name, kinds] {
        watcher->deleteLater();
        m_addonFileBusy = false;
        const auto [outcome, installedKinds, error] = watcher->result();
        if (outcome == Outcome::NeedsConfirmation) {
            emit addonFileNeedsConfirmation();
            return;
        }
        discardAddonFile();
        reloadAddonRegistry();
        if (outcome == Outcome::Installed) {
            QStringList all = kinds + installedKinds;
            all.removeDuplicates();
            reloadForKinds(all);
        }
        emit catalogChanged();
        emit userPackageInstalled(name, error);
    });

    watcher->setFuture(QtConcurrent::run([=]() -> Result {
        if (type == QLatin1String("driftpkg")) {
            bool official = false;
            if (!acceptUnverified) {
                const auto check = checkSignature(path);
                if (!check)
                    return {Outcome::Failed, {}, check.error()};
                if (*check == SignatureCheck::Unverified)
                    return {Outcome::NeedsConfirmation, {}, {}};
                official = true;
            }
            PackageInfo info;
            if (const auto installed = drift::addon::install(path, addonInstallDir(id), {}, &info, Container::Signed, official);
                !installed)
                return {Outcome::Failed, {}, installed.error()};
            if (const auto recorded = recordInstalledAddon(info, !official); !recorded)
                return {Outcome::Failed, {}, recorded.error()};
            if (previousCustom)
                QDir(previousDir).removeRecursively();
            QStringList installed;
            for (const PackageProvide &provide : info.provides)
                installed.append(provide.kind);
            return {Outcome::Installed, installed, {}};
        }

        QFile zip(path);
        if (!zip.open(QIODevice::ReadOnly))
            return {Outcome::Failed, {}, zip.errorString()};
        const auto zipEntries = drift::zip::readEntries(zip);
        const QList<drift::zip::Entry> entries = zipEntries.value_or(QList<drift::zip::Entry>());
        if (entries.isEmpty())
            return {Outcome::Failed, {}, zipEntries ? QStringLiteral("the zip is empty") : zipEntries.error()};

        const QString dest = QDir(customAddonsDir()).filePath(id);
        const QString staging = dest + QStringLiteral(".partial");
        QDir(staging).removeRecursively();
        const auto failZip = [&](const QString &message) -> Result {
            QDir(staging).removeRecursively();
            return {Outcome::Failed, {}, message};
        };
        for (const drift::zip::Entry &entry : entries) {
            if (entry.isDir || !entry.path.startsWith(prefix))
                continue;
            const QString rel = entry.path.mid(prefix.size());
            QByteArray bytes;
            if (!drift::zip::extractEntry(zip, entry, bytes))
                return failZip(QStringLiteral("cannot extract %1").arg(entry.path));
            const QString target = QDir(staging).filePath(rel);
            if (!QDir().mkpath(QFileInfo(target).absolutePath()))
                return failZip(QStringLiteral("cannot create %1").arg(QFileInfo(target).absolutePath()));
            QFile out(target);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes) != bytes.size())
                return failZip(QStringLiteral("cannot write %1").arg(target));
        }

        QFile manifestFile(QDir(staging).filePath(QStringLiteral("manifest.json")));
        if (!manifestFile.open(QIODevice::ReadOnly))
            return failZip(QStringLiteral("no manifest.json"));
        const auto info = parseFolderManifest(manifestFile.readAll());
        manifestFile.close();
        if (!info)
            return failZip(info.error());

        if (!previousDir.isEmpty()) {
            QDir(previousDir).removeRecursively();
            if (!previousCustom)
                (void)forgetInstalledAddon(id);
        }
        QDir(dest).removeRecursively();
        if (!QDir().rename(staging, dest))
            return failZip(QStringLiteral("cannot move %1 into place").arg(id));

        QStringList installed;
        for (const PackageProvide &provide : info->provides)
            installed.append(provide.kind);
        return {Outcome::Installed, installed, {}};
    }));
} // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): the watcher is parented to this and deletes itself when done

void AddonManager::discardAddonFile()
{
    if (m_addonFileOwned)
        QFile::remove(m_addonFilePath);
    m_addonFilePath.clear();
    m_addonFileType.clear();
    m_addonFileZipPrefix.clear();
    m_addonFileId.clear();
    m_addonFileName.clear();
    m_addonFileOwned = false;
}

QUrl AddonManager::customAddonsFolderUrl() const
{
    QDir().mkpath(customAddonsDir());
    return QUrl::fromLocalFile(customAddonsDir());
}

namespace {

const std::pair<QLatin1String, QLatin1String> kCustomEffectKinds[] = {
    {QLatin1String("effects"), QLatin1String("effect.json")},
    {QLatin1String("transitions"), QLatin1String("transition.json")},
    {QLatin1String("animations"), QLatin1String("animation.json")},
    {QLatin1String("audio-effects"), QLatin1String("audio-effect.json")},
};

QString customEffectsDir(const QString &kind)
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(kind);
}

bool isCustomEffectKind(const QString &kind)
{
    return std::any_of(std::begin(kCustomEffectKinds), std::end(kCustomEffectKinds),
                       [&](const auto &entry) { return entry.first == kind; });
}

} // namespace

QVariantList AddonManager::customEffects() const
{
    QVariantList out;
    for (const auto &[kind, manifestName] : kCustomEffectKinds) {
        const QDir root(customEffectsDir(kind));
        // Dot folders are staging for an import in progress.
        const QStringList folders = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
        for (const QString &folder : folders) {
            const QDir dir(root.filePath(folder));
            QFile manifest(dir.filePath(manifestName));
            if (!manifest.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject json = QJsonDocument::fromJson(manifest.readAll()).object();
            QString thumbnail;
            for (const QString &candidate : {json.value(QStringLiteral("thumbnail")).toString(),
                                             QStringLiteral("thumbnail.webp"), QStringLiteral("thumbnail.png")}) {
                if (!candidate.isEmpty() && QFileInfo::exists(dir.filePath(candidate))) {
                    thumbnail = QUrl::fromLocalFile(dir.filePath(candidate)).toString();
                    break;
                }
            }
            out.append(QVariantMap{
                {QStringLiteral("kind"), QString(kind)},
                {QStringLiteral("folder"), folder},
                {QStringLiteral("name"), json.value(QStringLiteral("displayName")).toString(folder)},
                {QStringLiteral("description"), json.value(QStringLiteral("description")).toString()},
                {QStringLiteral("category"), json.value(QStringLiteral("category")).toString()},
                {QStringLiteral("thumbnail"), thumbnail},
            });
        }
    }
    return out;
}

bool AddonManager::removeCustomEffect(const QString &kind, const QString &folder)
{
    if (!isCustomEffectKind(kind) || folder.isEmpty() || folder.startsWith(QLatin1Char('.'))
        || folder.contains(QLatin1Char('/')) || folder.contains(QLatin1Char('\\')))
        return false;
    if (!QDir(QDir(customEffectsDir(kind)).filePath(folder)).removeRecursively())
        return false;
    reloadForKinds({kind});
    return true;
}

QUrl AddonManager::customEffectsFolderUrl(const QString &kind) const
{
    if (!isCustomEffectKind(kind))
        return {};
    QDir().mkpath(customEffectsDir(kind));
    return QUrl::fromLocalFile(customEffectsDir(kind));
}

void AddonManager::reloadCustomEffects()
{
    reloadForKinds({QStringLiteral("effects"), QStringLiteral("transitions"), QStringLiteral("animations"),
                    QStringLiteral("audio-effects")});
}

void AddonManager::rescanCustomAddons()
{
    const auto snapshot = [] {
        QStringList entries;
        QStringList kinds;
        for (const InstalledAddon &addon : installedAddons()) {
            if (!addon.custom)
                continue;
            entries.append(addon.id + QLatin1Char('@') + addon.version);
            for (const InstalledProvide &provide : addon.provides)
                kinds.append(provide.kind);
        }
        return std::pair{entries, kinds};
    };

    const auto [before, beforeKinds] = snapshot();
    reloadAddonRegistry();
    const auto [after, afterKinds] = snapshot();
    if (before == after)
        return;

    QStringList kinds = beforeKinds + afterKinds;
    kinds.removeDuplicates();
    reloadForKinds(kinds);
    emit catalogChanged();
}

void AddonManager::sweepDownloadCache()
{
    // Completed .driftpkg files are removed after a successful install, so anything left here is
    // from a crash. Half-finished .part files are kept — the next install resumes them.
    QDir cache(addonDownloadCacheDir());
    const QStringList stale = cache.entryList({QStringLiteral("*.driftpkg"), QStringLiteral("*.driftfx"),
                                               QStringLiteral("*.zip")},
                                              QDir::Files);
    for (const QString &name : stale)
        QFile::remove(cache.filePath(name));
}

#include "moc_AddonManager.cpp"
