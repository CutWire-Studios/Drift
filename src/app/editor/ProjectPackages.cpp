#include "app/editor/ProjectPackages.h"

#include "core/project/Project.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QStandardPaths>
#include <QUuid>

namespace {

QString projectsDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("projects"));
}

QString managedRoot(const QString &key)
{
    const QString projects = projectsDir();
    if (projects.isEmpty() || key.isEmpty())
        return {};
    return QDir(projects).filePath(key + QStringLiteral("/media/") + ProceduralPackageStore::folderName());
}

} // namespace

ProjectPackages::ProjectPackages() = default;

ProjectPackages::~ProjectPackages()
{
    if (activeProceduralProject() == m_id)
        setActiveProceduralProject({}, {});
}

QString ProjectPackages::claim(const QString &id)
{
    const QString key = drift::projectPathKey(id);
    const QString shared = managedRoot(key);
    if (shared.isEmpty())
        return {};
    if (m_lock && m_claimedKey == key)
        return m_claimedRoot;

    QDir().mkpath(projectsDir());
    auto lock = std::make_unique<QLockFile>(QDir(projectsDir()).filePath(key + QStringLiteral(".procedurals.lock")));
    // Only a lock whose process is gone is stale, however long the project stays open.
    lock->setStaleLockTime(0);
    const bool taken = !lock->tryLock(0) && lock->error() == QLockFile::LockFailedError;
    m_claimedKey = key;
    m_claimedRoot = taken ? shared + QLatin1Char('-') + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8) : shared;
    m_lock = std::move(lock);
    return m_claimedRoot;
}

void ProjectPackages::activate(const QString &id, const QString &root)
{
    m_id = id;
    m_root = root;
    setActiveProceduralProject(id, root);
}

void ProjectPackages::openNew(const QString &id)
{
    m_lock.reset();
    activate(id, managedRoot(drift::projectPathKey(id)));
}

void ProjectPackages::open(const QString &id, const std::optional<QString> &seed, bool takeSeed)
{
    const QString root = claim(id);
    // Another instance has the project's folder: start from what is in it.
    const QString shared = managedRoot(drift::projectPathKey(id));
    const std::optional<QString> from = seed ? seed : root != shared ? std::optional<QString>(shared) : std::nullopt;
    if (from && !root.isEmpty() && QDir::cleanPath(*from) != QDir::cleanPath(root)) {
        QDir(root).removeRecursively();
        QDir().mkpath(QFileInfo(root).absolutePath());
        if (!takeSeed || from->isEmpty() || !QDir().rename(*from, root)) {
            if (const auto copied = ProceduralPackageStore::copyAll(*from, root); !copied)
                qWarning("ProjectPackages: %s", qPrintable(copied.error()));
        }
    }
    activate(id, root);
}

void ProjectPackages::openFolder(const QString &id, const QString &folder)
{
    m_lock.reset();
    activate(id, QDir(folder).filePath(ProceduralPackageStore::folderName()));
}

Expected<> ProjectPackages::relocate(const QString &id, const QString &folder)
{
    const QString root = folder.isEmpty() ? claim(id) : QDir(folder).filePath(ProceduralPackageStore::folderName());
    if (root == m_root) {
        if (id != m_id)
            activate(id, root);
        return {};
    }
    // Left by an earlier session of this project, before it was a folder project.
    if (folder.isEmpty())
        QDir(root).removeRecursively();
    if (const auto copied = ProceduralPackageStore::copyAll(m_root, root); !copied) {
        activate(id, m_root);
        return copied;
    }
    if (!folder.isEmpty())
        m_lock.reset();
    activate(id, root);
    return {};
}

void ProjectPackages::followId(const QString &id)
{
    if (id != m_id)
        activate(id, m_root);
}
