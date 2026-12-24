#include "engine/packages/procedurals/ProceduralCatalog.h"

#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralTrust.h"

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
    bool runUnaccepted = false;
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

// Accepted earlier, or a copy of what the library already runs.
bool acceptedLocked(const drift::ProceduralPackage &package)
{
    if (ProceduralTrust::isTrusted(package.contentHash))
        return true;
    const drift::ProceduralPackage library = libraryLocked().find(package.id);
    if (!library.valid
        || ProceduralPackageLoader::loadPackage(library.packageDir, nullptr, {}, /*hashContent=*/true).contentHash
            != package.contentHash)
        return false;
    // Remembered, or the project's copy would be withheld once the library's changes or goes.
    ProceduralTrust::trust({package.contentHash});
    return true;
}

void withholdCode(drift::ProceduralPackage *package)
{
    package->codeWithheld = true;
    package->luaSource.clear();
    for (drift::ProceduralShaderPair &pair : package->shaders)
        pair = {};
    // The scene, shader and bake caches must not take the two for one package.
    package->sourceHash.prepend(QLatin1String("withheld:"));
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
    QStringList unaccepted;
    for (drift::ProceduralPackage &package : list) {
        own.insert(package.id);
        if (acceptedLocked(package))
            continue;
        if (it->runUnaccepted)
            unaccepted.append(package.id);
        else
            withholdCode(&package);
    }
    if (!unaccepted.isEmpty()) {
        qWarning("Running 3D scene code from the project that has not been accepted on this device: %s",
                 qPrintable(unaccepted.join(QLatin1String(", "))));
    }
    for (const drift::ProceduralPackage &package : libraryLocked().packages) {
        if (!own.contains(package.id))
            list.append(package);
    }
    it->merged.set(list);
    return it->merged;
}

QList<drift::ProceduralPackage> withheldLocked(const QString &projectId)
{
    QList<drift::ProceduralPackage> out;
    for (const drift::ProceduralPackage &package : catalogLocked(projectId).packages) {
        if (package.codeWithheld)
            out.append(package);
    }
    return out;
}

void registerLocked(const QString &projectId, const QString &root, bool runUnaccepted)
{
    ProjectCatalog &project = g_projects[projectId];
    project.root = root;
    project.runUnaccepted = runUnaccepted;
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
    if (current == list.end() || current->codeWithheld)
        return false;
    *current = package;
    project->merged.set(list);
    return true;
}

ProceduralCatalogPin::ProceduralCatalogPin(const QString &projectId)
    : m_id(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    QMutexLocker lock(&g_mutex);
    ProjectCatalog pinned;
    pinned.pinned = true;
    pinned.merged = catalogLocked(projectId); // scans now if nothing has yet
    g_projects.insert(m_id, pinned);
}

ProceduralCatalogPin::~ProceduralCatalogPin()
{
    unregisterProceduralProject(m_id);
}

void registerProceduralProject(const QString &projectId, const QString &root, bool runUnaccepted)
{
    if (projectId.isEmpty())
        return;
    QMutexLocker lock(&g_mutex);
    registerLocked(projectId, root, runUnaccepted);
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
        registerLocked(projectId, root, false);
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

QList<drift::ProceduralPackage> withheldProcedurals()
{
    QMutexLocker lock(&g_mutex);
    return withheldLocked(g_activeProject);
}

QList<drift::ProceduralPackage> withheldProcedurals(const QString &projectId)
{
    QMutexLocker lock(&g_mutex);
    return withheldLocked(projectId);
}

bool hasWithheldProcedurals(const QString &root)
{
    QMutexLocker lock(&g_mutex);
    const QList<drift::ProceduralPackage> packages = ProceduralPackageStore::loadProjectPackages(root);
    return std::any_of(packages.cbegin(), packages.cend(),
                       [](const drift::ProceduralPackage &package) { return !acceptedLocked(package); });
}

void acceptWithheldProcedurals()
{
    QMutexLocker lock(&g_mutex);
    QStringList hashes;
    for (const drift::ProceduralPackage &package : withheldLocked(g_activeProject))
        hashes.append(package.contentHash);
    if (hashes.isEmpty())
        return;
    ProceduralTrust::trust(hashes);
    for (ProjectCatalog &project : g_projects) {
        if (!project.pinned)
            project.merged.scanned = false;
    }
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

QList<drift::ProceduralPackage> libraryProcedurals()
{
    QMutexLocker lock(&g_mutex);
    return libraryLocked().packages;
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
