#pragma once

#include "engine/packages/procedurals/ProceduralPackageLoader.h"

#include <QList>
#include <QString>
#include <QStringList>

// Every procedural package the app can use: the library (addons, the build, <AppData>/procedurals)
// and, ahead of it, the packages a project carries. Two projects may carry different packages under
// one id, so each project is looked up through its own folder.
//
// Snapshots are returned by value so a reload on another thread cannot invalidate them.

// The open project's packages and the library's.
const QList<drift::ProceduralPackage> proceduralCatalog();
// Empty (valid == false, id empty) when the id is unknown.
drift::ProceduralPackage proceduralForId(const QString &id);
bool hasProcedural(const QString &id);
QStringList proceduralIds();

// As `projectId` sees it. A project that was never registered is taken for the open one.
drift::ProceduralPackage proceduralForId(const QString &id, const QString &projectId);
// The library alone.
QList<drift::ProceduralPackage> libraryProcedurals();
drift::ProceduralPackage libraryProceduralForId(const QString &id);

// The folder project `projectId` carries its packages in; it need not exist yet. The registration
// outlives the project being open, so an export still running keeps drawing its own packages.
//
// A project's package whose content this device has not accepted (ProceduralTrust) comes out of the
// catalog with codeWithheld set and without its Lua and shaders, so no caller can run them. With
// `runUnaccepted` they are kept, and named in one warning: for a render someone started by hand.
void registerProceduralProject(const QString &projectId, const QString &root, bool runUnaccepted = false);
void unregisterProceduralProject(const QString &projectId);
// Registers it and makes it the open project; an empty id leaves none open.
void setActiveProceduralProject(const QString &projectId, const QString &root);
QString activeProceduralProject();
// The open project's package folder, empty when none is open.
QString activeProceduralRoot();

// The packages with codeWithheld set, of the open project or of `projectId`.
QList<drift::ProceduralPackage> withheldProcedurals();
QList<drift::ProceduralPackage> withheldProcedurals(const QString &projectId);
// Accepts what withheldProcedurals() lists for the open project, for this device, and has the
// projects rescanned. Content that changed on disk since it was listed is not covered.
void acceptWithheldProcedurals();

// Whether a package in `root`, the package folder of any project, would come out withheld.
bool hasWithheldProcedurals(const QString &root);

// Shows `package` in place of the open project's own package with that id, without reading or writing
// any file: how an edit reaches the preview before it is saved. Load it with
// ProceduralPackageStore::loadProjectPackage(dir, &error, overrides). It is used from the next frame
// on; a frame, or a ProceduralCatalogPin, that has the old version keeps it.
//
// It lasts until the project's folder is read again - by reloadProceduralCatalog(), or because the
// project was opened, saved elsewhere or got another id - and then the files win. So write them before
// any of those, and show the package again once they are written, in case a reload came first.
//
// False, with nothing changed, when the package is invalid or the open project has none in that folder
// under that id. So an edit that arrives after a project switch goes nowhere, and a library package has
// to be copied into the project first. Also false while that package has codeWithheld set.
bool replaceProceduralPackage(const drift::ProceduralPackage &package);

// What `projectId` sees now, live edits included, kept under an id of its own while this object lives:
// neither an edit nor a reload reaches it. For work that must draw one version throughout, such as an
// export; give its copy of the project this id.
class ProceduralCatalogPin
{
public:
    explicit ProceduralCatalogPin(const QString &projectId);
    ~ProceduralCatalogPin();
    ProceduralCatalogPin(const ProceduralCatalogPin &) = delete;
    ProceduralCatalogPin &operator=(const ProceduralCatalogPin &) = delete;

    QString projectId() const { return m_id; }

private:
    QString m_id;
};

// Rescan the library from the given roots (or ProceduralPackageLoader::defaultSearchPaths() when
// empty), and every registered project folder. Pinned ones stay as they are.
void reloadProceduralCatalog(const QStringList &packageRoots = {});
