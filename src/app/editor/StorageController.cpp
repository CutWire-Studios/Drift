#include "app/editor/StorageController.h"

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/jobs/capture/CaptureController.h"
#include "app/jobs/render/BakeController.h"
#include "app/mcp/McpController.h"
#include "app/online/addons/AddonManager.h"
#include "app/platform/RunningInstances.h"
#include "app/editor/ProjectFileController.h"
#include "core/storage/StorageManager.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QLocale>
#include <QLockFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

namespace {

const QString kThumbnails = QStringLiteral("thumbnails");
const QString kRenderCache = QStringLiteral("render_cache");
const QString kReversed = QStringLiteral("reversed");
const QString kOtherCache = QStringLiteral("other_cache");
const QString kAddons = QStringLiteral("addons");
const QString kUnusedProjects = QStringLiteral("unused_projects");
const QString kProjectData = QStringLiteral("project_data");
const QString kOtherData = QStringLiteral("other_data");

QSet<QString> defaultSelection()
{
    return {kThumbnails, kRenderCache, kReversed, kOtherCache};
}

QString categoryId(drift::storage::Category category)
{
    using drift::storage::Category;
    switch (category) {
    case Category::Thumbnails:
        return kThumbnails;
    case Category::RenderCache:
        return kRenderCache;
    case Category::Reversed:
        return kReversed;
    case Category::OtherCache:
        return kOtherCache;
    case Category::Addons:
        return kAddons;
    case Category::ProjectData:
        return kProjectData;
    case Category::OtherData:
        return kOtherData;
    }
    return kOtherData;
}

bool isInside(const QString &path, const QString &dir)
{
    return !dir.isEmpty() && path.size() > dir.size() && path.startsWith(dir)
        && path.at(dir.size()) == QLatin1Char('/');
}

// The entry of `dir` that holds `path`.
QString entryName(const QString &path, const QString &dir)
{
    return path.mid(dir.size() + 1).section(QLatin1Char('/'), 0, 0);
}

QString canonical(const QString &dir)
{
    return dir.isEmpty() ? QString() : QFileInfo(dir).canonicalFilePath();
}

qint64 treeBytes(const QString &dir)
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

QStringList recentPaths()
{
    return QSettings().value(QStringLiteral("recentProjects")).toStringList();
}

// Ones the store can download again.
QList<drift::addon::InstalledAddon> removableAddons()
{
    QList<drift::addon::InstalledAddon> out;
    const QString root = canonical(drift::addon::addonsDir());
    if (root.isEmpty())
        return out;
    for (const drift::addon::InstalledAddon &addon : drift::addon::installedAddons()) {
        if (!addon.system && !addon.custom && !addon.unofficial
            && QFileInfo(canonical(addon.dir)).path() == root)
            out.append(addon);
    }
    return out;
}

} // namespace

StorageController::StorageController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
    , m_sessionStart(QDateTime::currentDateTime())
    , m_selected(defaultSelection())
{
}

StorageController::~StorageController() = default;

QStringList StorageController::clearableIds()
{
    return {kThumbnails, kRenderCache, kReversed, kOtherCache, kAddons, kUnusedProjects};
}

