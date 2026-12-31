#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <span>

// Where every file Drift owns goes. A site that needs a Drift-owned folder asks for its Location
// here instead of working the folder out from QStandardPaths: that keeps the paths in one table,
// and lets the Settings > Storage screen sort every folder into a category without a second list.
// Adding a folder means adding a Location and a table row in StorageManager.cpp.
namespace drift::storage {

enum class Root {
    Cache,        // the cache folder the user picked, or DefaultCache
    DefaultCache, // the platform's cache folder, whatever folder the user picked
    AppData,      // the platform's app data folder
    AppLocalData, // the platform's app local data folder (the same as AppData but on Windows)
};

// What the storage screen reports a folder's files as.
//   ProjectData  files the "unused project data" sweep may delete once no project names them. Only
//                folders that hold nothing but files a project can point at belong here.
//   Reversed     the reversed-clip proxies.
//   Addons       installed add-ons and their downloads; the add-on registry says which of the
//                folders under it can be downloaded again, the rest count as OtherData.
enum class Category {
    Thumbnails,
    RenderCache,
    Reversed,
    OtherCache,
    Addons,
    ProjectData,
    OtherData,
};

// Roots first, then one value per folder. Keep the order of the table in StorageManager.cpp.
enum class Location {
    CacheRoot,
    AppDataRoot,
    AppLocalDataRoot,

    // Cache
    Thumbnails,
    TitleTemplateThumbs,
    Bakes,
    Depth,
    Scenes,
    RhythmStems,
    DotLottie,
    PreviewMedia,
    QmlHttp,
    MarketplaceHttp,
    Updates,
    AgentImages,
    Staged,
    Farm,
    FarmMedia,

    // App data: files a project can name
    Projects,
    Mattes,
    FaceTracks,
    Denoised,
    Stems,
    Stabilization,
    GeneratedAudio,

    // App data: the rest
    Reversed,
    Imports,
    Lottie,
    Templates,
    Thumbs,
    History,
    Recovery,
    PendingSaves,
    Backups,
    RenderQueue,
    Instances,
    FaceSwapSources,
    FaceProps,
    Voices,
    Exports,
    ForgeDrafts,
    ForgeProjects,
    Themes,
    Sfx,
    DriftAssets,
    Marketplace,
    Addons,
    RestoreModels,
    Stickers,
    Looks,
    UserFonts,
    Emoji,
    Shapes,
    EffectTemplates,
    Procedurals,
    TextStyles,
    TitleTemplates,
    TextAnimations,
    Ears, // imported head filters for 3D sound

    // App local data
    Logs,
    Crashes,

    Count_,
};

struct LocationInfo
{
    Location location;
    Root root;
    const char *subfolder; // relative to the root, "/"-separated; empty for the root itself
    Category category;
};

// Every Location, in enum order.
std::span<const LocationInfo> locations();
const LocationInfo &info(Location location);

// A Location's folder relative to its root, for the stores that take an injectable root (tests
// point them at a temporary one). Empty for the roots.
QString subfolder(Location location);

// Resolved once per process so every subsystem agrees on the root for the whole session; a
// changed "storage/cacheDir" setting only applies after a restart. Must not be called before
// QCoreApplication's organization/application names are set, since QSettings keys off them.
// The cache lives in an app-named subfolder of the picked folder, so "Clear cache" can never
// wipe unrelated files when the user picks something like ~/Videos.
QString customCacheRoot(const QString &picked);
// The cache root when no folder is picked; unlike the resolved root it is read every time.
QString defaultCacheRoot();

// The path of a Location. Never touches the disk (a custom cache folder is created once, when the
// cache root is resolved). Empty when its root is. The app data roots are not memoized: tests
// switch QStandardPaths test mode and the application names at run time.
QString dir(Location location);
// Every folder app data is looked up in, the writable one first (the system data folders come after
// it). For a lookup that should find a file the user or the platform put in any of them.
QStringList appDataDirs();
// Like dir(), and creates the folder. Empty when that fails.
QString ensureDir(Location location);
// A fresh path in ensureDir(location): prefix, a uuid, suffix. Empty when the folder is.
QString newFile(Location location, const QString &prefix, const QString &suffix);

} // namespace drift::storage
