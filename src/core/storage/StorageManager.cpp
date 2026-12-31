#include "core/storage/StorageManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

#include <array>

namespace drift::storage {
namespace {

constexpr Root C = Root::Cache;
constexpr Root DC = Root::DefaultCache;
constexpr Root A = Root::AppData;
constexpr Root L = Root::AppLocalData;
constexpr Category Th = Category::Thumbnails;
constexpr Category Rc = Category::RenderCache;
constexpr Category Rv = Category::Reversed;
constexpr Category Oc = Category::OtherCache;
constexpr Category Ad = Category::Addons;
constexpr Category Pd = Category::ProjectData;
constexpr Category Od = Category::OtherData;

// The one list of folders. Where a path differs by platform the row says so; no row may change a
// path an existing project could already name.
//
// Folders of the cache that something running owns (network disk caches, an update download, this
// session's agent pictures, a document being copied in or out, the farm's store) are OtherData:
// "Clear cache" must not touch them.
//
// ProjectData is the set the "unused project data" sweep may delete from. Keep it to exactly:
// projects, mattes, facetracks, denoised, stems, stabilization, generated-audio and cache/depth.
// Never imports, recovery, pending-saves, history or voices.
constexpr std::array<LocationInfo, size_t(Location::Count_)> kTable{{
    {Location::CacheRoot, C, "", Oc},
    {Location::AppDataRoot, A, "", Od},
    {Location::AppLocalDataRoot, L, "", Od},

    {Location::Thumbnails, C, "thumbnails", Th},
    // Reads CacheLocation and not the cache root, as it always has.
    {Location::TitleTemplateThumbs, DC, "title-template-thumbs", Th},
    {Location::Bakes, C, "bakes", Rc},
    // Clips name their depth map by path, so this is not a plain cache.
    {Location::Depth, C, "depth", Pd},
    {Location::Scenes, C, "scenes", Oc},
    {Location::RhythmStems, C, "rhythm-stems", Oc},
    {Location::DotLottie, C, "dotlottie", Oc},
    {Location::PreviewMedia, C, "preview-media", Oc},
    {Location::QmlHttp, C, "qml-http", Od},
    {Location::MarketplaceHttp, C, "marketplace", Od},
    {Location::Updates, C, "updates", Od},
    {Location::AgentImages, C, "agent-images", Od},
    {Location::Staged, C, "staged", Od},
    {Location::Farm, C, "farm", Od},
    {Location::FarmMedia, C, "farm-media", Od},

    // projects/ holds a folder per project, the others loose files: it stays first of this group.
    {Location::Projects, A, "projects", Pd},
    {Location::Mattes, A, "mattes", Pd},
    {Location::FaceTracks, A, "facetracks", Pd},
    {Location::Denoised, A, "denoised", Pd},
    {Location::Stems, A, "stems", Pd},
    {Location::Stabilization, A, "stabilization", Pd},
    {Location::GeneratedAudio, A, "generated-audio", Pd},

#ifdef Q_OS_ANDROID
    // The cache, not app data: there app data is the app's files dir, which Settings reports as app
    // data and which the platform's storage reclaim never touches, so the user had no way to get
    // these bytes back short of clearing the whole app.
    {Location::Reversed, C, "reversed", Rv},
#else
    {Location::Reversed, A, "reversed", Rv},
#endif
    // Copies of SAF documents. App data and not cache: a saved project points straight at these
    // files, and Android reclaims the cache under storage pressure.
    {Location::Imports, A, "imports", Od},
    {Location::Lottie, A, "lottie", Od},
    {Location::Templates, A, "templates", Od},
    {Location::Thumbs, A, "thumbs", Od},
    {Location::History, A, "history", Od},
    {Location::Recovery, A, "recovery", Od},
    {Location::PendingSaves, A, "pending-saves", Od},
    {Location::Backups, A, "backups", Od},
    {Location::RenderQueue, A, "render-queue", Od},
    {Location::Instances, A, "instances", Od},
    {Location::FaceSwapSources, A, "faceswapsources", Od},
    {Location::FaceProps, A, "face-props", Od},
    {Location::Voices, A, "voices", Od},
    {Location::Exports, A, "exports", Od},
    {Location::ForgeDrafts, A, "forge-drafts", Od},
    {Location::ForgeProjects, A, "forge-projects", Od},
    {Location::Themes, A, "themes", Od},
    {Location::Sfx, A, "sfx", Od},
    {Location::DriftAssets, A, "drift-assets", Od},
    {Location::Marketplace, A, "marketplace", Od},
    {Location::Addons, A, "addons", Ad},
    {Location::RestoreModels, A, "models/restore", Od},
    {Location::Stickers, A, "stickers", Od},
    {Location::Looks, A, "looks", Od},
    {Location::UserFonts, A, "fonts/user", Od},
    {Location::Emoji, A, "emoji", Od},
    {Location::Shapes, A, "shapes", Od},
    {Location::EffectTemplates, A, "effect-templates", Od},
    {Location::Procedurals, A, "procedurals", Od},
    {Location::TextStyles, A, "text-styles", Od},
    {Location::TitleTemplates, A, "title-templates", Od},
    {Location::TextAnimations, A, "text-animations", Od},
    {Location::Ears, A, "ears", Od},

    {Location::Logs, L, "logs", Od},
    {Location::Crashes, L, "crashes", Od},
}};

constexpr bool tableInOrder()
{
    for (size_t i = 0; i < kTable.size(); ++i) {
        if (size_t(kTable[i].location) != i)
            return false;
    }
    return true;
}
static_assert(tableInOrder(), "kTable must list the Locations in enum order");

QString cacheRoot()
{
    static const QString root = [] {
        const QString custom = QSettings().value(QStringLiteral("storage/cacheDir")).toString().trimmed();
        if (!custom.isEmpty() && QDir().mkpath(customCacheRoot(custom)))
            return customCacheRoot(custom);
        return defaultCacheRoot();
    }();
    return root;
}

QString rootPath(Root root)
{
    switch (root) {
    case Root::Cache:
        return cacheRoot();
    case Root::DefaultCache:
        return defaultCacheRoot();
    case Root::AppData:
        return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    case Root::AppLocalData:
        return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    }
    return {};
}

} // namespace

std::span<const LocationInfo> locations()
{
    return kTable;
}

const LocationInfo &info(Location location)
{
    return kTable[size_t(location)];
}

QString subfolder(Location location)
{
    return QString::fromLatin1(info(location).subfolder);
}

QString customCacheRoot(const QString &picked)
{
    return QDir::cleanPath(picked + QLatin1Char('/') + QCoreApplication::applicationName());
}

QString defaultCacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
}

QString dir(Location location)
{
    const LocationInfo &row = info(location);
    const QString root = rootPath(row.root);
    if (root.isEmpty() || !*row.subfolder)
        return root;
    return QDir(root).filePath(QLatin1String(row.subfolder));
}

QStringList appDataDirs()
{
    return QStandardPaths::standardLocations(QStandardPaths::AppDataLocation);
}

QString ensureDir(Location location)
{
    const QString path = dir(location);
    return !path.isEmpty() && QDir().mkpath(path) ? path : QString();
}

QString newFile(Location location, const QString &prefix, const QString &suffix)
{
    const QString folder = ensureDir(location);
    if (folder.isEmpty())
        return {};
    return QDir(folder).filePath(prefix + QUuid::createUuid().toString(QUuid::WithoutBraces) + suffix);
}

} // namespace drift::storage