QList<drift::StorageCategory> StorageController::categories() const
{
    QList<drift::StorageCategory> rows{
        {.id = kThumbnails, .name = tr("Thumbnails"),
         .description = tr("Pictures of your media and templates. Made again when needed.")},
        {.id = kRenderCache, .name = tr("Pre-rendered sections"),
         .description = tr("Timeline ranges rendered for smooth playback, for every project."),
         .warning = tr("Pre-rendered sections play live again until you render them again.")},
        {.id = kReversed, .name = tr("Reversed clips and preview copies"),
         .description = tr("Copies in Drift’s own folder that play faster. Copies next to your media are kept.")},
        {.id = kOtherCache, .name = tr("Other cache"),
         .description = tr("Analysis results and temporary files. Made again when needed.")},
        {.id = kAddons, .name = tr("Add-ons and models"),
         .description = tr("Everything you installed from the add-on store."),
         .warning = tr("Features that use an add-on stop working until you download it again.")},
        {.id = kUnusedProjects, .name = tr("Unused project data"),
         .description = m_unusedBlocked.isEmpty()
                            ? tr("Media and AI results that no recent project uses.")
                            : m_unusedBlocked,
         .warning = tr("A project that is not in your recent projects may lose media. This cannot be undone.")},
        {.id = kProjectData, .name = tr("Project data in use"),
         .description = tr("Media and AI results that your projects need.")},
        {.id = kOtherData, .name = tr("Settings and other data"),
         .description = tr("Imports, presets, fonts, backups, your own add-ons and other files Drift needs.")},
    };
    const QStringList clearable = clearableIds();
    const double total = double(totalBytes());
    double start = 0.0;
    for (drift::StorageCategory &row : rows) {
        row.bytes = m_bytes.value(row.id);
        row.share = total > 0.0 ? double(row.bytes) / total : 0.0;
        row.startShare = start;
        start += row.share;
        row.percentText = row.bytes > 0 && row.share < 0.01 ? tr("<1%") : tr("%1%").arg(qRound(row.share * 100.0));
        row.clearable = clearable.contains(row.id) && row.bytes > 0;
        row.selected = row.clearable && m_selected.contains(row.id);
    }
    return rows;
}

qint64 StorageController::totalBytes() const
{
    qint64 total = 0;
    for (const qint64 bytes : m_bytes)
        total += bytes;
    return total;
}

qint64 StorageController::selectedBytes() const
{
    qint64 total = 0;
    for (const QString &id : m_selected)
        total += m_bytes.value(id);
    return total;
}

void StorageController::setSelected(const QString &id, bool selected)
{
    if (!clearableIds().contains(id) || m_selected.contains(id) == selected)
        return;
    if (selected)
        m_selected.insert(id);
    else
        m_selected.remove(id);
    emit changed();
}

void StorageController::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit busyChanged();
}

// --- measuring --------------------------------------------------------------

StorageController::Places StorageController::places() const
{
    using drift::storage::Location;
    Places places;
    places.cache = canonical(drift::storage::dir(Location::CacheRoot));
    places.appData = canonical(drift::storage::dir(Location::AppDataRoot));
    places.appLocalData = canonical(drift::storage::dir(Location::AppLocalDataRoot));
    for (const drift::addon::InstalledAddon &addon : removableAddons())
        places.addonDirs.append(canonical(addon.dir));
    places.addonCache = canonical(drift::addon::addonDownloadCacheDir());
    for (const drift::storage::LocationInfo &row : drift::storage::locations()) {
        if (!*row.subfolder)
            continue;
        // The add-on registry says which add-on folders can be downloaded again (see categoryOf).
        if (row.category == drift::storage::Category::Reversed)
            places.reversed = canonical(drift::storage::dir(row.location));
        // Every folder of the cache is one name deep, which categoryOf reads off the path.
        if (row.root == drift::storage::Root::Cache || row.root == drift::storage::Root::DefaultCache)
            places.cacheFolders.insert(QString::fromLatin1(row.subfolder), categoryId(row.category));
    }
    for (const QString &folder : drift::projectDataFolders(drift::storage::dir(Location::AppDataRoot),
                                                           drift::storage::dir(Location::CacheRoot))) {
        if (const QString dir = canonical(folder); !dir.isEmpty())
            places.projectData.append(dir);
    }
    return places;
}

drift::UnusedDataInput StorageController::unusedInput() const
{
    drift::UnusedDataInput input;
    input.appData = drift::storage::dir(drift::storage::Location::AppDataRoot);
    input.cacheRoot = drift::storage::dir(drift::storage::Location::CacheRoot);
    input.recentPaths = recentPaths();
    input.project = m_app->m_project;
    input.history = drift::captureHistory(m_app->m_undoStack);
    input.sessionStart = m_sessionStart;
    drift::Track copied;
    for (const auto &item : m_app->m_clipboard) {
        copied.clips.append(item.clip);
        for (const drift::Mask &mask : item.masks) {
            input.extraNames << mask.mediaPath << mask.mediaFgrPath;
            input.extraNames << mask.mediaPatches.values();
        }
    }
    input.clipboard.tracks().append(copied);
    input.extraNames << activeProceduralRoot();
    if (const QString path = m_app->projectFile()->currentProjectPath(); !path.isEmpty())
        input.extraNames << drift::bundleMediaKey(m_app->m_project.id(), path);
    return input;
}

