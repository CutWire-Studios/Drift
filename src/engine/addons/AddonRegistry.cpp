#include "engine/addons/AddonRegistry.h"

#include "core/base/Json.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStandardPaths>

#include <optional>

namespace drift::addon {

// Not in the anonymous namespace: Glaze reflects them, which needs linkage.
namespace wire {

struct RegistryProvide
{
    QString kind;
    QString root;
};

struct RegistryEntry
{
    QString id;
    QString version;
    QString name;
    QString installedAt;
    quint64 sizeBytes{};
    std::optional<bool> unofficial;
    QList<RegistryProvide> provides;
};

struct RegistryFile
{
    int schema{};
    QList<RegistryEntry> addons;
};

} // namespace wire

namespace {

using namespace wire;

constexpr int kRegistrySchema = 1;

QMutex g_mutex;
QList<InstalledAddon> g_addons;
bool g_initialized = false;
bool g_safeMode = false;
QString g_addonsDirOverride;
QString g_systemDirOverride;

QString registryFilePath(const QString &root)
{
    return QDir(root).filePath(QStringLiteral("installed.json"));
}

// `root` is the addons directory the entry was recorded in: the user's or the system one.
InstalledAddon parseEntry(const RegistryEntry &entry, const QString &root)
{
    InstalledAddon addon;
    addon.id = entry.id;
    addon.version = entry.version;
    addon.name = entry.name;
    addon.installedAt = QDateTime::fromString(entry.installedAt, Qt::ISODate);
    addon.sizeBytes = entry.sizeBytes;
    addon.unofficial = entry.unofficial.value_or(false);
    addon.dir = QDir(root).filePath(addon.id);

    const QDir installDir(addon.dir);
    for (const RegistryProvide &entryProvide : entry.provides) {
        InstalledProvide provide;
        provide.kind = entryProvide.kind;
        provide.root = installDir.filePath(entryProvide.root);
        if (!provide.kind.isEmpty())
            addon.provides.append(provide);
    }
    return addon;
}

RegistryEntry serializeEntry(const InstalledAddon &addon)
{
    const QDir installDir(addonInstallDir(addon.id));
    RegistryEntry entry;
    entry.id = addon.id;
    entry.version = addon.version;
    entry.name = addon.name;
    entry.installedAt = addon.installedAt.toString(Qt::ISODate);
    entry.sizeBytes = addon.sizeBytes;
    for (const InstalledProvide &provide : addon.provides) {
        // Stored relative so a moved or renamed AppData directory still resolves.
        entry.provides.append({provide.kind, installDir.relativeFilePath(provide.root)});
    }
    if (addon.unofficial)
        entry.unofficial = true;
    return entry;
}

void scanCustomLocked()
{
    const QDir root(customAddonsDir());
    const QStringList folders = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &folder : folders) {
        // A zip install in progress, or one a crash left behind.
        if (folder.endsWith(QLatin1String(".partial")))
            continue;
        const QDir dir(root.filePath(folder));
        QFile file(dir.filePath(QStringLiteral("manifest.json")));
        if (!file.open(QIODevice::ReadOnly))
            continue;

        const auto info = parseFolderManifest(file.readAll());
        if (!info) {
            qWarning() << "AddonRegistry: skipping custom addon" << dir.path() << "—" << info.error();
            continue;
        }
        if (const auto compatible = checkCompatible(*info); !compatible) {
            qWarning() << "AddonRegistry: skipping custom addon" << dir.path() << "—" << compatible.error();
            continue;
        }
        const bool taken = std::any_of(g_addons.cbegin(), g_addons.cend(),
                                       [&](const InstalledAddon &a) { return a.id == info->id; });
        if (taken) {
            qWarning() << "AddonRegistry: skipping custom addon" << dir.path() << "— id" << info->id
                       << "is already installed";
            continue;
        }

        InstalledAddon addon;
        addon.id = info->id;
        addon.version = info->version;
        addon.name = info->name.isEmpty() ? info->id : info->name;
        addon.installedAt = QFileInfo(file).lastModified();
        addon.sizeBytes = info->installedSize;
        addon.dir = dir.absolutePath();
        addon.unofficial = true;
        addon.custom = true;
        for (const PackageProvide &provide : info->provides)
            addon.provides.append({provide.kind, dir.filePath(provide.root)});
        g_addons.append(addon);
    }
}

void readRegistryLocked(const QString &addonsRoot, bool system)
{
    QFile file(registryFilePath(addonsRoot));
    if (!file.open(QIODevice::ReadOnly))
        return; // no addons installed yet — a normal state

    const auto registry = drift::json::readTolerant<RegistryFile>(file.readAll());
    if (!registry) {
        qWarning() << "AddonRegistry: ignoring" << file.fileName() << "-" << registry.error();
        return;
    }
    if (registry->schema != kRegistrySchema)
        return;

    for (const RegistryEntry &entry : registry->addons) {
        InstalledAddon addon = parseEntry(entry, addonsRoot);
        // An entry whose directory was deleted behind our back is stale, not fatal.
        if (addon.id.isEmpty() || !QDir(addon.dir).exists())
            continue;
        // Read last, so an id the user installed or updated themselves shadows the baked-in copy.
        if (system) {
            const bool taken = std::any_of(g_addons.cbegin(), g_addons.cend(),
                                           [&](const InstalledAddon &a) { return a.id == addon.id; });
            if (taken)
                continue;
            addon.system = true;
        }
        g_addons.append(addon);
    }
}

void rebuildLocked()
{
    g_addons.clear();
    g_initialized = true;
    if (g_safeMode)
        return;
    readRegistryLocked(addonsDir(), false);
    scanCustomLocked();
    // While addonsDir() is redirected the system root is usually what is being filled; reading it
    // as well would list every addon twice and make the install think it already had them.
    if (g_addonsDirOverride.isEmpty()) {
        const QString system = systemAddonsDir();
        if (!system.isEmpty() && QDir::cleanPath(system) != QDir::cleanPath(addonsDir()))
            readRegistryLocked(system, true);
    }
}

void ensureLoadedLocked()
{
    if (!g_initialized)
        rebuildLocked();
}

[[nodiscard]] Expected<> writeRegistryLocked()
{
    if (!QDir().mkpath(addonsDir()))
        return std::unexpected(QStringLiteral("cannot create %1").arg(addonsDir()));

    RegistryFile registry;
    registry.schema = kRegistrySchema;
    for (const InstalledAddon &addon : std::as_const(g_addons)) {
        if (!addon.custom && !addon.system)
            registry.addons.append(serializeEntry(addon));
    }

    QSaveFile file(registryFilePath(addonsDir()));
    if (!file.open(QIODevice::WriteOnly) || file.write(drift::json::write(registry, true)) < 0
        || !file.commit()) {
        return std::unexpected(QStringLiteral("cannot write installed.json: %1").arg(file.errorString()));
    }
    return {};
}

} // namespace

