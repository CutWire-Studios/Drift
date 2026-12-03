#pragma once

#include "engine/addons/AddonPackage.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

// What is installed, and where. Addons unpack under <AppDataLocation>/addons/<id>/ and are
// recorded in addons/installed.json; the catalogs then pick them up through
// PackageSearchPaths::defaultSearchPaths(), which appends addonRootsForKind() to its usual roots.
// On Linux a read-only system root (systemAddonsDir()) is read as well, laid out the same way;
// installs, updates and removals only ever touch the user root, which wins on a shared id.
//
// This lives in driftengine deliberately: reading the registry must work in tools/ and tests/
// with no network stack. Downloading is the app layer's job (src/app/online/addons/AddonManager).

namespace drift::addon {

struct InstalledProvide
{
    QString kind;
    QString root; // absolute, already joined onto the install directory
};

struct InstalledAddon
{
    QString id;
    QString version;
    QString name;
    QDateTime installedAt;
    quint64 sizeBytes{};
    QList<InstalledProvide> provides;
    QString dir; // absolute install directory
    // Installed from a file whose signature is not the Drift team's.
    bool unofficial = false;
    // Found in customAddonsDir() rather than recorded in installed.json. Always unofficial.
    bool custom = false;
    // Recorded in systemAddonsDir()'s installed.json: read-only, so it cannot be removed.
    bool system = false;
};

QString addonsDir();                              // <AppDataLocation>/addons
QString addonInstallDir(const QString &id);       // <addonsDir>/<id>
QString addonDownloadCacheDir();                  // <addonsDir>/cache
// <addonsDir>/custom: one folder per addon, each with a manifest.json (see parseFolderManifest).
// Scanned on every registry rebuild, so dropping a folder in and rebuilding is the whole install.
QString customAddonsDir();
// <prefix>/share/drift/addons beside a Linux install (prefix = the binary's parent directory),
// filled at image build time by `drift --headless --install-addons --addons-root`. Empty where
// there is no such root.
QString systemAddonsDir();

// Point addonsDir() somewhere else for this process; `--install-addons --addons-root` uses it to
// fill a system root. The system root is not read while set, since it is usually the target.
// Call before the first lookup.
void setAddonsDir(const QString &dir);
// Tests only: read the system root from `dir` instead.
void setSystemAddonsDir(const QString &dir);

const QList<InstalledAddon> &installedAddons();
const InstalledAddon *installedAddon(const QString &id);

// Absolute content roots contributed by installed addons for a kind, in install order.
QStringList addonRootsForKind(const QString &kind);

// The installed addon whose install directory contains `path`, or nullptr. Traces a catalog entry
// (an effect's packageDir, a font's packageDir, a sticker's file) back to what provided it.
const InstalledAddon *addonForPath(const QString &path);

void reloadAddonRegistry();

// Safe mode, for one session: the registry reads as empty, so no addon content is found or
// loaded, and writes are refused so installed.json is not replaced by that empty view. Call
// before the first lookup.
void setSafeMode(bool on);

// Record or drop an entry and rewrite installed.json atomically. Both refresh the in-memory
// registry on success; callers still need to reload the affected catalog.
[[nodiscard]] Expected<> recordInstalledAddon(const PackageInfo &info, bool unofficial = false);
[[nodiscard]] Expected<> forgetInstalledAddon(const QString &id);

} // namespace drift::addon