QString StorageController::categoryOf(const QString &path, const Places &places)
{
    for (const QString &folder : places.projectData) {
        if (isInside(path, folder))
            return kProjectData;
    }
    if (isInside(path, places.reversed))
        return kReversed;
    if (isInside(path, places.addonCache))
        return kAddons;
    for (const QString &dir : places.addonDirs) {
        if (isInside(path, dir))
            return kAddons;
    }
    // One root can hold another (on Windows the cache is under the local app data, and a picked cache
    // folder can be anywhere); the innermost one says whose the file is. A cache folder that *is* the
    // app data folder is app data.
    const bool cached = isInside(path, places.cache)
        && !(isInside(path, places.appData) && places.appData.size() >= places.cache.size())
        && !(isInside(path, places.appLocalData) && places.appLocalData.size() >= places.cache.size());
    if (!cached)
        return kOtherData;
    // A folder the table doesn't know is a cache of something that has no Location yet.
    return places.cacheFolders.value(entryName(path, places.cache), kOtherCache);
}

void StorageController::forEachFile(const Places &places,
                                    const std::function<void(const QFileInfo &, const QString &)> &fn)
{
    QStringList roots{places.cache, places.appData, places.appLocalData};
    roots.removeAll(QString());
    roots.removeDuplicates();
    const QStringList all = roots;
    roots.removeIf([&all](const QString &root) {
        return std::any_of(all.begin(), all.end(), [&root](const QString &other) { return isInside(root, other); });
    });
    for (const QString &root : std::as_const(roots)) {
        QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            fn(it.fileInfo(), categoryOf(it.filePath(), places));
        }
    }
}

StorageController::Measurement StorageController::measure(const Places &places,
                                                          const drift::UnusedDataInput &input)
{
    Measurement out;
    const drift::UnusedData unused = drift::unusedProjectData(input);
    out.unusedBlocked = unused.blocked;
    QSet<QString> unusedPaths;
    for (const drift::ProjectDataItem &item : unused.items)
        unusedPaths.insert(item.path);
    forEachFile(places, [&](const QFileInfo &file, const QString &category) {
        QString id = category;
        if (id == kProjectData) {
            const QString path = file.filePath();
            for (const QString &folder : places.projectData) {
                if (isInside(path, folder)
                    && unusedPaths.contains(folder + QLatin1Char('/') + entryName(path, folder)))
                    id = kUnusedProjects;
            }
        }
        out.bytes[id] += file.size();
    });
    return out;
}

void StorageController::refresh()
{
    if (!busy())
        startMeasuring();
}

