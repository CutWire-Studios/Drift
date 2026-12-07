#include "app/online/addons/AddonManager.h"

#include "app/online/addons/AddonEndpoint.h"
#include "core/base/VersionCompare.h"
#include "core/text/TextStyle.h"
#include "core/text/TitleTemplate.h"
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
    drift::TextStyleCatalog::instance().setAddonRootsProvider(
        [] { return drift::addon::addonRootsForKind(QStringLiteral("text-styles")); });
    drift::TitleTemplateCatalog::instance().setAddonRootsProvider(
        [] { return drift::addon::addonRootsForKind(QStringLiteral("title-templates")); });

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

QList<AddonRow> AddonManager::catalog() const
{
    QList<AddonRow> rows;
    const QList<AddonCatalog::IndexRow> index = indexRows();
    const QString platformKey = currentPlatform();
    const QString mediaBase = mediaBaseUrl();
    const QList<InstalledAddon> &installedList = installedAddons();

    const auto requirementRows = [&](const QJsonObject &entry) {
        QList<AddonRequirement> out;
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
            out.append(AddonRequirement{provider, provider.isEmpty() ? kind : addonName(provider), kind, installed,
                                        requirement.value(QStringLiteral("reason")).toString()});
        }
        return out;
    };
    const auto recommendRows = [&](const QJsonObject &entry) {
        QList<AddonRecommendation> out;
        for (const QJsonValue &value : entry.value(QStringLiteral("recommends")).toArray()) {
            const QJsonObject recommendation = value.toObject();
            const QString target = recommendation.value(QStringLiteral("id")).toString();
            out.append(AddonRecommendation{target, addonName(target),
                                           recommendation.value(QStringLiteral("reason")).toString(),
                                           installedAddon(target) != nullptr});
        }
        return out;
    };
    const auto imageRows = [&](const QJsonObject &entry) {
        QList<AddonImage> out;
        for (const QJsonValue &value : entry.value(QStringLiteral("images")).toArray()) {
            const QJsonObject image = value.toObject();
            out.append(AddonImage{mediaBase + image.value(QStringLiteral("src")).toString(),
                                  image.value(QStringLiteral("caption")).toString(),
                                  image.value(QStringLiteral("width")).toInt(),
                                  image.value(QStringLiteral("height")).toInt()});
        }
        return out;
    };
    const auto storeFields = [&](AddonRow &row, const QJsonObject &entry, const QString &id) {
        // The catalog can rename or re-describe an addon without a repack, so its text wins over
        // what the package carries.
        const QString name = entry.value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            row.name = name;
        const QString description = entry.value(QStringLiteral("description")).toString();
        if (!description.isEmpty())
            row.description = description;
        const QString details = entry.value(QStringLiteral("details")).toString();
        if (!details.isEmpty())
            row.details = details;

        const QString tagline = entry.value(QStringLiteral("tagline")).toString();
        if (entry.isEmpty()) {
            row.categories = {QStringLiteral("other")};
        } else {
            for (const QJsonValue &category : entry.value(QStringLiteral("categories")).toArray())
                row.categories.append(category.toString());
        }
        row.tagline = tagline.isEmpty() ? row.description : tagline;
        row.summary = entry.value(QStringLiteral("summary")).toString();
        for (const QJsonValue &value : entry.value(QStringLiteral("useCases")).toArray())
            row.useCases.append(value.toString());
        for (const QJsonValue &value : entry.value(QStringLiteral("howTo")).toArray())
            row.howTo.append(value.toString());
        for (const QJsonValue &value : entry.value(QStringLiteral("unlocks")).toArray()) {
            const QJsonObject unlock = value.toObject();
            row.unlocks.append({unlock.value(QStringLiteral("label")).toString(),
                                unlock.value(QStringLiteral("location")).toString()});
        }
        row.requirements = requirementRows(entry);
        row.recommends = recommendRows(entry);
        row.images = imageRows(entry);
        row.icon = entry.value(QStringLiteral("icon")).toString();
        row.accent = entry.value(QStringLiteral("accent")).toString();
        for (const QJsonValue &value : entry.value(QStringLiteral("keywords")).toArray())
            row.keywords.append(value.toString());
        for (const QJsonValue &value : entry.value(QStringLiteral("links")).toArray()) {
            const QJsonObject link = value.toObject();
            row.links.append({link.value(QStringLiteral("label")).toString(),
                              link.value(QStringLiteral("url")).toString()});
        }
        const QString match = entry.value(QStringLiteral("match")).toString();
        row.family = match.isEmpty() ? id : match;
        row.order = entry.value(QStringLiteral("order")).toInt(1000);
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

        AddonRow row;
        row.id = id;
        row.unofficial = installed && installed->unofficial;
        row.system = installed && installed->system;
        row.name = addon.value(QStringLiteral("name")).toString();
        row.description = addon.value(QStringLiteral("description")).toString();
        row.details = addon.value(QStringLiteral("details")).toString();
        row.author = addon.value(QStringLiteral("author")).toString();
        row.license = addon.value(QStringLiteral("license")).toString();
        row.kind = addon.value(QStringLiteral("kind")).toString();
        // A pack can provide several kinds; `kind` is only the headline one. The category
        // filter needs all of them or an Acceleration pack that also ships an EP disappears.
        row.kinds = kindsOf(addon);
        row.version = version;
        row.installedVersion = installed ? installed->version : QString();
        row.downloadSize = addon.value(QStringLiteral("downloadSize")).toDouble();
        row.installedSize = addon.value(QStringLiteral("installedSize")).toDouble();
        row.items = items;
        row.state = state;
        row.error = m_failures.value(id);
        row.platform = platform;
        row.minAppVersion = minAppVersion;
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
        AddonRow row;
        row.id = installed.id;
        // Baked into the install rather than added from a file by the user.
        row.custom = !installed.system;
        row.system = installed.system;
        row.unofficial = installed.unofficial;
        row.name = installed.name;
        row.kind = kinds.value(0);
        row.kinds = kinds;
        row.version = installed.version;
        row.installedVersion = installed.version;
        row.installedSize = double(installed.sizeBytes);
        row.state = QStringLiteral("installed");
        row.fromFile = true;
        storeFields(row, QJsonObject(), installed.id);
        row.categories.clear();
        rows.append(row);
    }
    return rows;
}

