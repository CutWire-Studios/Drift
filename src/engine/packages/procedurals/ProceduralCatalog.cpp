#include "engine/packages/procedurals/ProceduralCatalog.h"

#include "engine/packages/procedurals/ProceduralPackageStore.h"

#include <QDir>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace {

struct Catalog
{
    QList<drift::ProceduralPackage> packages;
    QHash<QString, qsizetype> index;
    bool scanned = false;

    void set(const QList<drift::ProceduralPackage> &list)
    {
        packages = list;
        std::sort(packages.begin(), packages.end(), [](const drift::ProceduralPackage &a, const drift::ProceduralPackage &b) {
            return a.order != b.order ? a.order < b.order : a.id < b.id;
        });
        index.clear();
        for (qsizetype i = 0; i < packages.size(); ++i)
            index.insert(packages.at(i).id, i);
        scanned = true;
    }
    drift::ProceduralPackage find(const QString &id) const
    {
        const auto it = index.constFind(id);
        return it == index.constEnd() ? drift::ProceduralPackage{} : packages.at(it.value());
    }
};

struct ProjectCatalog
{
    QString root;
    bool pinned = false; // never scanned again
    Catalog merged; // the project's packages, then the library's it does not replace
};

QMutex g_mutex;
Catalog g_library;
QHash<QString, ProjectCatalog> g_projects;
QString g_activeProject;

void scanLibraryLocked(const QStringList &packageRoots)
{
    g_library.set(ProceduralPackageLoader::scanDirectories(
        packageRoots.isEmpty() ? ProceduralPackageLoader::defaultSearchPaths() : packageRoots));
}

const Catalog &libraryLocked()
{
    if (!g_library.scanned)
        scanLibraryLocked({});
    return g_library;
}

const Catalog &catalogLocked(const QString &projectId)
{
    auto it = g_projects.find(projectId);
    if (it == g_projects.end())
        it = g_projects.find(g_activeProject);
    if (it == g_projects.end())
        return libraryLocked();
    if (it->merged.scanned)
        return it->merged;

    QList<drift::ProceduralPackage> list = ProceduralPackageStore::loadProjectPackages(it->root);
    QSet<QString> own;
    for (const drift::ProceduralPackage &package : std::as_const(list))
        own.insert(package.id);
    for (const drift::ProceduralPackage &package : libraryLocked().packages) {
        if (!own.contains(package.id))
            list.append(package);
    }
    it->merged.set(list);
    return it->merged;
}

void registerLocked(const QString &projectId, const QString &root)
{
    ProjectCatalog &project = g_projects[projectId];
    project.root = root;
    project.merged.scanned = false;
}

} // namespace

void reloadProceduralCatalog(const QStringList &packageRoots)
{
    QMutexLocker lock(&g_mutex);
    scanLibraryLocked(packageRoots);
    for (ProjectCatalog &project : g_projects) {
        if (!project.pinned)
            project.merged.scanned = false;
    }
}

bool replaceProceduralPackage(const drift::ProceduralPackage &package)
{
    QMutexLocker lock(&g_mutex);
    const auto project = g_projects.find(g_activeProject);
    if (!package.valid || project == g_projects.end())
        return false;
    QList<drift::ProceduralPackage> list = catalogLocked(g_activeProject).packages;
    const QString dir = QDir::cleanPath(package.packageDir);
    // The library's packages are listed too, and those are other projects' as well.
    if (project->root.isEmpty() || !dir.startsWith(QDir::cleanPath(project->root) + QLatin1Char('/')))
        return false;
    const auto current = std::find_if(list.begin(), list.end(), [&](const drift::ProceduralPackage &own) {
        return own.id == package.id && QDir::cleanPath(own.packageDir) == dir;
    });
    if (current == list.end())
        return false;
    *current = package;
    project->merged.set(list);
    return true;
}

ProceduralCatalogPin::ProceduralCatalogPin(const QString &projectId)
    : m_id(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    QMutexLocker lock(&g_mutex);
    auto it = g_projects.constFind(projectId);
    if (it == g_projects.constEnd())
        it = g_projects.constFind(g_activeProject);
    ProjectCatalog pinned = it == g_projects.constEnd() ? ProjectCatalog{} : *it;
    pinned.pinned = true;
    g_projects.insert(m_id, pinned);
}

ProceduralCatalogPin::~ProceduralCatalogPin()
{
    unregisterProceduralProject(m_id);
}

void registerProceduralProject(const QString &projectId, const QString &root)
{
    if (projectId.isEmpty())
        return;
    QMutexLocker lock(&g_mutex);
    registerLocked(projectId, root);
}

void unregisterProceduralProject(const QString &projectId)
{
    QMutexLocker lock(&g_mutex);
    g_projects.remove(projectId);
}

void setActiveProceduralProject(const QString &projectId, const QString &root)
{
    QMutexLocker lock(&g_mutex);
    if (!projectId.isEmpty())
        registerLocked(projectId, root);
    g_activeProject = projectId;
}

QString activeProceduralProject()
{
    QMutexLocker lock(&g_mutex);
    return g_activeProject;
}

QString activeProceduralRoot()
{
    QMutexLocker lock(&g_mutex);
    return g_projects.value(g_activeProject).root;
}

const QList<drift::ProceduralPackage> proceduralCatalog()
{
    QMutexLocker lock(&g_mutex);
    return catalogLocked(g_activeProject).packages;
}

drift::ProceduralPackage proceduralForId(const QString &id)
{
    QMutexLocker lock(&g_mutex);
    return catalogLocked(g_activeProject).find(id);
}

drift::ProceduralPackage proceduralForId(const QString &id, const QString &projectId)
{
    QMutexLocker lock(&g_mutex);
    return catalogLocked(projectId).find(id);
}

drift::ProceduralPackage libraryProceduralForId(const QString &id)
{
    QMutexLocker lock(&g_mutex);
    return libraryLocked().find(id);
}

bool hasProcedural(const QString &id)
{
    QMutexLocker lock(&g_mutex);
    return catalogLocked(g_activeProject).index.contains(id);
}

QStringList proceduralIds()
{
    QMutexLocker lock(&g_mutex);
    QStringList ids;
    for (const drift::ProceduralPackage &p : catalogLocked(g_activeProject).packages)
        ids.append(p.id);
    return ids;
}