void StorageController::startMeasuring()
{
    setState(State::Measuring);
    auto *watcher = new QFutureWatcher<Measurement>(this);
    connect(watcher, &QFutureWatcher<Measurement>::finished, this, [this, watcher] {
        watcher->deleteLater();
        finishMeasuring(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(
        [places = places(), input = unusedInput()] { return measure(places, input); }));
}

void StorageController::finishMeasuring(const Measurement &measurement)
{
    m_bytes = measurement.bytes;
    m_unusedBlocked = measurement.unusedBlocked;
    m_measured = true;
    emit changed();
    setState(State::Idle);
    emit measureFinished();
    if (!std::exchange(m_reportPending, false))
        return;
    const QString freed =
        tr("Freed %1.").arg(QLocale().formattedDataSize(m_freed, 1, QLocale::DataSizeTraditionalFormat));
    m_app->setLastMessage((QStringList{freed} + m_problems).join(QLatin1Char('\n')),
                          m_problems.isEmpty() ? QStringLiteral("info") : QStringLiteral("warning"));
    emit clearFinished(m_freed, m_problems);
}

// --- clearing ---------------------------------------------------------------

QString StorageController::workInTheWay() const
{
    if (drift::instances::otherInstanceRunning())
        return tr("Another Drift window is running. Close it first, so nothing it uses is deleted.");
    static const QStringList kKinds{
        QStringLiteral("export"),     QStringLiteral("project"),        QStringLiteral("reverse"),
        QStringLiteral("bake"),       QStringLiteral("proxy"),          QStringLiteral("segmentation"),
        QStringLiteral("denoise"),    QStringLiteral("voiceIsolation"), QStringLiteral("stabilize"),
        QStringLiteral("faces"),      QStringLiteral("tracking"),       QStringLiteral("tts"),
        QStringLiteral("subtitles"),  QStringLiteral("scenes"),         QStringLiteral("beats"),
        QStringLiteral("source_lab"), QStringLiteral("bin_edit"),       QStringLiteral("jobs")};
    if (!m_app->mcp()->backgroundWork(kKinds).isEmpty() || m_app->isRecordingAudio()
        || m_app->capture()->recording() || (m_renderQueueBusy && m_renderQueueBusy()))
        return tr("Drift is still exporting, saving or processing something. Try again when it is done.");
    return {};
}

void StorageController::clearSelected()
{
    QStringList ids;
    for (const drift::StorageCategory &row : categories()) {
        if (row.selected)
            ids.append(row.id);
    }
    if (const QString refusal = clear(ids); !refusal.isEmpty()) {
        // An unchanged message is not shown again.
        m_app->setLastMessage({});
        m_app->setLastMessage(refusal, QStringLiteral("warning"));
    }
}

QString StorageController::clear(const QStringList &ids)
{
    if (busy())
        return tr("Drift is still measuring or clearing storage. Try again in a moment.");
    if (const QString reason = workInTheWay(); !reason.isEmpty())
        return reason;
    if (ids.contains(kAddons) && m_app->addonManager() && m_app->addonManager()->writingFiles())
        return tr("An add-on is still being installed. Try again when it is done.");

    m_clearing = QSet<QString>(ids.begin(), ids.end());
    m_clearStarted = QDateTime::currentDateTime();
    m_trash.clear();
    m_freed = 0;
    m_problems.clear();
    setState(State::Clearing);

    if (!m_clearing.contains(kUnusedProjects)) {
        continueClearing({}, {});
        return {};
    }
    // Asked again here and never taken from the last measurement, which may be old.
    auto *watcher = new QFutureWatcher<drift::UnusedData>(this);
    const drift::UnusedDataInput input = unusedInput();
    connect(watcher, &QFutureWatcher<drift::UnusedData>::finished, this, [this, watcher, input] {
        watcher->deleteLater();
        continueClearing(watcher->result(), input);
    });
    watcher->setFuture(QtConcurrent::run([input] { return drift::unusedProjectData(input); }));
    return {};
}

void StorageController::continueClearing(const drift::UnusedData &plan, const drift::UnusedDataInput &input)
{
    // Held until the last deletion: a Drift starting meanwhile waits for it before it opens anything.
    m_instanceLock = drift::instances::lockStartup(0);
    QString reason = workInTheWay();
    if (reason.isEmpty() && !m_instanceLock)
        reason = tr("Another Drift window is starting. Try again in a moment.");
    if (!reason.isEmpty()) {
        m_problems.append(reason);
        finishClearing({});
        return;
    }

    if (m_clearing.contains(kUnusedProjects))
        removeUnused(plan, input);
    if (m_clearing.contains(kAddons))
        removeAddons();
    if (m_clearing.contains(kRenderCache)) {
        const qint64 freed = m_app->bakes()->discardFile();
        if (freed < 0)
            m_problems.append(tr("The pre-rendered sections of the open project could not be deleted."));
        else
            m_freed += freed;
    }

    auto *watcher = new QFutureWatcher<Removal>(this);
    connect(watcher, &QFutureWatcher<Removal>::finished, this, [this, watcher] {
        watcher->deleteLater();
        finishClearing(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(
        [places = places(), ids = m_clearing, before = m_clearStarted, trash = m_trash] {
            return removeCaches(places, ids, before, trash);
        }));
} // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): parented to this, deleted on finished

void StorageController::removeUnused(const drift::UnusedData &plan, const drift::UnusedDataInput &input)
{
    if (!plan.blocked.isEmpty()) {
        m_problems.append(plan.blocked);
        return;
    }
    if (recentPaths() != input.recentPaths || m_app->m_project.id() != input.project.id()) {
        m_problems.append(tr("The open or recent projects changed meanwhile, so no project data was deleted. Try again."));
        return;
    }
    // What was edited or copied while the answer was worked out.
    const drift::UnusedDataInput now = unusedInput();
    drift::LiveNames names(plan.items);
    names.addProject(now.project);
    names.addProject(now.clipboard);
    for (const QString &name : now.extraNames)
        names.addText(name);

    const QStringList folders = places().projectData;
    const QString trashRoot = canonical(QDir(now.appData).filePath(drift::storage::subfolder(drift::storage::Location::Projects)));
    QStringList failed;
    for (const drift::ProjectDataItem &item : plan.items) {
        const QFileInfo info(item.path);
        if (names.contains(info.fileName()) || info.isSymLink() || !folders.contains(info.canonicalPath())
            || info.lastModified() >= m_sessionStart)
            continue;
        if (!item.isDir) {
            if (QFile::remove(item.path))
                m_freed += item.bytes;
            else if (info.exists())
                failed.append(item.path);
            continue;
        }
        // Out of reach at once; the files go on the worker. Should that be cut short, the startup sweep
        // takes a folder of this name.
        const QString trash = trashRoot + QStringLiteral("/trash-") + QUuid::createUuid().toString(QUuid::Id128);
        if (QDir().rename(item.path, trash))
            m_trash.append(trash);
        else
            failed.append(item.path);
    }
    if (!failed.isEmpty())
        m_problems.append(tr("%n item(s) of project data could not be deleted.", nullptr, int(failed.size())));
}

void StorageController::removeAddons()
{
    AddonManager *manager = m_app->addonManager();
    if (!manager || manager->writingFiles()) {
        m_problems.append(tr("The add-ons were not removed, because one is being installed."));
        m_clearing.remove(kAddons);
        return;
    }
    const QList<drift::addon::InstalledAddon> addons = removableAddons();
    for (const drift::addon::InstalledAddon &addon : addons) {
        const qint64 bytes = treeBytes(addon.dir);
        manager->uninstall(addon.id);
        const bool gone = !QFileInfo::exists(addon.dir);
        m_freed += gone ? bytes : bytes - treeBytes(addon.dir);
        if (!gone)
            m_problems.append(tr("The add-on “%1” could not be removed completely.")
                                  .arg(addon.name.isEmpty() ? addon.id : addon.name));
    }
}

StorageController::Removal StorageController::removeCaches(const Places &places, const QSet<QString> &ids,
                                                           const QDateTime &before, const QStringList &trash)
{
    Removal out;
    for (const QString &dir : trash) {
        const qint64 bytes = treeBytes(dir);
        const bool gone = QDir(dir).removeRecursively();
        out.bytes += gone ? bytes : bytes - treeBytes(dir);
        if (!gone)
            out.failed.append(dir);
    }
    if (ids.contains(kReversed))
        out.bytes += drift::ReverseProxyCache::instance().clear(before, &out.failed);

    QList<std::pair<QString, qint64>> doomed;
    forEachFile(places, [&](const QFileInfo &file, const QString &category) {
        const bool plain = category == kThumbnails || category == kRenderCache || category == kOtherCache
            || (category == kAddons && isInside(file.filePath(), places.addonCache));
        // Files written since belong to something that started meanwhile.
        if (plain && ids.contains(category) && file.lastModified() < before)
            doomed.emplaceBack(file.filePath(), file.size());
    });
    // Files only: several caches make their folder once per run and would fail without it.
    for (const auto &[path, bytes] : std::as_const(doomed)) {
        if (QFile::remove(path))
            out.bytes += bytes;
        else if (QFileInfo::exists(path))
            out.failed.append(path);
    }
    return out;
}

void StorageController::finishClearing(const Removal &removal)
{
    m_instanceLock.reset();
    m_freed += removal.bytes;
    if (!removal.failed.isEmpty())
        m_problems.append(tr("%n file(s) could not be deleted, for example “%1”.", nullptr, int(removal.failed.size()))
                              .arg(QFileInfo(removal.failed.constFirst()).fileName()));
    if (AssetLibrary *library = m_app->assetLibrary(); library && m_clearing.contains(kReversed)) {
        for (const QString &id : m_app->m_project.assetOrder())
            emit library->proxyStateChanged(id);
        emit library->proxiesChanged();
    }
    m_selected = defaultSelection();
    m_reportPending = true;
    startMeasuring();
}

#include "moc_StorageController.cpp"