QList<AddonCategory> AddonManager::categories() const
{
    QList<AddonCategory> out;
    for (const QJsonValue &value : m_catalog.categories()) {
        const QJsonObject category = value.toObject();
        out.append({category.value(QStringLiteral("id")).toString(), category.value(QStringLiteral("title")).toString(),
                    category.value(QStringLiteral("subtitle")).toString(),
                    category.value(QStringLiteral("icon")).toString(), category.value(QStringLiteral("order")).toInt()});
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const AddonCategory &a, const AddonCategory &b) { return a.order < b.order; });

    const QList<AddonRow> rows = catalog();
    const bool usesOther = std::any_of(rows.cbegin(), rows.cend(), [](const AddonRow &row) {
        return row.categories.contains(QStringLiteral("other"));
    });
    if (usesOther)
        out.append({QStringLiteral("other"), QStringLiteral("Other"), {}, {}, 0});
    return out;
}

QList<AddonCollection> AddonManager::collections() const
{
    QSet<QString> present;
    for (const AddonRow &row : catalog())
        present.insert(row.id);
    QList<AddonCollection> out;
    for (const QJsonValue &value : m_catalog.collections()) {
        const QJsonObject collection = value.toObject();
        QStringList kept;
        for (const QJsonValue &id : collection.value(QStringLiteral("addons")).toArray()) {
            if (present.contains(id.toString()))
                kept.append(id.toString());
        }
        if (kept.isEmpty())
            continue;
        out.append({collection.value(QStringLiteral("id")).toString(),
                    collection.value(QStringLiteral("title")).toString(), kept});
    }
    return out;
}

AddonQueue AddonManager::queue() const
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

    AddonQueue out;
    for (const QJsonObject &addon : m_remote) {
        if (ids.contains(addon.value(QStringLiteral("id")).toString()))
            out.downloadSize += addon.value(QStringLiteral("downloadSize")).toDouble();
    }
    out.ids = ids;
    out.count = int(ids.size());
    out.active = !m_transfers.isEmpty() || !m_awaitingFreshIndex.isEmpty();
    return out;
}

