#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"
#include "engine/packages/procedurals/ProceduralPackageLoader.h"

#include <QFileInfoList>
#include <QList>
#include <QString>
#include <QStringList>

namespace drift {
class Project;
}

// Procedural packages as folders on disk: the user's library (<AppData>/procedurals), and the
// procedurals/ folder a project carries. A project folder can come from someone else's machine, so
// everything here that reads one refuses symlinks, odd names and implausible counts or sizes.
namespace ProceduralPackageStore {

inline constexpr int kMaxPackages = 256;
inline constexpr int kMaxPackageFiles = 160; // shader pairs, includes, assets and the few single files
inline constexpr qint64 kMaxPackageBytes = 96 * 1024 * 1024;

// The folder name, inside a project's own folder.
QString folderName();

// The user's library, whether or not it exists.
QString libraryRoot();
// A user package as opposed to one an addon or the build provides: it has to travel with a project.
bool isUserPackageDir(const QString &packageDir);

// One path segment that is safe to create on every platform we ship.
bool isSafeName(const QString &name);
// isSafeName, and of a type a package can contain (scripts, shaders, images, models, text).
bool isPackageFileName(const QString &name);

// "procedurals/<folder>/<file>" with names that pass the two above: how a bundle and a render farm
// name a package's file.
bool isPackagePath(const QString &path);

// The files of a package folder a project may carry, or the reason it may not carry the folder.
[[nodiscard]] Expected<QFileInfoList> packageFiles(const QString &packageDir);
// Package folders of a project root that pass packageFiles, by name. Others are logged and left out.
QStringList packageDirs(const QString &root);
// One of packageDirs, loaded as part of a project: it may not name a file outside its own folder, and
// with assets its sourceHash covers the folder too, since another project can hold different ones
// under the same id, sizes and times. The rest are ProceduralPackageLoader::loadPackage's.
drift::ProceduralPackage loadProjectPackage(const QString &packageDir, QString *errorOut = nullptr,
                                            const ProceduralPackageLoader::Overrides &overrides = {},
                                            bool hashContent = false);
// loadProjectPackage for all of packageDirs. Others are logged and left out.
QList<drift::ProceduralPackage> loadProjectPackages(const QString &root);

// Same file names with the same bytes.
bool samePackage(const QString &dirA, const QString &dirB);

// The folder name package `id` has, or would get, in `root`: the one already holding the id, else
// `wanted`, numbered when another package has it.
QString folderFor(const QString &root, const QString &id, const QString &wanted);

// Copies a package into `root`, replacing the folder that holds the same id there. A folder with
// the same contents is left alone, modification times included. Never writes to packageDir.
[[nodiscard]] Expected<QString> copyPackage(const QString &packageDir, const QString &root);
// copyPackage for every package under `from`. Reports the first failure after trying them all.
[[nodiscard]] Expected<> copyAll(const QString &from, const QString &root);

// Copies the user packages the project's clips use, and `root` does not have, into it. Returns
// whether it added any; the catalog has to be reloaded then.
[[nodiscard]] Expected<bool> adoptUsedPackages(const drift::Project &project, const QString &root);

// Whether the timeline `project` has open draws, between the two times, a 3D scene whose code is
// waiting for permission (ProceduralPackage::codeWithheld), inside its composite clips too.
bool drawsWithheldCode(const drift::Project &project, drift::TimeUs startUs, drift::TimeUs endUs);

} // namespace ProceduralPackageStore