QString addonsDir()
{
    if (!g_addonsDirOverride.isEmpty())
        return g_addonsDirOverride;
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(base).filePath(QStringLiteral("addons"));
}

QString addonInstallDir(const QString &id)
{
    return QDir(addonsDir()).filePath(id);
}

QString addonDownloadCacheDir()
{
    return QDir(addonsDir()).filePath(QStringLiteral("cache"));
}

QString customAddonsDir()
{
    return QDir(addonsDir()).filePath(QStringLiteral("custom"));
}

QString systemAddonsDir()
{
    if (!g_systemDirOverride.isEmpty())
        return g_systemDirOverride;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    // A Linux install has a prefix with share/ beside bin/ (/usr, /opt/drift), and a container
    // image built from one is read-only for the user who runs it: the place to bake addons in so a
    // fresh container needs no download. Windows and macOS installs are self-contained bundles
    // with no shared data prefix anyone fills, and an Android APK has nothing beside its binary.
    const QString appDir = QCoreApplication::applicationDirPath();
    if (appDir.isEmpty())
        return {};
    return QDir::cleanPath(QDir(appDir).filePath(QStringLiteral("../share/drift/addons")));
#else
    return {};
#endif
}

void setAddonsDir(const QString &dir)
{
    QMutexLocker lock(&g_mutex);
    g_addonsDirOverride = dir.isEmpty() ? QString() : QDir(dir).absolutePath();
    g_initialized = false;
}