AddonRow AddonManager::entry(const QString &id) const
{
    for (const AddonRow &row : catalog()) {
        if (row.id == id)
            return row;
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

QList<AddonEssential> AddonManager::missingEssentialAddons() const
{
    QList<AddonEssential> rows;
    for (const QString &id : kEssentialAddonIds) {
        if (installedAddon(id))
            continue;
        for (const QJsonObject &addon : m_remote) {
            if (addon.value(QStringLiteral("id")).toString() != id)
                continue;
            const QString description =
                m_catalog.entryFor(id).value(QStringLiteral("description")).toString();
            AddonEssential essential;
            essential.id = id;
            essential.name = addonName(id);
            essential.version = addon.value(QStringLiteral("version")).toString();
            essential.description = description.isEmpty() ? addon.value(QStringLiteral("description")).toString()
                                                          : description;
            essential.downloadSize = addon.value(QStringLiteral("downloadSize")).toDouble();
            rows.append(essential);
            break;
        }
    }
    return rows;
}

QList<AddonQuickSetup> AddonManager::quickSetupAddons() const
{
    const QList<AddonRow> rows = catalog();
    QList<AddonQuickSetup> entries;
    const auto append = [&](const QString &id, bool required) {
        AddonQuickSetup entry;
        entry.id = id;
        entry.name = id;
        entry.state = installedAddon(id) ? QStringLiteral("installed") : QStringLiteral("available");
        entry.installed = installedAddon(id) != nullptr;
        entry.required = required;
        for (const AddonRow &row : rows) {
            if (row.id != id)
                continue;
            entry.name = row.name;
            entry.description = row.description;
            entry.sizeBytes = row.downloadSize;
            entry.state = row.state;
            entry.error = row.error;
            entry.installed = row.state == QLatin1String("installed")
                              || row.state == QLatin1String("update-available");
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

QList<AddonUpdate> AddonManager::updatableAddons() const
{
    QList<AddonUpdate> rows;
    for (const AddonRow &row : catalog()) {
        if (row.state != QLatin1String("update-available"))
            continue;
        AddonUpdate update;
        update.id = row.id;
        update.name = row.name;
        update.version = row.version;
        update.installedVersion = row.installedVersion;
        update.downloadSize = row.downloadSize;
        rows.append(update);
    }
    return rows;
}

bool AddonManager::runtimeAvailable() const
{
    return drift::ort::available();
}

QList<AddonAcceleration> AddonManager::accelerationOptions() const
{
    // "auto" and "cpu" are always offered: auto is the default, and CPU is what every runtime can
    // do, so being able to pick it is how a user rules the GPU out when chasing a bad result.
    const QStringList installed = drift::ort::selectableVariants();
    const auto row = [&](const QString &value, const QString &label) {
        return AddonAcceleration{value, label, value == QLatin1String("auto") || installed.contains(value)};
    };

    QList<AddonAcceleration> rows{row(QStringLiteral("auto"), tr("Automatic (recommended)")),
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

QList<AddonAcceleration> AddonManager::fallbackAccelerationOptions(const QString &failed) const
{
    const QString active = drift::ort::activeVariant();
    QList<AddonAcceleration> rows;
    for (const AddonAcceleration &option : accelerationOptions()) {
        if (option.value == failed || !option.available)
            continue;
        // A different core only loads on the next launch, which is no use to the job waiting.
        const bool usableNow = option.value == QLatin1String("auto") || option.value == QLatin1String("cpu")
            || drift::ort::coreVariantFor(option.value) == active
            || !drift::ort::pluginEpNameForVariant(option.value).isEmpty();
        if (usableNow)
            rows.append(option);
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

AddonPlan AddonManager::planInstall(const QStringList &ids) const
{
    const AddonCatalog::Plan plan = planFor(ids);
    AddonPlan out;
    for (const AddonCatalog::Added &a : plan.added) {
        out.added.append(AddonPlanAdded{a.id, addonName(a.id), a.reason, addonName(a.forId)});
    }
    for (const AddonCatalog::Missing &m : plan.missing) {
        out.missing.append(AddonPlanMissing{m.forId, addonName(m.forId), m.requirement});
    }
    for (const QJsonObject &addon : m_remote) {
        if (plan.ids.contains(addon.value(QStringLiteral("id")).toString()))
            out.downloadSize += addon.value(QStringLiteral("downloadSize")).toDouble();
    }
    out.ids = plan.ids;
    out.count = int(plan.ids.size());
    return out;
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
        else if (kind == QLatin1String("text-styles"))
            drift::TextStyleCatalog::instance().reload();
        else if (kind == QLatin1String("title-templates"))
            drift::TitleTemplateCatalog::instance().reload();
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

namespace {

AddonFileInfo refusedFile(const QString &error)
{
    AddonFileInfo info;
    info.error = error;
    return info;
}

} // namespace

AddonFileInfo AddonManager::inspectUserPackage(const QUrl &url)
{
    QFile::remove(m_userPackagePath);
    m_userPackagePath.clear();
    m_userPackageZipFolder.clear();

    // Staged locally first: the installer seeks and checks the file size, which a content:// URI
    // does not reliably support.
    const auto source = AndroidUri::openForRead(url);
    if (!source)
        return refusedFile(tr("Could not open that file."));
    const QString staged = QDir(addonDownloadCacheDir()).filePath(QStringLiteral("user-import.driftfx"));
    QFile out(staged);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(source->readAll()) < 0)
        return refusedFile(tr("Could not read that file."));
    out.close();

    const auto info = readManifest(staged, Container::User);
    if (!info) {
        QFile::remove(staged);
        return refusedFile(tr("This is not a Drift effect file (%1).").arg(info.error()));
    }
    m_userPackagePath = staged;
    const PackageProvide &provide = info->provides.first();
    AddonFileInfo result;
    result.id = info->id;
    result.folder = info->files.first().path.mid(provide.root.size() + 1).section(QLatin1Char('/'), 0, 0);
    result.name = info->name;
    result.kind = info->provides.first().kind;
    result.version = info->version;
    result.author = info->author;
    result.description = info->description;
    return result;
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

AddonFileInfo AddonManager::inspectAddonFile(const QUrl &url)
{
    if (m_addonFileBusy)
        return refusedFile(tr("Another addon is still installing."));
    discardAddonFile();

    QString path;
    {
        const auto source = AndroidUri::openForRead(url);
        if (!source)
            return refusedFile(tr("Could not open that file."));
        const QByteArray head = source->peek(8);
        if (head == QByteArrayLiteral("DRIFTFX\0")) {
            AddonFileInfo info = inspectUserPackage(url);
            info.type = QStringLiteral("driftfx");
            return info;
        }
        if (head == QByteArrayLiteral("DRIFTPKG"))
            m_addonFileType = QStringLiteral("driftpkg");
        else if (drift::zip::looksLikeZip(head))
            m_addonFileType = QStringLiteral("zip");
        else
            return refusedFile(tr("This is not a Drift addon, a .driftfx or a Drift Forge zip."));

        if (url.isLocalFile()) {
            path = url.toLocalFile();
        } else {
            // Staged locally: both readers seek, which a content:// URI does not reliably support.
            path = QDir(addonDownloadCacheDir()).filePath(QStringLiteral("addon-import.") + m_addonFileType);
            QFile out(path);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return refusedFile(tr("Could not read that file."));
            while (!source->atEnd()) {
                const QByteArray chunk = source->read(1 << 20);
                if (chunk.isEmpty() || out.write(chunk) != chunk.size()) {
                    out.close();
                    QFile::remove(path);
                    return refusedFile(tr("Could not read that file."));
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
                        return refusedFile(tr("Could not read that file."));
                    const QString id = effect.value(QStringLiteral("id")).toString(folder);
                    m_userPackagePath = staged;
                    m_userPackageZipFolder = folder;
                    m_userPackageZipKind = kind;
                    m_userPackageZipName = effect.value(QStringLiteral("displayName")).toString(id);
                    AddonFileInfo out;
                    out.type = QStringLiteral("driftfx");
                    out.id = id;
                    out.folder = folder;
                    out.name = m_userPackageZipName;
                    out.kind = kind;
                    out.version = meta.value(QStringLiteral("version")).toString();
                    out.author = meta.value(QStringLiteral("author")).toString();
                    out.description = effect.value(QStringLiteral("description")).toString();
                    return out;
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
        return refusedFile(tr("Drift cannot use this file: %1.").arg(info ? compatible.error() : error));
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

    AddonFileInfo out;
    out.type = m_addonFileType;
    out.name = m_addonFileName;
    out.version = info->version;
    out.author = info->author;
    out.description = info->description;
    out.nativeCode = hasNativeCode(*info);
    out.replaces = replaces;
    return out;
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

QList<AddonCustomEffect> AddonManager::customEffects() const
{
    QList<AddonCustomEffect> out;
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
            AddonCustomEffect effect;
            effect.kind = QString(kind);
            effect.folder = folder;
            effect.name = json.value(QStringLiteral("displayName")).toString(folder);
            effect.description = json.value(QStringLiteral("description")).toString();
            effect.category = json.value(QStringLiteral("category")).toString();
            effect.thumbnail = thumbnail;
            out.append(effect);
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
