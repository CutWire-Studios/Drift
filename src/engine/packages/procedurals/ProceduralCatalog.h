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

// Rescan the library from the given roots (or ProceduralPackageLoader::defaultSearchPaths() when
// empty), and every registered project folder.
void reloadProceduralCatalog(const QStringList &packageRoots = {});