void setSystemAddonsDir(const QString &dir)
{
    QMutexLocker lock(&g_mutex);
    g_systemDirOverride = dir.isEmpty() ? QString() : QDir(dir).absolutePath();
    g_initialized = false;
}

const QList<InstalledAddon> &installedAddons()
{
    QMutexLocker lock(&g_mutex);
    ensureLoadedLocked();
    return g_addons;
}

const InstalledAddon *installedAddon(const QString &id)
{
    QMutexLocker lock(&g_mutex);
    ensureLoadedLocked();
    for (const InstalledAddon &addon : std::as_const(g_addons)) {
        if (addon.id == id)
            return &addon;
    }
    return nullptr;
}

QStringList addonRootsForKind(const QString &kind)
{
    QMutexLocker lock(&g_mutex);
    ensureLoadedLocked();

    QStringList roots;
    for (const InstalledAddon &addon : std::as_const(g_addons)) {
        for (const InstalledProvide &provide : addon.provides) {
            if (provide.kind == kind && QDir(provide.root).exists())
                roots.append(provide.root);
        }
    }
    return roots;
}

const InstalledAddon *addonForPath(const QString &path)
{
    if (path.isEmpty())
        return nullptr;

    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());

    QMutexLocker lock(&g_mutex);
    ensureLoadedLocked();
    for (const InstalledAddon &addon : std::as_const(g_addons)) {
        const QString root = QDir::cleanPath(addon.dir);
        if (clean == root || clean.startsWith(root + QLatin1Char('/')))
            return &addon;
    }
    return nullptr;
}

void setSafeMode(bool on)
{
    QMutexLocker lock(&g_mutex);
    g_safeMode = on;
    g_initialized = false;
}

void reloadAddonRegistry()
{
    QMutexLocker lock(&g_mutex);
    rebuildLocked();
}

Expected<> recordInstalledAddon(const PackageInfo &info, bool unofficial)
{
    QMutexLocker lock(&g_mutex);
    if (g_safeMode)
        return std::unexpected(QStringLiteral("add-ons are disabled in safe mode"));
    ensureLoadedLocked();

    InstalledAddon addon;
    addon.id = info.id;
    addon.version = info.version;
    addon.name = info.name;
    addon.installedAt = QDateTime::currentDateTimeUtc();
    addon.sizeBytes = info.installedSize;
    addon.dir = addonInstallDir(info.id);
    addon.unofficial = unofficial;
    const QDir installDir(addon.dir);
    for (const PackageProvide &provide : info.provides)
        addon.provides.append({provide.kind, installDir.filePath(provide.root)});

    // A custom folder of the same id would otherwise shadow nothing yet still list twice.
    g_addons.removeIf([&](const InstalledAddon &a) { return a.custom && a.id == info.id; });
    const auto existing = std::find_if(g_addons.begin(), g_addons.end(),
                                       [&](const InstalledAddon &a) { return a.id == info.id; });
    if (existing != g_addons.end())
        *existing = addon;
    else
        g_addons.append(addon);

    return writeRegistryLocked();
}

Expected<> forgetInstalledAddon(const QString &id)
{
    QMutexLocker lock(&g_mutex);
    if (g_safeMode)
        return std::unexpected(QStringLiteral("add-ons are disabled in safe mode"));
    ensureLoadedLocked();

    // A system copy is not ours to forget; it shows again once the registry is reloaded.
    g_addons.removeIf([&](const InstalledAddon &addon) { return addon.id == id && !addon.system; });
    return writeRegistryLocked();
}

} // namespace drift::addon
