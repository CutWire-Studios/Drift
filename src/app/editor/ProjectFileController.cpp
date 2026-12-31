#include "app/editor/ProjectFileController.h"
#include "core/storage/StorageManager.h"
#include "app/editor/ProjectFolderController.h"
#include "app/editor/ProjectLiveness.h"
#include "app/editor/BackupStore.h"
#include "app/editor/RecoveryStore.h"
#include "app/mcp/McpController.h"
#include "app/bin/MediaBinController.h"
#include "app/editor/PreferencesController.h"
#include "app/editor/sessions/MaskingController.h"

#include "app/editor/AppController.h"
#include "core/project/parts/SaveParts.h"
#include "core/project/SaveFileJson.h"
#include "ui/preview/PreviewController.h"

#include "app/bin/AssetLibrary.h"
#include "app/platform/RunningInstances.h"
#include "app/scenegraph/SceneGraphService.h"
#include "core/project/media/ImageSequence.h"
#include "core/interchange/InterchangeFormats.h"
#include "engine/addons/AddonRegistry.h"
#include "app/editor/AppControllerDetail.h"
#include "engine/decode/probe/MediaProbe.h"
#include "engine/audio/spatial/EarLibrary.h"
#include "engine/platform/AndroidUri.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/encode/export/Exporter.h"
#include "engine/project/ProjectDependencies.h"
#include "engine/face/tracking/FaceTrack.h"
#include "engine/encode/writers/MatteWriter.h"
#include "engine/encode/MediaEditor.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "engine/render2d/text/TextLayout.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/text/SkiaTextPainter.h"
#endif

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QPointer>
#include <QSettings>
#include <QTemporaryFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>
#include <functional>
#include <utility>

// Shared with export and asset replace, which stay in AppController.cpp.
QString writeTargetPath(const QUrl &url, const QString &suffix = {});
QString readTargetPath(const QUrl &url);
bool writeTargetIsDisposable(const QUrl &url);
[[nodiscard]] Expected<> commitWriteTarget(const QString &staged, const QUrl &url,
                                           const std::function<bool(qint64, qint64)> &progress);
void discardWriteTarget(const QString &staged, const QUrl &url, bool deleteDestination = false);
QString projectLocation(const QUrl &url);
QString projectNameForUrl(const QUrl &url);
bool projectLocationExists(const QString &path);
#ifdef Q_OS_ANDROID
QString materializeContentUrl(const QUrl &url);
#endif

ProjectFileController::ProjectFileController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
    , m_sessionId(drift::RecoveryStore::newSessionId())
{
    m_earLibrary = &drift::EarLibrary::instance();
    m_folder = new ProjectFolderController(this, this);
    // The state a fresh controller starts clean in, until the first save, load or new project.
    m_savedProject = std::make_shared<const drift::Project>(m_app->m_project);
    m_packages.openNew(m_app->m_project.id());
    m_announcedSize = QSize(projectWidth(), projectHeight());
    m_announcedFps = projectFps();
    // Undo, loads and crops replace the project without going through setProjectSetup; they all
    // announce tracksChanged.
    connect(m_app, &AppController::tracksChanged, this, [this] {
        const QString before = activeProceduralProject();
        m_packages.followId(m_app->m_project.id());
        if (activeProceduralProject() != before)
            emit packagesChanged();
        const int spatialClips = spatialClipCount();
        if (m_announcedSpatial != m_app->m_project.spatialAudio() || m_announcedSpatialClips != spatialClips) {
            m_announcedSpatial = m_app->m_project.spatialAudio();
            m_announcedSpatialClips = spatialClips;
            emit spatialAudioChanged();
        }
        const QSize size(projectWidth(), projectHeight());
        const int fps = projectFps();
        if (size == m_announcedSize && fps == m_announcedFps)
            return;
        m_announcedSize = size;
        m_announcedFps = fps;
        emit projectSetupChanged();
    });
    // Periodically snapshot unsaved work to a recovery file so a crash doesn't
    // lose progress. A confirmed close (Save or Don't Save) clears dirty first,
    // so aboutToQuit only writes this when quit was interrupted (SIGTERM, kill).
    // The file is also removed when the user saves, loads another project,
    // starts fresh, or discards recovery.
    m_autosaveTimer = new QTimer(this);
    connect(m_autosaveTimer, &QTimer::timeout, this, [this] {
        if (m_dirty && !recoveryUpToDate())
            writeRecoveryFile();
    });
    m_autosaveTimer->start(kAutosaveIntervalMs);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        flushSceneGraph();
        // Remember the open project so opt-in reopen can load a clean .drift next launch.
        if (!m_isolatedSession)
            QSettings().setValue(QStringLiteral("lastSessionPath"), m_currentProjectPath);
        // A save already writing is let finish; one still waiting its turn is dropped.
        m_queuedSaves.clear();
        m_saveWrite.waitForFinished();
        if (m_dirty && !recoveryUpToDate()) {
            writeRecoveryFile(true);
        } else {
            m_recoveryWrite.waitForFinished();
        }
        // A quit that left nothing to recover leaves no directory either; a kill cannot tidy up, and
        // the next start does it for it.
        if (!m_isolatedSession) {
            m_sessionLock.reset();
            drift::RecoveryStore(drift::storage::dir(drift::storage::Location::AppDataRoot)).removeIfEmpty(m_sessionId);
        }
    });
}

ProjectFileController::~ProjectFileController()
{
    m_queuedSaves.clear();
    m_saveWrite.waitForFinished();
}

void ProjectFileController::setAutosaveIntervalSeconds(int seconds)
{
    if (seconds <= 0) {
        m_autosaveTimer->stop();
        return;
    }
    m_autosaveTimer->start(seconds * 1000);
}

namespace {
// A recovery snapshot or a backup, of any age.
[[nodiscard]] Expected<drift::parts::LoadedParts> readSnapshot(QByteArray bytes)
{
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    return drift::bundle::readProject(buffer);
}
} // namespace

// Every packaged project ever opened leaves its media unpacked under <AppData>/projects/<projectPathKey(id)>. Drop
// the ones no project in the recents list can still be pointing at, old stabilized renders nothing
// points at, and on Android the derived artifacts nothing points at either.
void ProjectFileController::sweepExtractionDirs()
{
    const QString base = drift::storage::dir(drift::storage::Location::AppDataRoot);
    if (base.isEmpty())
        return;

    // Liveness below comes from this process's recents and the recovery sessions, which say
    // nothing about another Drift running beside it: an unsaved session there, or an isolated
    // one an agent launched (it writes neither), has media under projects/ that only it knows
    // about. With anyone else running, nothing that might be theirs is reclaimed.
    //
    // The startup lock is held from registering until the last deletion below: a peer
    // starting meanwhile waits at it in its own constructor — for as long as it takes, since
    // carrying on early is exactly the overlap this prevents — before it registers or opens
    // anything. So it cannot be extracting media into projects/ while this sweep removes
    // dirs, and once through it sees this instance and holds back its own sweep.
    const auto startupLock = drift::instances::lockStartup();
    drift::instances::registerThisInstance();
    const bool othersRunning = !startupLock || drift::instances::otherInstanceRunning();

    QStringList recentPaths;
    for (const drift::RecentProject &entry : recentProjects())
        recentPaths.append(entry.path);
    const auto [live, liveFiles, unreadableRecent] =
        drift::projectLiveness(base, recentPaths, m_app->m_project, m_app->historyMediaPaths());

    // A recent project whose manifest can't be read right now (a Flatpak document-portal path
    // after a reboot, say) may still reference media under projects, so nothing is reclaimed
    // until every recent can be read.
    QDir root(drift::storage::dir(drift::storage::Location::Projects));
    if (root.exists() && !unreadableRecent && !othersRunning) {
        const QFileInfoList dirs = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &dir : dirs) {
            if (!live.contains(dir.fileName()))
                QDir(dir.absoluteFilePath()).removeRecursively();
        }
    }

    // Stabilized renders used to be written here, one per run, and a re-run or an undo stranded
    // the old one — gigabytes each at the old bitrate. New renders are project media, so the only
    // renders left are those of older projects, which the same embed-on-save reasoning as the
    // derived artifacts below makes safe to reclaim. The motion analyses beside them are a cache
    // keyed by source range; one unused for a week is dropped.
    if (const QString stabilizationDir = drift::storage::ensureDir(drift::storage::Location::Stabilization); !stabilizationDir.isEmpty()) {
        const QDateTime staleBefore = QDateTime::currentDateTime().addDays(-7);
        const QFileInfoList files = QDir(stabilizationDir).entryInfoList(QDir::Files);
        for (const QFileInfo &file : files) {
            const bool analysis = file.fileName().endsWith(QLatin1String(".trf"));
            if (analysis ? file.lastModified() < staleBefore
                         : !othersRunning && !liveFiles.contains(file.absoluteFilePath()))
                QFile::remove(file.absoluteFilePath());
        }
    }
    // Left by the live vid.stab preview path and by the /tmp staging the filtergraph parser once
    // forced; nothing reads either any more.
    QDir(QDir(base).filePath(QStringLiteral("stabilization_temp"))).removeRecursively();
    for (const QFileInfo &file : QDir::temp().entryInfoList({QStringLiteral("drift-stab-*")},
                                                            QDir::Files | QDir::System))
        QFile::remove(file.absoluteFilePath());

#ifdef Q_OS_ANDROID
    // Mattes, face tracks, denoised audio and stem-separated audio are written under uuid names with no owner recorded
    // anywhere, so an undo or an abandoned project strands them for good. They are always
    // *embedded* when a project is saved (bundle::collectMedia), which is what makes reclaiming
    // them safe: the copy here is the last one for exactly two kinds of project — an unsaved
    // session, which the recovery snapshot above accounts for, and one saved but not yet reopened,
    // whose manifest still names this path. For anything else, opening the bundle re-extracts it.
    const QString derivedDirs[] = {drift::storage::ensureDir(drift::storage::Location::Mattes), drift::storage::ensureDir(drift::storage::Location::FaceTracks),
                                   drift::storage::ensureDir(drift::storage::Location::Denoised), drift::storage::ensureDir(drift::storage::Location::Stems)};
    for (const QString &dirPath : derivedDirs) {
        if (dirPath.isEmpty() || othersRunning)
            continue;
        const QFileInfoList files = QDir(dirPath).entryInfoList(QDir::Files);
        for (const QFileInfo &file : files) {
            if (!liveFiles.contains(file.absoluteFilePath()))
                QFile::remove(file.absoluteFilePath());
        }
    }

    // <AppData>/imports is deliberately NOT swept. It holds the app's only copy of every SAF
    // document ever imported and a saved project points straight at those bytes, so a wrong sweep
    // there would be data loss rather than a re-derivable cache miss.
#endif
}
// Brush strokes write a new matte PNG each time, and undo keeps the earlier ones reachable, so the
// cache only grows during a session. A matte written this session that neither the document, an
// undo state, a saved project's manifest nor the recovery snapshot names is unreachable. Only this session's mattes are
// candidates: older projects that dropped off the recent list may still name earlier files.
void ProjectFileController::sweepBrushMattes()
{
    QSet<QString> &written = m_app->m_masking->sessionBrushMattes();
    if (written.isEmpty() || drift::instances::otherInstanceRunning())
        return;

    QSet<QString> live;
    for (const drift::bundle::MediaEntry &media : drift::bundle::collectMedia(m_app->m_project, false))
        live.insert(QFileInfo(media.originalPath).absoluteFilePath());
    for (const drift::MediaAsset &asset : m_app->m_project.assets())
        live.insert(QFileInfo(asset.path).absoluteFilePath());
    for (const QString &path : m_app->historyMediaPaths())
        live.insert(QFileInfo(path).absoluteFilePath());

    for (const drift::RecentProject &entry : recentProjects()) {
        const auto info = drift::bundle::readManifest(entry.path);
        if (!info)
            return;
        for (const drift::bundle::MediaEntry &media : info->media)
            live.insert(QFileInfo(media.originalPath).absoluteFilePath());
    }

    const drift::RecoveryStore recoveryStore(drift::storage::dir(drift::storage::Location::AppDataRoot));
    QSet<QString> recoveryStrings;
    const QList<drift::RecoverySession> sessions = recoveryStore.allSessions();
    for (const drift::RecoverySession &session : sessions) {
        if (session.kind == drift::RecoverySession::Kind::PendingSave) {
            if (const auto info = drift::bundle::readManifest(session.files.constFirst())) {
                for (const drift::bundle::MediaEntry &media : info->media)
                    recoveryStrings.insert(media.originalPath);
            }
            continue;
        }
        if (const auto recovery = drift::readSessionContents(recoveryStore, session.id))
            recoveryStrings.unite(recovery->strings);
    }
    for (const QString &string : std::as_const(recoveryStrings))
        live.insert(QFileInfo(string).absoluteFilePath());

    for (auto it = written.begin(); it != written.end();) {
        if (live.contains(*it)) {
            ++it;
            continue;
        }
        QFile::remove(*it);
        it = written.erase(it);
    }
}

QString ProjectFileController::projectName() const
{
    return m_app->m_project.name();
}
void ProjectFileController::setProjectName(const QString &name)
{
    if (m_app->m_project.name() == name)
        return;

    m_app->m_project.setName(name);
    setDirty(true);
    emit projectNameChanged();
    emit projectMetadataChanged();
}

drift::ProjectMetadata ProjectFileController::projectMetadata() const
{
    return drift::ProjectMetadata{
        .title = m_app->m_project.name(),
        .author = m_app->m_project.author(),
        .description = m_app->m_project.description(),
        .createdAt = m_app->m_project.createdAt().toLocalTime(),
        .modifiedAt = m_app->m_project.modifiedAt().toLocalTime(),
    };
}

void ProjectFileController::setProjectMetadata(const QString &title, const QString &author,
                                       const QString &description)
{
    const bool nameChanged = m_app->m_project.name() != title;
    if (!nameChanged && m_app->m_project.author() == author && m_app->m_project.description() == description)
        return;

    if (nameChanged)
        m_app->m_project.setName(title);
    m_app->m_project.setAuthor(author);
    m_app->m_project.setDescription(description);

    // The next project starts from whoever the user is now, so they only type it once.
    QSettings().setValue(QStringLiteral("authorName"), author);

    setDirty(true);
    if (nameChanged)
        emit projectNameChanged();
    emit projectMetadataChanged();
}
void ProjectFileController::reportMissingCatalogEntries()
{
    QSet<QString> missingEffects;
    QSet<QString> missingTransitions;
    QSet<QString> missingAnimations;

    for (const drift::Track &track : m_app->m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            for (const drift::Effect &effect : clip.effects) {
                if (!effect.catalogId.isEmpty() && !effectDefForId(effect.catalogId))
                    missingEffects.insert(effect.catalogId);
            }
            for (const drift::ClipAnimation *anim : {&clip.animIn, &clip.animOut}) {
                if (!anim->isNone() && !drift::isBuiltinClipAnimation(anim->kindId)
                    && !animationDefForId(anim->kindId))
                    missingAnimations.insert(anim->kindId);
            }
            const drift::TextAnimationSet &textAnim = clip.textStyle.animation;
            for (const drift::TextAnimationSlot *slot : {&textAnim.in, &textAnim.loop, &textAnim.out}) {
                const QString package = drift::shaderTextAnimationPackageId(slot->presetId);
                if (!package.isEmpty() && !animationDefForId(package))
                    missingAnimations.insert(package);
            }
        }
        for (const drift::Transition &transition : track.transitions) {
            if (!transition.kindId.isEmpty() && !transitionDefForId(transition.kindId))
                missingTransitions.insert(transition.kindId);
        }
    }

    const int total = missingEffects.size() + missingTransitions.size() + missingAnimations.size();
    if (total == 0)
        return;

    QStringList names = QStringList(missingEffects.begin(), missingEffects.end())
                        + QStringList(missingTransitions.begin(), missingTransitions.end())
                        + QStringList(missingAnimations.begin(), missingAnimations.end());
    names.sort();
    const QString sample = names.mid(0, 3).join(QStringLiteral(", "));

    m_app->setLastMessage(total == 1
                       ? tr("This project uses \"%1\", which isn’t installed — it "
                            "won’t show. Open Extras to install it.").arg(sample)
                       : tr("This project uses %1 effects, transitions or animations that aren’t "
                            "installed (%2%3) — they won’t show. Open Extras to install them.")
                             .arg(total)
                             .arg(sample, names.size() > 3 ? tr(", …") : QString()));
}
int ProjectFileController::projectWidth() const
{
    return m_app->m_project.width();
}

int ProjectFileController::projectHeight() const
{
    return m_app->m_project.height();
}

int ProjectFileController::projectFps() const
{
    return m_app->m_project.fps();
}

void ProjectFileController::setProjectResolution(int width, int height)
{
    setProjectSetup(width, height, m_app->m_project.fps());
}

void ProjectFileController::setProjectFps(int fps)
{
    setProjectSetup(m_app->m_project.width(), m_app->m_project.height(), fps);
}

void ProjectFileController::setProjectSetup(int width, int height, int fps)
{
    width = qBound(16, width, 7680);
    height = qBound(16, height, 4320);
    fps = qBound(1, fps, 240);
    if (m_app->m_project.width() == width && m_app->m_project.height() == height && m_app->m_project.fps() == fps)
        return;

    // Answering the first-run layout chooser is not an edit — it is the project taking its initial
    // shape. Pushing an undo command here is what used to leave a brand-new project dirty with one
    // entry on a freshly cleared stack. ProjectSetupDialog runs after the first clip was added, so
    // the stack is non-empty by then and it still gets its undo step.
    const bool pristine =
        m_app->m_undoStack.count() == 0 && !m_dirty && m_currentProjectPath.isEmpty();

    const drift::Project before = m_app->m_project;
    if (m_app->m_project.width() != width || m_app->m_project.height() != height)
        drift::rebaseClipLayout(m_app->m_project, m_app->m_project.width(), m_app->m_project.height(), width, height, 0.0, 0.0);
    m_app->m_project.setResolution(width, height);
    const bool fpsChanged = m_app->m_project.fps() != fps;
    m_app->m_project.setFps(fps);
    if (!pristine)
        m_app->pushProjectEdit(before, fpsChanged && width == before.width() && height == before.height()
                                    ? tr("Frame rate")
                                    : tr("Project setup"));
    m_app->finishEdit(tr("Project setup updated"));
    if (fpsChanged && m_app->m_playback.isPlaying())
        m_app->m_playback.syncDisplayCadence();
}

drift::ProjectBackground ProjectFileController::background() const
{
    const drift::Background &bg = m_app->m_project.background();
    return drift::ProjectBackground{
        .kind = drift::backgroundKindToString(bg.kind),
        .color = bg.color.name(QColor::HexArgb),
        .blurStrength = bg.blurStrength,
        .blurScalePercent = bg.blurScalePercent,
    };
}

// Whole value: the caller starts from background() and changes what it means to, as the MCP
// patch does. An unparsable colour keeps the current one.
void ProjectFileController::setBackground(const drift::ProjectBackground &background)
{
    drift::Background bg = m_app->m_project.background();
    bg.kind = drift::backgroundKindFromString(background.kind);
    const QColor color(background.color);
    if (color.isValid())
        bg.color = color;
    bg.blurStrength = qBound(0.0, background.blurStrength, 200.0);
    bg.blurScalePercent = qBound(drift::Background::minBlurScalePercent, background.blurScalePercent,
                                 drift::Background::maxBlurScalePercent);

    const drift::Background &current = m_app->m_project.background();
    if (current.kind == bg.kind && current.color == bg.color
        && qFuzzyCompare(current.blurStrength + 1.0, bg.blurStrength + 1.0)
        && current.blurScalePercent == bg.blurScalePercent)
        return;

    const drift::Project before = m_app->m_project;
    m_app->m_project.setBackground(bg);
    m_app->pushProjectEdit(before, tr("Change background"));
    m_app->finishEdit(tr("Background updated"));
    emit backgroundChanged();
    m_app->emitPreviewFrame();
}

QString ProjectFileController::spatialOutput() const
{
    return drift::spatialOutputToString(m_app->m_project.spatialAudio().output);
}

QString ProjectFileController::spatialRoom() const
{
    return drift::spatialRoomPresetToString(m_app->m_project.spatialAudio().room);
}

int ProjectFileController::spatialClipCount() const
{
    int count = 0;
    for (const drift::Track &track : m_app->m_project.tracks()) {
        for (const drift::Clip &clip : track.clips) {
            if (clip.enabled && clip.spatial.enabled && AppController::clipCarriesAudio(clip))
                ++count;
        }
    }
    return count;
}

void ProjectFileController::setSpatialOutput(const QString &output)
{
    const drift::SpatialOutput parsed = drift::spatialOutputFromString(output);
    if (drift::spatialOutputToString(parsed) != output)
        return;
    drift::SpatialAudioSettings settings = m_app->m_project.spatialAudio();
    if (settings.output == parsed)
        return;
    const drift::Project before = m_app->m_project;
    settings.output = parsed;
    m_app->m_project.setSpatialAudio(settings);
    m_app->pushProjectEdit(before, tr("Listening mode"));
    m_app->finishEdit(tr("Listening mode updated"));
}

void ProjectFileController::setSpatialRoom(const QString &room)
{
    const drift::SpatialRoomPreset parsed = drift::spatialRoomPresetFromString(room);
    if (drift::spatialRoomPresetToString(parsed) != room)
        return;
    drift::SpatialAudioSettings settings = m_app->m_project.spatialAudio();
    if (settings.room == parsed)
        return;
    const drift::Project before = m_app->m_project;
    settings.room = parsed;
    m_app->m_project.setSpatialAudio(settings);
    m_app->pushProjectEdit(before, tr("Room"));
    m_app->finishEdit(tr("Room updated"));
}

QVariantList ProjectFileController::earsSets() const
{
    QVariantList sets;
    for (const drift::EarSet &set : m_earLibrary->list()) {
        sets.append(QVariantMap{{QStringLiteral("id"), set.id},
                                {QStringLiteral("name"), set.name},
                                {QStringLiteral("builtin"), set.builtin}});
    }
    return sets;
}

QString ProjectFileController::spatialEars() const
{
    return m_app->m_project.spatialAudio().ears;
}

bool ProjectFileController::spatialEarsMissing() const
{
    return !m_earLibrary->contains(spatialEars());
}

bool ProjectFileController::spatialEarsImported() const
{
    const QString id = spatialEars();
    for (const drift::EarSet &set : m_earLibrary->list()) {
        if (set.id == id)
            return !set.builtin;
    }
    return false;
}

bool ProjectFileController::setSpatialEars(const QString &id)
{
    if (!m_earLibrary->contains(id))
        return false;
    QSettings().setValue(QStringLiteral("spatial/ears"), id);
    drift::SpatialAudioSettings settings = m_app->m_project.spatialAudio();
    if (settings.ears == id)
        return true;
    const drift::Project before = m_app->m_project;
    settings.ears = id;
    m_app->m_project.setSpatialAudio(settings);
    m_app->pushProjectEdit(before, tr("Ears"));
    m_app->finishEdit(tr("Ears updated"));
    return true;
}

void ProjectFileController::importEars(const QUrl &url, const QString &name)
{
    if (m_earsImporting)
        return;
    m_earsImporting = true;
    m_earsError.clear();
    earsChanged();
    drift::EarLibrary *library = m_earLibrary;
    auto *watcher = new QFutureWatcher<Expected<drift::EarSet>>(this);
    connect(watcher, &QFutureWatcher<Expected<drift::EarSet>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const Expected<drift::EarSet> result = watcher->result();
        m_earsImporting = false;
        QString id;
        if (result) {
            id = result->id;
            setSpatialEars(id);
        } else {
            m_earsError = result.error();
        }
        earsChanged();
        emit earsImportFinished(id, m_earsError);
    });
    watcher->setFuture(QtConcurrent::run([library, url, name]() -> Expected<drift::EarSet> {
        if (!AndroidUri::isContentUri(url))
            return library->import(url.toLocalFile(), name);
        // The importer reads a path, which a content:// document does not have.
        const std::unique_ptr<QFile> source = AndroidUri::openForRead(url);
        QTemporaryFile copy;
        if (!source || !copy.open() || copy.write(source->readAll()) < 0 || !copy.flush()) {
            return std::unexpected(
                QCoreApplication::translate("ProjectFileController", "Could not open that file."));
        }
        return library->import(copy.fileName(), name.isEmpty() ? QFileInfo(AndroidUri::displayName(url)).completeBaseName() : name);
    }));
}

bool ProjectFileController::renameEars(const QString &id, const QString &name)
{
    const Expected<> result = m_earLibrary->rename(id, name);
    m_earsError = result ? QString() : result.error();
    earsChanged();
    return result.has_value();
}

bool ProjectFileController::removeEars(const QString &id)
{
    const Expected<> result = m_earLibrary->remove(id);
    m_earsError = result ? QString() : result.error();
    earsChanged();
    return result.has_value();
}

ProjectFileController::SaveCapture ProjectFileController::captureSave(bool embedSource) const
{
    SaveCapture capture;
    drift::bundle::WriteRequest &request = capture.request;
    request.projectId = m_app->m_project.id();
    request.title = m_app->m_project.name();
    request.author = m_app->m_project.author();
    request.description = m_app->m_project.description();
    request.createdAt = m_app->m_project.createdAt();
    request.modifiedAt = m_app->m_project.modifiedAt();
    request.addons = drift::bundle::collectAddons(m_app->m_project);
    request.media = drift::bundle::collectMedia(m_app->m_project, embedSource, m_packages.root());
    // Fonts travel with a project that carries its media; a plain reference save leaves them out.
    if (embedSource || !m_embeddedSources.isEmpty())
        request.media += drift::bundle::collectFonts(m_app->m_project, &capture.fontsNotEmbedded);

    // The live project keeps changing under the user's hands, so the worker gets a copy that
    // shares nothing with it. History states never change after they are pushed, so sharing
    // them is safe and costs nothing.
    capture.project = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    capture.session = m_app->sessionJson();
    capture.preserved = m_preserved;
    // Crash recovery keeps history either way (it restores this session); a save only in the
    // "project" history mode.
    if (m_app->persistsUndoHistory())
        capture.history = drift::captureHistory(m_app->m_undoStack);
    capture.embedSource = embedSource;
    capture.dirtyRevision = m_dirtyRevision;
    capture.projectId = m_app->m_project.id();
    // Without this a plain Save of a project that arrived as a package would drop its media back
    // to references into the extraction dir, which the startup sweep is free to delete.
    if (!embedSource) {
        capture.embeddedSources = m_embeddedSources;
        for (drift::bundle::MediaEntry &entry : request.media) {
            if (m_embeddedSources.contains(entry.originalPath)
                || m_embeddedSources.contains(entry.resourceOf))
                entry.embedded = true;
        }
    }
    return capture;
}

namespace {

drift::json::wire::SessionDoc sessionDocFromJson(const QJsonObject &root)
{
    drift::json::wire::SessionDoc session;
    session.playheadUs = root.value(QStringLiteral("playheadUs")).toInteger();
    session.snapEnabled = root.value(QStringLiteral("snapEnabled")).toBool(true);
    session.rippleEnabled = root.value(QStringLiteral("rippleEnabled")).toBool();
    session.allowClipOverlap = root.value(QStringLiteral("allowClipOverlap")).toBool();
    if (root.contains(QStringLiteral("mediaViewMode")))
        session.mediaViewMode = root.value(QStringLiteral("mediaViewMode")).toString();
    if (root.contains(QStringLiteral("loopWorkArea")))
        session.loopWorkArea = root.value(QStringLiteral("loopWorkArea")).toBool();
    if (root.contains(QStringLiteral("undoHistorySettings"))) {
        const QJsonObject history = root.value(QStringLiteral("undoHistorySettings")).toObject();
        drift::json::wire::UndoHistorySettings settings;
        if (history.contains(QStringLiteral("steps")))
            settings.steps = history.value(QStringLiteral("steps")).toInt();
        if (history.contains(QStringLiteral("persist")))
            settings.persist = history.value(QStringLiteral("persist")).toBool();
        session.undoHistorySettings = settings;
    }
    if (root.contains(QStringLiteral("guides"))) {
        const QJsonObject guides = root.value(QStringLiteral("guides")).toObject();
        drift::json::wire::GuidesDoc guidesDoc;
        guidesDoc.enabled = guides.value(QStringLiteral("enabled")).toBool();
        for (const QJsonValue &id : guides.value(QStringLiteral("active")).toArray())
            guidesDoc.active.append(id.toString());
        for (const QJsonValue &value : guides.value(QStringLiteral("sets")).toArray()) {
            if (auto set = drift::guideSetFromJson(value.toObject()); set && !set->id.isEmpty())
                guidesDoc.sets.push_back(std::move(*set));
        }
        session.guides = std::move(guidesDoc);
    }
    return session;
}

// Runs on any thread: everything it reads is its own copy.
[[nodiscard]] Expected<QByteArray> buildSnapshotPayload(const drift::Project &project, const QJsonObject &session,
                                                        const drift::parts::PreservedParts &preserved,
                                                        const drift::HistoryCapture &history,
                                                        const drift::RecoveryMeta &meta)
{
    drift::SaveParts save;
    save.session = sessionDocFromJson(session);
    save.history = drift::historyDocForSave(history);
    save.recovery = drift::json::wire::RecoveryMeta{
        .originalPath = meta.originalPath,
        .projectName = meta.projectName,
        .savedAt = meta.savedAt,
        .packagesDir = meta.packagesDir,
    };
    drift::bundle::WriteRequest request;
    drift::parts::WriteOptions options;
    options.preserved = &preserved;
    request.parts = drift::parts::writeParts(project, save, options);
    request.projectId = project.id();
    request.title = project.name();
    request.author = project.author();
    request.description = project.description();
    request.createdAt = project.createdAt();
    request.modifiedAt = project.modifiedAt();
    return drift::bundle::writeDocument(request);
}

// An exception must not cost the save its completion.
template <typename Make>
Expected<drift::bundle::Backup> guardedBackup(const Make &make)
{
    try {
        return make();
    } catch (const std::exception &e) {
        return std::unexpected(QString::fromLocal8Bit(e.what()));
    }
}

void storeBackup(const QString &appDataDir, const Expected<drift::bundle::Backup> &backup)
{
    if (!backup || backup->payload.isEmpty()
        || !drift::BackupStore(appDataDir).write(drift::projectPathKey(backup->projectId), backup->payload, backup->extension))
        qWarning("Could not back up the project: %s", qPrintable(backup.error_or(QStringLiteral("cannot write the backup"))));
}

} // namespace

drift::bundle::WriteRequest ProjectFileController::completeRequest(const SaveCapture &capture)
{
    drift::bundle::WriteRequest request = capture.request;
    drift::SaveParts save;
    save.session = sessionDocFromJson(capture.session);
    const drift::HistoryDocument historyDocument = drift::historyToJson(capture.history);
    save.history = drift::historyDocForSave(capture.history);
    drift::parts::WriteOptions options;
    options.preserved = &capture.preserved;
    request.parts = drift::parts::writeParts(*capture.project, save, options);
    const QList<drift::HistoryStatePtr> &states = historyDocument.states;

    // Derived media (mattes, stabilized renders) that only an older undo state points at still
    // has to travel with the project, or undoing back to it on another machine finds nothing.
    QSet<QString> listed;
    for (const drift::bundle::MediaEntry &entry : std::as_const(request.media))
        listed.insert(entry.resourceOf + QLatin1Char('\n') + entry.originalPath);
    for (const drift::HistoryStatePtr &state : std::as_const(states)) {
        for (drift::bundle::MediaEntry &entry :
             drift::bundle::collectMedia(state->project(), capture.embedSource)) {
            const QString key = entry.resourceOf + QLatin1Char('\n') + entry.originalPath;
            if (listed.contains(key))
                continue;
            listed.insert(key);
            if (!capture.embedSource
                && (capture.embeddedSources.contains(entry.originalPath)
                    || capture.embeddedSources.contains(entry.resourceOf)))
                entry.embedded = true;
            request.media.append(entry);
        }
    }
    return request;
}

Expected<> ProjectFileController::writeBundle(const QString &path, const SaveCapture &capture,
                                              const drift::bundle::ProgressFn &progress,
                                              drift::bundle::WriteRequest *written,
                                              bool *atomicUnavailable)
{
    // An exception here used to escape into QtConcurrent and drop the completion, which left the
    // save in flight forever: later saves queued behind it without a word, and waitForSave spun.
    try {
        *written = completeRequest(capture);
        return drift::bundle::write(path, *written, progress, atomicUnavailable);
    } catch (const std::bad_alloc &) {
        return std::unexpected(tr("Not enough memory to save the project"));
    } catch (const std::exception &e) {
        return std::unexpected(tr("Couldn’t save the project: %1").arg(QString::fromLocal8Bit(e.what())));
    } catch (...) {
        return std::unexpected(tr("Couldn’t save the project"));
    }
}

void ProjectFileController::rememberEmbeddedSources(const QList<drift::bundle::MediaEntry> &media)
{
    m_embeddedSources.clear();
    for (const drift::bundle::MediaEntry &entry : media) {
        if (entry.embedded && entry.role != drift::bundle::MediaRole::Package)
            m_embeddedSources.insert(entry.originalPath);
    }
}

void ProjectFileController::saveProject(const QUrl &url)
{
    writeProjectBundle(url, std::nullopt);
}

void ProjectFileController::saveProjectAs(const QUrl &url)
{
    ProjectIdentity copy;
    // A new id, because the extraction directory and the per-project derived-media directory are
    // both named by it: leaving the two documents sharing one would have an edit to the duplicate
    // write freeze frames and media edits into the original's folder, and a packaged copy unpack
    // over the original's media. sweepExtractionDirs follows references rather than ids, so the
    // derived files the duplicate inherits at the old id survive the original leaving recents.
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    // The header shows the project title, not the file name. Carrying the original's title into a
    // copy made specifically to be a different version is how you end up editing the wrong one.
    copy.name = projectNameForUrl(url);
    if (copy.name.isEmpty())
        copy.name = m_app->m_project.name();
    writeProjectBundle(url, copy);
}

void ProjectFileController::adoptProjectIdentity(const std::optional<ProjectIdentity> &adopt)
{
    if (!adopt)
        return;
    m_app->m_project.setId(adopt->id);
    if (m_app->m_project.name() != adopt->name) {
        m_app->m_project.setName(adopt->name);
        emit projectNameChanged();
    }
}

void ProjectFileController::writeProjectBundle(const QUrl &url, const std::optional<ProjectIdentity> &adopt)
{
    const QString path = writeTargetPath(url);
    if (path.isEmpty()) {
        m_app->setLastMessage(tr("That save location isn’t valid"), QStringLiteral("error"));
        return;
    }
    if (m_folder->active() && !adopt && QDir::cleanPath(path) == m_folder->folderPath()) {
        m_folder->flushNow();
        m_app->setLastMessage(tr("Project saved"), QStringLiteral("success"));
        emit projectSaved(true);
        return;
    }
    if (m_packaging) {
        m_app->setLastMessage(tr("Already saving"), QStringLiteral("warning"));
        return;
    }
    // One write at a time, in the order asked. Each captures the document when it starts, so a
    // save queued behind a slow one still writes what is on screen by then.
    if (m_saveInFlight) {
        m_queuedSaves.append({url, adopt});
        return;
    }
    runBundleSave(url, adopt);
}

void ProjectFileController::startNextQueuedSave()
{
    if (m_saveInFlight || m_queuedSaves.isEmpty())
        return;
    const QueuedSave next = m_queuedSaves.takeFirst();
    runBundleSave(next.url, next.adopt);
}

void ProjectFileController::waitForSave()
{
    while (m_saveInFlight) {
        m_saveWrite.waitForFinished();
        // The worker queued its completion before it finished; deliver it here.
        QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
    }
}

void ProjectFileController::runBundleSave(const QUrl &url, const std::optional<ProjectIdentity> &adopt)
{
    const QString path = writeTargetPath(url);

    m_app->m_project.setModifiedAt(QDateTime::currentDateTimeUtc());
    flushSceneGraph();
    adoptUsedPackages(m_app->m_project);

    // Captured up front: the worker must not be reading the project while the timeline is free to
    // change under it.
    auto capture = std::make_shared<SaveCapture>(captureSave(/*embedSource=*/false));
    // Save As writes the copy's identity into the file but leaves the open document alone until
    // the write lands, so a failed one cannot strand the session under a name and an id that
    // belong to a file that does not exist — with the original still one Ctrl+S away.
    if (adopt) {
        capture->request.projectId = adopt->id;
        capture->request.title = adopt->name;
        // The document inside the file too: it is what a load takes the id and name from.
        auto copy = std::make_shared<drift::Project>(*capture->project);
        copy->setId(adopt->id);
        copy->setName(adopt->name);
        capture->project = std::move(copy);
    }

    // A project that arrived as a package keeps its media inside it (see captureSave), so a plain
    // Save of one streams every embedded source through the bundle writer and then a second time
    // into the SAF document — gigabytes, and off the GUI thread with progress and a way out.
    //
    // Only on Android, and only for that case: a project whose media is referenced rather than
    // embedded writes a JSON manifest and nothing else, and putting *every* Save behind a modal
    // progress dialog would be a bad trade for the common one. Elsewhere the write is still on a
    // worker, but silent.
    bool modal = false;
#ifdef Q_OS_ANDROID
    modal = std::any_of(capture->request.media.cbegin(), capture->request.media.cend(),
                        [](const drift::bundle::MediaEntry &entry) {
                            return entry.embedded && entry.role == drift::bundle::MediaRole::Source;
                        });
#endif
    if (modal) {
        m_packageCancel = 0;
        m_packaging = true;
        m_packageProgress = 0.0;
        emit packagingChanged();
        emit packageProgressChanged();
    }

    m_saveInFlight = true;
    // `adopt` is captured by value on both hops: it is a reference parameter, and the identity
    // has to outlive this call to reach the completion that applies it.
    m_saveWrite = QtConcurrent::run([this, path, url, capture, adopt, modal]() {
        Exporter::BackgroundHold hold(QStringLiteral("Saving project"));
        QElapsedTimer timer;
        timer.start();
        qInfo("Saving project to %s (%lld undo steps)", qPrintable(path),
              qlonglong(capture->history.steps.size()));
        drift::bundle::ProgressFn progress;
        if (modal) {
            progress = [this](qint64 done, qint64 total) {
                if (m_packageCancel.loadRelaxed())
                    return false;
                const double fraction = total > 0 ? double(done) / double(total) : 0.0;
                QMetaObject::invokeMethod(
                    this,
                    [this, fraction]() {
                        m_packageProgress = fraction;
                        emit packageProgressChanged();
                    },
                    Qt::QueuedConnection);
                return true;
            };
        }
        bool historyDropped = false;
        const bool contentUri = AndroidUri::isContentUri(url);
        drift::bundle::WriteRequest request;

        // The version about to be replaced. The last save from here is in the backups already, and is not
        // stored twice; this is for one that came from anywhere else.
        if (!contentUri && QFileInfo(path).isFile())
            storeBackup(drift::storage::dir(drift::storage::Location::AppDataRoot), guardedBackup([&path] { return drift::bundle::backupOf(path); }));

        // A complete, synced copy goes into <AppData>/pending-saves first wherever the file cannot be
        // replaced atomically: a content:// document is only ever written in place, and so is a
        // target whose directory refuses QSaveFile's temp file (the documents portal). Writing in
        // place straight from the bundle writer would leave a truncated file and no other copy.
        const drift::RecoveryStore store(drift::storage::dir(drift::storage::Location::AppDataRoot));
        const QString destination = contentUri ? url.toString(QUrl::FullyEncoded) : path;
        std::optional<drift::RecoveryStore::PendingTicket> ticket;
#ifdef Q_OS_ANDROID
        if (contentUri)
            ticket = store.beginPendingSave(destination, capture->project->name());
#endif
        const auto writeStep = [&](const SaveCapture &cap) -> Expected<> {
            if (!ticket) {
                if (contentUri)
                    return std::unexpected(tr("Couldn’t prepare the project for saving"));
                bool inPlace = false;
                Expected<> first = writeBundle(path, cap, progress, &request, &inPlace);
                if (first || !inPlace)
                    return first;
                ticket = store.beginPendingSave(destination, cap.project->name());
                if (!ticket)
                    return first;
            }
            return writeBundle(ticket->bundlePath, cap, progress, &request);
        };
        Expected<> status = writeStep(*capture);
        bool written = status.has_value();
        // A long history can push the document past what a bundle holds (or what memory allows
        // while serializing it). The edit itself still has to reach the disk, so it goes
        // without the history rather than not at all.
        if (!written && !capture->history.steps.isEmpty() && !(modal && m_packageCancel.loadRelaxed())) {
            qWarning("Saving %s with its undo history failed (%s); retrying without it",
                     qPrintable(path), qPrintable(status.error()));
            SaveCapture lean = *capture;
            lean.history = {};
            status = writeStep(lean);
            written = status.has_value();
            historyDropped = written;
        }
        bool ok = written;
        if (ok && ticket) {
            // Reports progress but never returns false. Opening the destination truncates it, so the
            // existing project is gone the moment the copy starts; honouring Cancel here would leave
            // that document truncated. Cancel therefore only reaches the bundle writer above, which
            // is still working against its own file and can be abandoned safely.
            std::function<bool(qint64, qint64)> reportOnly;
            if (progress) {
                reportOnly = [&progress](qint64 done, qint64 total) {
                    (void)progress(done, total);
                    return true;
                };
            }
            const auto open = [&](bool forWrite) -> std::unique_ptr<QFile> {
                if (contentUri)
                    return forWrite ? AndroidUri::openForWrite(url) : AndroidUri::openForRead(url);
                auto file = std::make_unique<QFile>(path);
                if (!file->open(forWrite ? QIODevice::WriteOnly | QIODevice::Truncate : QIODevice::ReadOnly))
                    return {};
                return file;
            };
            const Expected<drift::RecoveryStore::CopyResult> copied =
                drift::RecoveryStore::copyVerified(ticket->bundlePath, open, reportOnly);
            if (!copied) {
                // The only complete copy: it stays, and is offered at the next launch.
                status = std::unexpected(copied.error());
                ok = false;
            } else {
                store.removePendingFor(destination);
                // Some providers cannot be read back at once: the write counts as done, and the copy
                // stays until a later save of this document or kPendingKeepDays.
                if (*copied == drift::RecoveryStore::CopyResult::Verified)
                    store.completePendingSave(ticket->id);
                else
                    store.settlePendingSave(ticket->id);
            }
        } else if (ok) {
            store.removePendingFor(destination);
        } else if (ticket) {
            // The bundle never got complete: there is nothing worth keeping.
            store.completePendingSave(ticket->id);
        }
        ticket.reset();
        // Never deletes the destination document: on the Save-in-place path this URL is
        // the user's existing project, and a failed write is no reason to take it away.
        if (!ok && !written)
            discardWriteTarget(path, url);
        if (ok) {
            // The saved project without history or media, for File > Restore previous version. A backup that
            // fails is a warning: the save itself is done.
            storeBackup(drift::storage::dir(drift::storage::Location::AppDataRoot), guardedBackup([&request] { return drift::bundle::backupOf(request); }));
        }
        const QString error = status ? QString() : status.error();
        if (ok)
            qInfo("Saved project to %s in %lld ms (%lld bytes)", qPrintable(path),
                  qlonglong(timer.elapsed()), qlonglong(QFileInfo(path).size()));
        else
            qWarning("Saving project to %s failed after %lld ms: %s", qPrintable(path),
                     qlonglong(timer.elapsed()), qPrintable(error));
        QMetaObject::invokeMethod(
            this,
            [this, ok, written, error, url, capture, media = request.media, adopt, modal, historyDropped]() {
                m_saveInFlight = false;
                m_lastSaveOk = ok;
                m_lastSaveError = ok ? QString() : error;
                m_lastSaveDroppedHistory = ok && historyDropped;
                if (modal) {
                    m_packaging = false;
                    emit packagingChanged();
                }
                if (!ok) {
                    // Only a failed commit says anything about the document: a bundle
                    // writer failure is about the staging file. A commit most likely lost
                    // its write grant across a restart, so drop the association and let
                    // the next Save ask for a location. Not on Save As: the document that
                    // failed is the copy, and the grant on it came from the picker moments
                    // ago — the remembered path still names the original, which is fine.
                    if (written && !adopt && m_app->m_project.id() == capture->projectId)
                        setCurrentProjectPath(QString());
                    m_app->setLastMessage(error, QStringLiteral("error"));
                    emit saveFailed(error);
                    emit projectSaved(false);
                    startNextQueuedSave();
                    return;
                }
                // A load or New Project replaced the document while this was writing: the file
                // is fine, but it says nothing about what is open now.
                const bool sameDocument = m_app->m_project.id() == capture->projectId;
                if (sameDocument) {
                    rememberEmbeddedSources(media);
                    adoptProjectIdentity(adopt);
                }
                if (modal) {
                    m_packageProgress = 1.0;
                    emit packageProgressChanged();
                }
                const QString location = projectLocation(url);
                if (sameDocument) {
                    setCurrentProjectPath(location);
                    relocatePackages();
                    addRecentProject(location);
                    queueSaveThumbnail(location);
                    landWrite(*capture);
                    emit projectMetadataChanged();
                }
                if (historyDropped)
                    m_app->setLastMessage(tr("Project saved without its undo history: the history was too large to save"),
                                          QStringLiteral("warning"));
                else
                    m_app->setLastMessage(adopt ? tr("Saved a copy") : tr("Project saved"),
                                          QStringLiteral("success"));
                warnFontsNotEmbedded(capture->fontsNotEmbedded);
                emit projectSaved(true);
                startNextQueuedSave();
            },
            Qt::QueuedConnection);
    });
}

struct ProjectFileController::LoadResult
{
    enum class Kind { Bundle, Recovery, Interchange };

    QString error;
    Kind kind = Kind::Bundle;
    // Empty on failure, with `error` saying why.
    std::optional<AppController::ParsedProject> parsed;
    // Recovery loads only: the file the snapshot was taken of, the earlier session it came from
    // (none for a backup) and what to tell the user.
    QString originalPath;
    QString sessionId;
    QString note;
    QString projectName;
    // Interchange imports only: items the reader left out.
    int skipped = 0;
    // Bundle loads only. `recovered`: open it as unsaved work with no path (a pending save), and
    // `damaged` the embedded media that failed its hash.
    bool recovered = false;
    QString recoveredId;
    QStringList damaged;
    drift::bundle::BundleInfo bundle;
    QHash<QString, QString> remap;
    QString extractDir;
    // The bundle's procedural packages, unpacked apart until this project is the open one.
    QString packagesDir;

    ~LoadResult()
    {
        if (!packagesDir.isEmpty())
            QDir(packagesDir).removeRecursively();
    }
};

bool ProjectFileController::beginProjectLoad()
{
    if (m_projectLoadPending)
        return false;
    m_projectLoadPending = true;
    m_projectLoadProgress = 0.0;
    emit projectLoadPendingChanged();
    emit projectLoadProgressChanged();
    return true;
}

void ProjectFileController::finishProjectLoad(bool ok, const QString &message)
{
    // Only the call that actually acquired the flag (beginProjectLoad() returned true)
    // reaches here — a rejected request returns before ever calling this — so it is
    // always safe to release: nothing else can be mid-load while we are.
    m_projectLoadPending = false;
    emit projectLoadPendingChanged();
    emit projectLoadFinished(ok, message);
}

void ProjectFileController::packageProject(const QUrl &url)
{
    // The bundle writer needs a real file to seek in, so on Android this stages into app storage
    // and the finished bundle is streamed into the picked document below.
    const QString path = writeTargetPath(url, QStringLiteral("drift"));
    if (path.isEmpty()) {
        m_app->setLastMessage(tr("That save location isn’t valid"), QStringLiteral("error"));
        return;
    }
    if (m_packaging)
        return;

    m_app->m_project.setModifiedAt(QDateTime::currentDateTimeUtc());
    flushSceneGraph();
    adoptUsedPackages(m_app->m_project);
    m_packageCancel = 0;
    m_packaging = true;
    m_packageProgress = 0.0;
    emit packagingChanged();
    emit packageProgressChanged();

    // Captured here, on the GUI thread: the worker copies gigabytes and must not be reading the
    // project while the timeline is free to change under it.
    const auto capture = std::make_shared<SaveCapture>(captureSave(/*embedSource=*/true));

    // Before the job, not inside it: commitWriteTarget truncates the destination the moment it
    // opens, so afterwards every document looks disposable.
    const bool disposable = writeTargetIsDisposable(url);

    (void)QtConcurrent::run([this, path, url, capture, disposable]() {
        Exporter::BackgroundHold hold(QStringLiteral("Saving project"));
        const drift::bundle::ProgressFn progress = [this](qint64 done, qint64 total) {
            if (m_packageCancel.loadRelaxed())
                return false;
            const double fraction = total > 0 ? double(done) / double(total) : 0.0;
            QMetaObject::invokeMethod(
                this,
                [this, fraction]() {
                    m_packageProgress = fraction;
                    emit packageProgressChanged();
                },
                Qt::QueuedConnection);
            return true;
        };
        drift::bundle::WriteRequest request;
        Expected<> status = writeBundle(path, *capture, progress, &request);
        bool ok = status.has_value();
        if (ok) {
            // See saveProject: commitWriteTarget has already truncated the destination by the time
            // it reports anything, so Cancel reaches the bundle writer above and no further.
            const auto reportOnly = [&progress](qint64 done, qint64 total) {
                (void)progress(done, total);
                return true;
            };
            status = commitWriteTarget(path, url, reportOnly);
            ok = status.has_value();
        }
        // A shareable copy always goes to a document the picker just created, so a failed write
        // has nothing worth keeping behind it.
        if (!ok)
            discardWriteTarget(path, url, disposable);
        const QString error = status ? QString() : status.error();
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, url, media = request.media, capture]() {
                m_packaging = false;
                emit packagingChanged();
                if (!ok) {
                    m_app->setLastMessage(error, QStringLiteral("error"));
                    emit packageFinished(false, error);
                    return;
                }
                m_packageProgress = 1.0;
                emit packageProgressChanged();
                const QString location = projectLocation(url);
                addRecentProject(location);
                // Like a save: the open document takes the package's path, sources, and (if
                // nothing changed while the media was copied) its clean state only if it is still
                // the one that was packaged; a load or New Project during the copy keeps its own.
                if (m_app->m_project.id() == capture->projectId) {
                    rememberEmbeddedSources(media);
                    setCurrentProjectPath(location);
                    relocatePackages();
                    landWrite(*capture);
                    emit projectMetadataChanged();
                }
                m_app->setLastMessage(tr("Shareable copy ready"), QStringLiteral("success"));
                warnFontsNotEmbedded(capture->fontsNotEmbedded);
                emit packageFinished(true, QStringLiteral("Shareable copy ready"));
            },
            Qt::QueuedConnection);
    });
}

void ProjectFileController::cancelPackage()
{
    m_packageCancel = 1;
}

void ProjectFileController::collectMediaToFolder(const QUrl &folder, bool move)
{
    const QString dest = folder.toLocalFile();
    if (dest.isEmpty() || !QFileInfo(dest).isDir()) {
        m_app->setLastMessage(tr("That folder isn’t valid"), QStringLiteral("error"));
        return;
    }
    if (m_collectingMedia)
        return;

    // Built here, on the GUI thread, for the same reason packageProject builds its request here.
    const QList<drift::bundle::MediaEntry> media = drift::bundle::collectMedia(m_app->m_project, false);
    QHash<QString, QString> subfolders;
    for (const drift::bundle::MediaEntry &entry : media) {
        if (!entry.resourceOf.isEmpty())
            continue;
        QString folderName = QStringLiteral("Other");
        if (entry.role != drift::bundle::MediaRole::Source)
            folderName = QStringLiteral("Derived");
        else if (drift::isImageSequencePath(entry.originalPath)
                 || AssetLibrary::isVideoPath(entry.originalPath))
            folderName = QStringLiteral("Video");
        else if (AssetLibrary::isAudioPath(entry.originalPath))
            folderName = QStringLiteral("Audio");
        else if (AssetLibrary::isImagePath(entry.originalPath))
            folderName = QStringLiteral("Images");
        subfolders.insert(entry.originalPath, folderName);
    }

    m_collectMediaCancel = 0;
    m_collectingMedia = true;
    m_collectMediaProgress = 0.0;
    emit collectingMediaChanged();
    emit collectMediaProgressChanged();

    const int generation = m_loadGeneration;
    (void)QtConcurrent::run([this, media, subfolders, dest, move, generation]() {
        const auto progress = [this](qint64 done, qint64 total) {
            if (m_collectMediaCancel.loadRelaxed())
                return false;
            const double fraction = total > 0 ? double(done) / double(total) : 0.0;
            QMetaObject::invokeMethod(
                this,
                [this, fraction]() {
                    m_collectMediaProgress = fraction;
                    emit collectMediaProgressChanged();
                },
                Qt::QueuedConnection);
            return true;
        };
        QHash<QString, QString> remap;
        int undeleted = 0;
        const auto collected = drift::bundle::collectToFolder(media, subfolders, dest, move, progress,
                                                              &remap, &undeleted);
        const bool ok = collected.has_value();
        const QString error = ok ? QString() : collected.error();
        QMetaObject::invokeMethod(
            this,
            [this, ok, remap, undeleted, error, move, generation]() {
                m_collectingMedia = false;
                emit collectingMediaChanged();
                if (!ok) {
                    m_app->setLastMessage(error, QStringLiteral("error"));
                    return;
                }
                // The dialog is modal, so only a project opened from outside the UI (MCP, a
                // second instance handing over a file) can get here; its paths are not these.
                if (generation != m_loadGeneration)
                    return;
                if (remap.isEmpty()) {
                    m_app->setLastMessage(tr("All media is already in that folder"), QStringLiteral("info"));
                    return;
                }

                const drift::Project before = m_app->m_project;
                remapProjectPaths(remap);
                if (move) {
                    m_app->m_undoStack.clear();
                } else {
                    m_app->pushProjectEdit(before, tr("Collect media"));
                    m_app->settleUndoRefresh();
                }
                if (m_app->m_assetLibrary)
                    m_app->m_assetLibrary->setProject(&m_app->m_project);
                m_app->m_bin->folderModel()->setProject(&m_app->m_project);
                m_app->restoreFilmstripsAfterLoad();
                m_app->notifyTracksChanged();
                setDirty(true);
                // An edit like any other for revision readers (inspect since, the change feed).
                if (McpController *mcp = m_app->mcp())
                    mcp->bumpEditRevision();

                if (undeleted > 0)
                    m_app->setLastMessage(tr("Media collected, but %n original(s) couldn’t be deleted", "",
                                      undeleted),
                                   QStringLiteral("warning"));
                else
                    m_app->setLastMessage(move ? tr("Media moved and relinked")
                                        : tr("Media copied and relinked"),
                                   QStringLiteral("success"));
            },
            Qt::QueuedConnection);
    });
}

void ProjectFileController::cancelCollectMedia()
{
    m_collectMediaCancel = 1;
}

void ProjectFileController::loadProject(const QUrl &url)
{
    if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir()) {
        loadProjectFolder(url.toLocalFile());
        return;
    }
    {
        const QString local = AndroidUri::filePath(url);
        const QString suffix = QFileInfo(local).suffix().toLower();
        const QString formatId = suffix == QLatin1String("drift") || suffix == QLatin1String("json")
            ? QString()
            : drift::interchange::detectImportFormat(local);
        if (!formatId.isEmpty()) {
            QString formatName;
            for (const drift::interchange::InterchangeFormat &format : drift::interchange::interchangeFormats()) {
                if (format.canImport && format.id == formatId) {
                    formatName = QCoreApplication::translate("Interchange", format.displayName.toUtf8().constData());
                    break;
                }
            }
            const QString message = tr("%1 files open from File › Import/Export…").arg(formatName);
            m_app->setLastMessage(message, QStringLiteral("error"));
            emit projectLoadFinished(false, message);
            return;
        }
    }
    if (!beginProjectLoad()) {
        m_app->setLastMessage(tr("Still opening a project — try again in a moment."),
                       QStringLiteral("warning"));
        return;
    }

    const QString projectsDir = drift::storage::dir(drift::storage::Location::Projects);
    // Drop an in-flight bundle extract so it cannot land on top of this document.
    const int generation = ++m_loadGeneration;
    const bool recovered = std::exchange(m_loadAsRecovered, false);
    const QString recoveredId = std::exchange(m_loadRecoveredId, QString());

    // Staging, reading, unpacking and parsing all run here; only applying the parsed document
    // touches the controllers, and that waits for the GUI thread in finishLoad.
    (void)QtConcurrent::run([this, url, projectsDir, generation, recovered, recoveredId]() {
        auto result = std::make_shared<LoadResult>();
        result->recovered = recovered;
        result->recoveredId = recoveredId;
        const auto deliver = [this, url, generation, result]() {
            QMetaObject::invokeMethod(
                this, [this, generation, url, result]() { finishLoad(generation, url, result); },
                Qt::QueuedConnection);
        };

        // The bundle reader seeks through its input and hands media paths to FFmpeg, so a SAF
        // document is staged to a real file first.
        const QString path = readTargetPath(url);
        if (path.isEmpty()) {
            result->error = tr("That project location isn’t valid");
            deliver();
            return;
        }

        const auto info = drift::bundle::readManifest(path);
        if (!info) {
            result->error = info.error();
            deliver();
            return;
        }
        result->bundle = *info;

        if (info->embeddedBytes > 0) {
            QMetaObject::invokeMethod(
                this,
                [this, generation]() {
                    if (generation == m_loadGeneration)
                        m_app->setLastMessage(tr("Unpacking project media…"));
                },
                Qt::QueuedConnection);
            const auto progress = [this, generation](qint64 done, qint64 total) {
                const double fraction = total > 0 ? double(done) / double(total) : 0.0;
                QMetaObject::invokeMethod(
                    this,
                    [this, fraction, generation]() {
                        if (generation != m_loadGeneration)
                            return;
                        m_projectLoadProgress = fraction;
                        emit projectLoadProgressChanged();
                    },
                    Qt::QueuedConnection);
                return true;
            };
            // Named by the project's own id, which survives the round-trip, so reopening the same
            // bundle lands on the files it already unpacked.
            const QString destDir = QDir(projectsDir).filePath(
                QStringLiteral("%1/media").arg(drift::bundleMediaKey(info->projectId, path)));
            result->packagesDir = QFileInfo(destDir).dir().filePath(
                QStringLiteral(".procedurals-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
            if (const auto extracted = drift::bundle::extract(path, destDir, progress, &result->remap, result->packagesDir, &result->damaged);
                !extracted) {
                result->error = extracted.error();
                deliver();
                return;
            }
            result->extractDir = destDir;
        }

        if (auto loaded = drift::bundle::readProject(path))
            result->parsed = AppController::parsedFrom(std::move(*loaded));
        else
            result->error = loaded.error();
        // Saving over a file that lost something would make the loss final: it opens as recovered work,
        // and stays as it is.
        if (result->parsed && !result->parsed->report.lost.isEmpty())
            result->recovered = true;
        deliver();
    });
}

bool ProjectFileController::loadInterchangeProject(const drift::Project &project,
                                                   const drift::interchange::InterchangeReport &report)
{
    if (!beginProjectLoad()) {
        m_app->setLastMessage(tr("Still opening a project — try again in a moment."),
                       QStringLiteral("warning"));
        return false;
    }

    const int generation = ++m_loadGeneration;
    const int dropped = report.droppedCount();
    (void)QtConcurrent::run([this, project, dropped, generation]() {
        auto result = std::make_shared<LoadResult>();
        result->kind = LoadResult::Kind::Interchange;
        result->skipped = dropped;
        result->projectName = project.name();
        const QByteArray data = QJsonDocument(project.toJson()).toJson(QJsonDocument::Compact);
        if (auto parsed = AppController::parseProjectJson(data))
            result->parsed = std::move(*parsed);
        else
            result->error = parsed.error();
        QMetaObject::invokeMethod(
            this, [this, generation, result]() { finishLoad(generation, QUrl(), result); },
            Qt::QueuedConnection);
    });
    return true;
}

void ProjectFileController::finishLoad(int generation, const QUrl &url,
                                       const std::shared_ptr<LoadResult> &result)
{
    if (generation != m_loadGeneration)
        return;
    if (!result->parsed) {
        m_app->setLastMessage(result->error, QStringLiteral("error"));
        finishProjectLoad(false, result->error);
        return;
    }

    if (result->kind == LoadResult::Kind::Recovery) {
        result->parsed->fromRecovery = true;
        const bool lossy = !result->parsed->report.lost.isEmpty();
        QString original = lossy ? QString() : result->originalPath;
        std::optional<ProjectFolderController::Composed> folder;
        if (QFileInfo(original).isDir()) {
            original = QDir::cleanPath(QFileInfo(original).absoluteFilePath());
            folder = ProjectFolderController::compose(original);
            if (folder->contents.project.isEmpty())
                folder.reset();
        }
        // A project folder that is gone leaves the work untitled: a save to its path would write a
        // bundle under a folder's name.
        if (!folder && original.endsWith(QLatin1String(drift::projdir::kFolderSuffix)) && !QFileInfo(original).isFile())
            original.clear();
        if (folder)
            m_pendingPackages.folder = original;
        else if (!result->sessionId.isEmpty() && QFileInfo(m_recoveryPackagesDir).isDir())
            m_pendingPackages.seed = m_recoveryPackagesDir;
        m_app->applyParsedProject(std::move(*result->parsed));
        // Restore the association with the original file (if any) and mark unsaved so
        // the user is nudged to re-save.
        setCurrentProjectPath(original);
        const bool replaces = folder && m_folder->activateRecovered(original, *folder);
        setDirty(true);
        // What this process had of the document it replaced is stale now; the earlier session this one
        // came from stays until the restored document is saved or has a snapshot of its own.
        clearOwnSession();
        markSessionRestored(result->sessionId);
        m_app->setProjectLayoutChosen(true);
        const QString message = replaces
            ? tr("Recovered unsaved work. The files it replaces in the project folder are in .drift/conflicts.")
            : result->note;
        m_app->setLastMessage(message, QStringLiteral("success"));
        reportMissingFonts({});
        finishProjectLoad(true, message);
        return;
    }

    // Remap non-edit-friendly camera sources to ProRes .mov transcodes kept in Transcodes_ProRes/
    // next to the source, in ../Transcodes_ProRes/<dir>/, or under the project's own
    // Transcodes_ProRes/. A candidate counts only when it probes as ProRes of the same length.
    // Returns how many assets were relinked.
    const auto autoRelinkCoLocatedProRes = [this](const QString &projectFile) -> int {
        const QString projectDir =
            QFileInfo(projectFile).isFile() ? QFileInfo(projectFile).absolutePath() : QString();
        struct Relink
        {
            QString assetId;
            QString from;
            QString to;
            MediaInfo info;
        };
        QList<Relink> relinks;
        for (const auto &asset : m_app->m_project.assets()) {
            if (asset.kind != drift::MediaKind::Video || asset.editFriendly || asset.path.isEmpty()
                || m_embeddedSources.contains(asset.path))
                continue;
            const QFileInfo info(asset.path);
            if (info.suffix().compare(QLatin1String("mov"), Qt::CaseInsensitive) == 0)
                continue;

            const QDir dir(info.absolutePath());
            const QString movName = info.completeBaseName() + QStringLiteral(".mov");
            QStringList candidates;
            if (!projectDir.isEmpty()) {
                const QString relDir = QDir(projectDir).relativeFilePath(dir.absolutePath());
                if (relDir != QLatin1String("..") && !relDir.startsWith(QLatin1String("../")))
                    candidates << QDir::cleanPath(projectDir + QStringLiteral("/Transcodes_ProRes/")
                                                  + relDir + QLatin1Char('/') + movName);
            }
            candidates << dir.filePath(QStringLiteral("Transcodes_ProRes/") + movName)
                       << dir.filePath(QStringLiteral("../Transcodes_ProRes/") + dir.dirName()
                                       + QLatin1Char('/') + movName);
            for (const QString &candidate : std::as_const(candidates)) {
                const QFileInfo movInfo(candidate);
                if (!movInfo.isFile() || movInfo.size() <= 0)
                    continue;
                const MediaInfo probed = MediaProbe::probe(movInfo.absoluteFilePath());
                if (!probed.ok || qAbs(probed.durationUs - asset.durationUs) > 500'000)
                    continue;
                const bool prores = std::any_of(
                    probed.streams.cbegin(), probed.streams.cend(), [](const StreamInfo &stream) {
                        return stream.type == StreamInfo::Type::Video && !stream.attachedPicture
                            && stream.codecName == QLatin1String("prores");
                    });
                if (!prores)
                    continue;
                relinks.append({asset.id, asset.path, movInfo.absoluteFilePath(), probed});
                break;
            }
        }
        if (relinks.isEmpty())
            return 0;

        QHash<QString, QString> remap;
        for (const Relink &relink : std::as_const(relinks))
            remap.insert(relink.from, relink.to);
        remapProjectPaths(remap);
        for (const Relink &relink : std::as_const(relinks)) {
            drift::MediaAsset *asset = m_app->m_project.asset(relink.assetId);
            if (!asset)
                continue;
            const int oldBinCorrection = drift::rotationCorrectionOf(*asset);
            for (const StreamInfo &stream : relink.info.streams) {
                if (stream.type != StreamInfo::Type::Video || stream.attachedPicture)
                    continue;
                asset->width = stream.width;
                asset->height = stream.height;
                asset->fps = stream.fps;
                asset->rotationDegrees = stream.rotationDegrees;
                asset->codecName = stream.codecName;
                break;
            }
            asset->durationUs = relink.info.durationUs;
            asset->frameRateKnown = true;
            asset->variableFrameRate = false;
            asset->editFriendly = true;
            const int newBinCorrection = drift::rotationCorrectionOf(*asset);
            m_app->m_project.forEachTrackList([&](QList<drift::Track> &tracks) {
                for (drift::Track &track : tracks) {
                    for (drift::Clip &clip : track.clips) {
                        if (clip.assetId != relink.assetId)
                            continue;
                        clip.rotationCorrection =
                            ((clip.rotationCorrection - oldBinCorrection + newBinCorrection) % 360 + 360) % 360;
                        drift::appdetail::refreshClipFrame(m_app->m_project, clip);
                    }
                }
            });
        }
        if (m_app->m_assetLibrary)
            m_app->m_assetLibrary->setProject(&m_app->m_project);
        m_app->notifyTracksChanged();
        return int(relinks.size());
    };
    const auto withRelinkNote = [this](const QString &message, int relinked) {
        if (relinked <= 0)
            return message;
        setDirty(true);
        return QStringLiteral("%1. %2")
            .arg(message, tr("Relinked %n clip(s) to ProRes transcodes", nullptr, relinked));
    };
    if (result->kind == LoadResult::Kind::Interchange) {
        m_app->applyParsedProject(std::move(*result->parsed));
        m_embeddedSources.clear();
        setCurrentProjectPath(QString());
        setDirty(true);
        clearOwnSession();
        m_app->setProjectLayoutChosen(true);
        if (m_app->m_assetLibrary)
            m_app->m_assetLibrary->setProject(&m_app->m_project);
        const int missing = m_app->m_assetLibrary ? m_app->m_assetLibrary->missingCount() : 0;
        const QString name = result->projectName.isEmpty() ? projectNameForUrl(url) : result->projectName;
        QString message = result->skipped > 0
            ? tr("Imported %1 — %n item(s) left out. See Import/Export for details.", nullptr, result->skipped)
                  .arg(name)
            : tr("Imported %1").arg(name);
        if (missing > 0)
            message += QLatin1Char(' ') + tr("%n media file(s) could not be found.", nullptr, missing);
        m_app->setLastMessage(message, missing > 0 || result->skipped > 0 ? QStringLiteral("warning")
                                                                           : QStringLiteral("success"));
        reportMissingFonts({});
        finishProjectLoad(true, message);
        return;
    }

    const drift::bundle::BundleInfo &bundle = result->bundle;
    const QHash<QString, QString> &remap = result->remap;
    m_pendingPathRemap = remap;
    m_pendingPackages.seed = result->packagesDir;
    m_pendingPackages.takeSeed = true;
    m_lastImportedFonts = drift::bundle::importBundledFonts(bundle.media, result->extractDir);
    if (!m_lastImportedFonts.isEmpty()) {
        drift::text::clearLayoutCache();
#ifdef DRIFT_WITH_SKIA
        drift::skia::clearTextGeometryCache();
#endif
        emit m_app->userFontsChanged();
    }
    // A project saved without a title would open as "Untitled Project", which reads as if the
    // file had opened empty. The file name is what the user knows it by.
    const QString storedName = result->parsed->project.name().trimmed();
    if (storedName.isEmpty() || storedName == QLatin1String("Untitled Project")) {
        if (const QString fileName = projectNameForUrl(url); !fileName.isEmpty())
            result->parsed->project.setName(fileName);
    }
    m_app->applyParsedProject(std::move(*result->parsed));

    m_embeddedSources.clear();
    for (const drift::bundle::MediaEntry &entry : bundle.media) {
        if (entry.embedded && entry.role == drift::bundle::MediaRole::Source
            && entry.resourceOf.isEmpty())
            m_embeddedSources.insert(remap.value(entry.originalPath, entry.originalPath));
    }

    // Not the staged path: on Android that lives in the cache the startup sweep clears, and
    // Save-in-place has to write back to the document the user actually opened. projectLocation
    // upgrades the picker's one-shot grant to a persistable read+write one on the way.
    // A pending save is the unsaved work of a save that never finished: untitled, so Save asks where.
    const QString location = result->recovered ? QString() : projectLocation(url);
    const int relinked = autoRelinkCoLocatedProRes(location);
    setCurrentProjectPath(location);
    if (result->recovered) {
        setDirty(true);
        clearOwnSession();
        // Empty for a damaged file, which is not a session.
        markSessionRestored(result->recoveredId);
    } else {
        addRecentProject(location);
        clearOwnSession();
    }
    m_app->setProjectLayoutChosen(true);
    const int missing = m_app->m_assetLibrary->missingCount();
    QString message = withRelinkNote(
        missing > 0 ? tr("Project loaded, but %n media file(s) could not be found", nullptr, missing)
                    : tr("Project loaded"),
        relinked);
    if (!m_loadReport.lost.isEmpty())
        message = tr("Parts of this project are damaged and were left out. The file is unchanged; saving asks for a new place.");
    else if (result->recovered)
        message = tr("Recovered unsaved work");
    else if (!m_loadReport.repaired.isEmpty())
        message += QLatin1Char(' ') + tr("The file was damaged and has been read from its second copy. Save the project to repair it.");
    if (!result->damaged.isEmpty())
        message += QLatin1Char(' ') + tr("%n embedded media file(s) are damaged and show as offline: %1.", nullptr, int(result->damaged.size()))
                                          .arg(result->damaged.join(QStringLiteral(", ")));
    if (!m_lastImportedFonts.isEmpty())
        message += QLatin1Char(' ') + tr("Added fonts from the project: %1.").arg(m_lastImportedFonts.join(QStringLiteral(", ")));
    m_app->setLastMessage(message, missing > 0 || !result->damaged.isEmpty() || !m_loadReport.isEmpty() ? QStringLiteral("warning")
                                                                            : QStringLiteral("success"));
    reportMissingAddons(bundle.addons);
    reportMissingFonts(bundle.addons);
    finishProjectLoad(true, message);
}

void ProjectFileController::reportMissingFonts(const QList<drift::bundle::AddonRef> &bundleAddons)
{
    m_bundleAddons = bundleAddons;
    m_lastMissingFonts.clear();
    for (const drift::bundle::MissingFont &font : drift::bundle::collectMissingFonts(m_app->m_project, bundleAddons)) {
        m_lastMissingFonts.append(QVariantMap{
            {QStringLiteral("family"), font.family},
            {QStringLiteral("clips"), font.clips},
            {QStringLiteral("addonId"), font.addonId},
            {QStringLiteral("addonName"), font.addonName},
        });
    }
    if (!m_lastMissingFonts.isEmpty())
        emit missingFonts(m_lastMissingFonts);
}

drift::MissingFontGroups ProjectFileController::missingFontGroups() const
{
    drift::MissingFontGroups out;
    for (const drift::bundle::MissingFont &font : drift::bundle::collectMissingFonts(m_app->m_project, m_bundleAddons)) {
        const drift::MissingFontFamily entry{font.family, font.clips};
        if (font.addonId.isEmpty()) {
            out.missing.append(entry);
            continue;
        }
        auto group = std::find_if(out.addons.begin(), out.addons.end(),
                                  [&](const drift::MissingFontAddon &a) { return a.id == font.addonId; });
        if (group == out.addons.end()) {
            out.addons.append({font.addonId, font.addonName, QString(), {}});
            group = out.addons.end() - 1;
        }
        group->families.append(entry);
    }
    return out;
}

void ProjectFileController::warnFontsNotEmbedded(const QStringList &families)
{
    if (families.isEmpty())
        return;
    m_app->setLastMessage(tr("Not embedded: %1. The font's licence forbids it, so it has to be installed where the project is opened.")
                              .arg(families.join(QStringLiteral(", "))),
                          QStringLiteral("warning"));
}

void ProjectFileController::reportMissingAddons(const QList<drift::bundle::AddonRef> &addons)
{
    QList<drift::MissingAddon> missing;
    for (const drift::bundle::AddonRef &addon : addons) {
        if (drift::addon::installedAddon(addon.id))
            continue;
        missing.append(drift::MissingAddon{
            .id = addon.id,
            .name = addon.name.isEmpty() ? addon.id : addon.name,
            .version = addon.version,
            .kinds = addon.kinds,
        });
    }
    if (!missing.isEmpty())
        emit missingAddons(missing);
}

void ProjectFileController::remapProjectPaths(const QHash<QString, QString> &remap)
{
    if (remap.isEmpty())
        return;

    // Tiles are keyed on the old paths, and a source that was missing is blacklisted until
    // this runs — without it a relinked clip's filmstrip never comes back.
    m_app->m_filmstripTiles.clear();
    remapPaths(m_app->m_project, remap);
}

void ProjectFileController::remapPaths(drift::Project &project, const QHash<QString, QString> &remap)
{
    if (remap.isEmpty())
        return;
    remapPaths(project, [&remap](const QString &path) -> std::optional<QString> {
        const auto it = remap.constFind(path);
        if (it == remap.constEnd())
            return std::nullopt;
        return it.value();
    });
}

void ProjectFileController::remapPaths(drift::Project &project, const PathMap &map)
{
    const auto repoint = [&map](QString &path) {
        if (path.isEmpty())
            return false;
        const std::optional<QString> to = map(path);
        if (!to || *to == path)
            return false;
        path = *to;
        return true;
    };

    for (drift::MediaAsset &asset : project.assets()) {
        if (repoint(asset.path)) {
            asset.thumbnailPath.clear();
            asset.filmstripPath.clear();
            drift::stampSourceFingerprint(asset);
        }
    }

    // A relinked copy has a new path and mtime, which the fingerprint reads as a different file.
    // The size still has to agree: the transcript is only carried over for the same bytes.
    QHash<QString, drift::TranscriptPtr> transcripts = project.transcripts();
    for (auto it = transcripts.begin(); it != transcripts.end(); ++it) {
        if (!it.value())
            continue;
        QString path = it.value()->source.path;
        if (!repoint(path))
            continue;
        const drift::SourceFingerprint moved = drift::SourceFingerprint::of(path);
        if (moved.size != it.value()->source.size)
            continue;
        auto updated = std::make_shared<drift::Transcript>(*it.value());
        updated->source = moved;
        it.value() = std::move(updated);
    }
    project.setTranscripts(transcripts);

    project.forEachTrackList([&](QList<drift::Track> &tracks) {
        for (drift::Track &track : tracks) {
            for (drift::Clip &clip : track.clips) {
                // Masks live on adjustment clips, which this flat walk already covers.
                repoint(clip.mask.mediaPath);
                repoint(clip.mask.mediaFgrPath);
                for (QString &patch : clip.mask.mediaPatches)
                    repoint(patch);
                repoint(clip.faceTrackPath);
                repoint(clip.depthPath);
                repoint(clip.legacyStabilizePath);
                for (drift::VectorSlotValue &slot : clip.vector.slotValues) {
                    if (slot.type == drift::VectorSlotValue::Type::Image)
                        repoint(slot.image);
                }
                for (drift::TextShadingLayer &layer : clip.textStyle.layers)
                    repoint(layer.paint.texture.path);
                for (drift::TextShadingLayer &layer : clip.shapeStyle.layers)
                    repoint(layer.paint.texture.path);
                for (drift::Effect &effect : clip.effects) {
                    const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                    if (!def)
                        continue;
                    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
                        if (!spec.isFilePath())
                            continue;
                        auto it = effect.parameters.find(spec.key);
                        if (it == effect.parameters.end())
                            continue;
                        QString path = it.value().toString();
                        if (repoint(path))
                            it.value() = path;
                    }
                }
                if (repoint(clip.path)) {
                    // Cache renders keyed on the old path; AssetLibrary and
                    // restoreFilmstripsAfterLoad regenerate them for the new one.
                    clip.thumbnailPath.clear();
                    clip.filmstripPath.clear();
                    // The renderer reads the vector document via clip.vector, not clip.path.
                    if (clip.type == drift::ClipType::Vector && !clip.vector.isInline())
                        clip.vector.path = clip.path;
                    if (clip.type == drift::ClipType::Model3d)
                        clip.model3d.path = clip.path;
                    if (clip.type == drift::ClipType::Pdf)
                        clip.pdf.path = clip.path;
                }
            }
        }
    });
}

void ProjectFileController::rehydrateMissingSources()
{
#ifdef Q_OS_ANDROID
    // <AppData>/imports is where every SAF import lands, and nothing sweeps it — so a missing file
    // means the whole app-storage tree went (uninstall, "clear storage") or the project came from
    // another device. The document the media was picked from is the only way back.
    QList<QUrl> pending;
    QStringList missingPaths;
    for (const drift::MediaAsset &asset : m_app->m_project.assets()) {
        if (asset.sourceUri.isEmpty() || QFileInfo::exists(asset.path))
            continue;
        pending.append(QUrl(asset.sourceUri));
        missingPaths.append(asset.path);
    }
    if (pending.isEmpty())
        return;

    const int generation = ++m_loadGeneration;
    auto *watcher = new QFutureWatcher<QHash<QString, QString>>(this);
    connect(watcher, &QFutureWatcher<QHash<QString, QString>>::finished, this,
            [this, watcher, generation]() {
                watcher->deleteLater();
                // Another project opened while the copies ran; this one's paths are gone.
                if (generation != m_loadGeneration)
                    return;

                const QHash<QString, QString> remap = watcher->result();
                if (remap.isEmpty())
                    return;

                // Rewrites the assets, the clips' duplicated paths, matte and face-track paths and
                // every file-path effect param, and clears the caches keyed on the old ones.
                remapProjectPaths(remap);

                // remapProjectPaths edits the document directly, so the bin and the timeline have
                // to be told; a load has already cleared undo, and a restored file is not an edit.
                if (m_app->m_assetLibrary)
                    m_app->m_assetLibrary->setProject(&m_app->m_project);
                m_app->m_bin->folderModel()->setProject(&m_app->m_project);
                m_app->restoreFilmstripsAfterLoad();
                m_app->notifyTracksChanged();
            });

    watcher->setFuture(QtConcurrent::run([pending, missingPaths]() {
        QHash<QString, QString> remap;
        for (int i = 0; i < pending.size(); ++i) {
            // Empty when the grant expired or the user revoked it, or the document is simply gone.
            // The asset then stays missing, which is exactly where it was a moment ago.
            const QString restored = materializeContentUrl(pending.at(i));
            if (!restored.isEmpty())
                remap.insert(missingPaths.at(i), restored);
        }
        return remap;
    }));
#endif
}

void ProjectFileController::newProject(bool silent)
{
    m_app->sceneGraph()->close();
    m_app->setPlaying(false);
    m_app->resetSessionState();
    // Whole-document replacement rather than resetToDefaultTimeline(), which only clears the
    // tracks — the asset pool, name, canvas size, bookmarks, work area and background all used to
    // survive into the "new" project.
    m_app->m_project = drift::Project{};
    m_packages.openNew(m_app->m_project.id());
    refreshSceneCode(/*opened=*/true);
    emit packagesOpened();
    m_app->m_project.setAuthor(QSettings().value(QStringLiteral("authorName")).toString());
    {
        const QString ears = QSettings().value(QStringLiteral("spatial/ears")).toString();
        if (m_earLibrary->contains(ears)) {
            drift::SpatialAudioSettings settings = m_app->m_project.spatialAudio();
            settings.ears = ears;
            m_app->m_project.setSpatialAudio(settings);
        }
    }
    m_embeddedSources.clear();
    takeLoadOutcome({}, {});
    if (m_app->m_assetLibrary)
        m_app->m_assetLibrary->setProject(&m_app->m_project, true);
    m_app->m_bin->folderModel()->setProject(&m_app->m_project);
    m_app->m_bin->setCurrentFolderId(QString());
    m_app->m_playback.setProject(&m_app->m_project);
    m_app->m_undoStack.clear();
    m_app->m_audioChainSlots.clear();
    m_app->clearSelection();
    m_app->setPlayheadUs(0);
    setCurrentProjectPath(QString());
    // Per-project editor prefs: these travel in the project file, so they belong to the document
    // that was just discarded. Same defaults applyProjectJson falls back to.
    m_app->m_snapEnabled = true;
    m_app->m_rippleEnabled = false;
    m_app->m_allowClipOverlap = false;
    m_app->setLoopWorkAreaEnabled(false);
    m_app->setMediaGridMode(true);
    m_app->m_preferences->setAudioMixerVisible(false);
    setDirty(false);
    clearOwnSession();
    sweepBrushMattes();
    // Always notify — even when already false — so the layout chooser reopens
    // after "Decide later" + New Project.
    m_app->m_projectLayoutChosen = false;
    emit m_app->projectLayoutChosenChanged();
    emit m_app->snapEnabledChanged();
    emit m_app->rippleEnabledChanged();
    emit m_app->allowClipOverlapChanged();
    m_app->notifyTracksChanged();
    emit m_app->sequenceTabsChanged();
    emit m_app->bookmarksChanged();
    emit m_app->workAreaChanged();
    emit projectNameChanged();
    emit projectMetadataChanged();
    emit backgroundChanged();
    if (!silent)
        m_app->setLastMessage(tr("New project"));
}

void ProjectFileController::openRecentProject(const QString &path)
{
    if (path.isEmpty())
        return;
    // Recents hold a SAF document as its encoded URI, which fromLocalFile would mangle.
    loadProject(m_app->fileUrl(path));
}

void ProjectFileController::notify(const QString &message, const QString &kind)
{
    m_app->setLastMessage(message, kind);
}

ProjectFileController::FolderCapture ProjectFileController::captureFolder() const
{
    FolderCapture capture;
    capture.project = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    capture.guides = m_app->sessionJson().value(QStringLiteral("guides")).toObject();
    capture.preserved = m_preserved;
    capture.revision = m_dirtyRevision;
    return capture;
}

QJsonObject ProjectFileController::currentDocument() const
{
    return m_app->m_project.toJson(true);
}

void ProjectFileController::markFolderClean(const std::shared_ptr<const drift::Project> &project)
{
    markClean(project);
    clearOwnSession(true);
}

void ProjectFileController::loadProjectFolder(const QString &path)
{
    if (!beginProjectLoad()) {
        m_app->setLastMessage(tr("Still opening a project — try again in a moment."),
                              QStringLiteral("warning"));
        return;
    }
    const QString root = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const ProjectFolderController::Composed composed = ProjectFolderController::compose(root);
    QString error;
    std::optional<AppController::ParsedProject> parsed;
    if (composed.contents.project.isEmpty()) {
        error = tr("%1 isn’t a project folder (there is no project.json in it)").arg(QFileInfo(root).fileName());
    } else if (!composed.ok) {
        for (const drift::projdir::Problem &p : composed.problems) {
            if (p.severity == QLatin1String("error")) {
                error = QStringLiteral("%1:%2:%3: %4").arg(p.file).arg(p.line).arg(p.column).arg(p.message);
                break;
            }
        }
    } else if (auto result = AppController::parseProjectJson(composed.doc)) {
        parsed = std::move(*result);
        parsed->preserved = composed.preserved;
        for (const drift::parts::PreservedPart &part : composed.preserved.parts) {
            if (part.skipped)
                parsed->report.newer.append(part.path);
        }
    } else {
        error = result.error();
    }
    if (!parsed) {
        m_app->setLastMessage(error, QStringLiteral("error"));
        finishProjectLoad(false, error);
        return;
    }
    ++m_loadGeneration;
    m_pendingPackages.folder = root;
    m_app->applyParsedProject(std::move(*parsed));
    m_embeddedSources.clear();
    setCurrentProjectPath(root);
    addRecentProject(root);
    clearOwnSession();
    m_app->setProjectLayoutChosen(true);
    m_folder->activate(root, composed);
    // Scripts changed since the files were last written: the open project is ahead of the folder.
    if (composed.scriptsChangedDoc)
        m_folder->scheduleWrite();
    const int missing = m_app->m_assetLibrary->missingCount();
    const QString message = missing > 0
        ? tr("Project folder loaded, but %n media file(s) could not be found", nullptr, missing)
        : tr("Project folder loaded");
    m_app->setLastMessage(message, missing > 0 ? QStringLiteral("warning") : QStringLiteral("success"));
    finishProjectLoad(true, message);
}

void ProjectFileController::detachGenerated(const QString &clipId, const QString &script)
{
    const drift::Project before = m_app->m_project;
    drift::Project after = before;
    int changed = 0;
    after.forEachTrackList([&](QList<drift::Track> &tracks) {
        for (drift::Track &track : tracks) {
            bool touched = false;
            for (drift::Clip &clip : track.clips) {
                const bool match = !clip.generatedBy.isEmpty()
                    && (clipId.isEmpty() ? (script.isEmpty() || clip.generatedBy == script) : clip.id == clipId);
                if (!match)
                    continue;
                clip.generatedBy.clear();
                touched = true;
                ++changed;
            }
            // A generated track holding a detached clip would be removed with the rest of its script's
            // output, taking the clip with it.
            if (!track.generatedBy.isEmpty() && (touched || (clipId.isEmpty() && (script.isEmpty() || track.generatedBy == script))))
                track.generatedBy.clear();
        }
    });
    if (clipId.isEmpty()) {
        for (auto it = after.assets().begin(); it != after.assets().end(); ++it) {
            if (!it->generatedBy.isEmpty() && (script.isEmpty() || it->generatedBy == script)) {
                it->generatedBy.clear();
                ++changed;
            }
        }
    }
    if (!changed)
        return;
    m_app->m_undoStack.push(new drift::ProjectSnapshotCommand(
        &m_app->m_project, before, std::move(after), clipId.isEmpty() ? tr("Detach generated items") : tr("Detach clip")));
    m_app->notifyTracksChanged();
}

void ProjectFileController::applyFolderProject(drift::Project project, bool guidesPresent, bool guidesEnabled,
                                               QStringList guidesActive, QList<drift::GuideSet> guideSets,
                                               const QString &label)
{
    const drift::Project before = m_app->m_project;
    const QString id = project.id();
    const auto transcripts = project.transcripts();
    // The command's redo() assigns the snapshot, which keeps the live id and transcripts rather than
    // the new project's, so those are put back afterwards.
    m_app->m_undoStack.push(new drift::ProjectSnapshotCommand(&m_app->m_project, before, std::move(project), label));
    m_app->m_project.setId(id);
    m_app->m_project.setTranscripts(transcripts);
    adoptUsedPackages(m_app->m_project);
    refreshSceneCode();

    if (guidesPresent) {
        m_app->m_preview->restoreGuidesEnabled(guidesEnabled);
        m_app->m_projectGuideSets.clear();
        for (const drift::GuideSet &set : guideSets) {
            if (!set.id.isEmpty())
                m_app->m_projectGuideSets.append(set);
        }
        m_app->m_activeGuideSets.clear();
        for (const QString &id : guidesActive) {
            if (m_app->findGuideSet(id) && !m_app->m_activeGuideSets.contains(id))
                m_app->m_activeGuideSets.append(id);
        }
        emit m_app->guidesChanged();
    }
    if (m_app->m_assetLibrary) {
        m_app->m_assetLibrary->syncToProject();
        m_app->m_assetLibrary->ensureAllMedia();
    }
    m_app->notifyTracksChanged();
    if (m_app->mcp()) {
        m_app->mcp()->setPendingChangeLabel(label);
        m_app->mcp()->bumpEditRevision();
    }
    m_app->setLastMessage(label);
    emit projectNameChanged();
    emit backgroundChanged();
}

void ProjectFileController::adoptFolder(const QString &path, const drift::projdir::FileMap &files,
                                        const std::shared_ptr<const drift::Project> &project)
{
    const QString root = QDir::cleanPath(path);
    m_embeddedSources.clear();
    setCurrentProjectPath(root);
    addRecentProject(root);
    ProjectFolderController::Composed composed;
    composed.contents.project = files;
    m_folder->activate(root, composed);
    relocatePackages();
    adoptUsedPackages(m_app->m_project);
    markClean(project);
    clearOwnSession(true);
}

void ProjectFileController::exportBundleCopy(const QUrl &url)
{
    const QString path = writeTargetPath(url);
    if (path.isEmpty()) {
        m_app->setLastMessage(tr("That save location isn’t valid"), QStringLiteral("error"));
        return;
    }
    flushSceneGraph();
    adoptUsedPackages(m_app->m_project);
    auto capture = std::make_shared<SaveCapture>(captureSave(/*embedSource=*/false));
    (void)QtConcurrent::run([this, path, url, capture]() {
        drift::bundle::WriteRequest request;
        Expected<> status = writeBundle(path, *capture, {}, &request);
        bool ok = status.has_value();
        if (ok) {
            status = commitWriteTarget(path, url, {});
            ok = status.has_value();
        } else {
            discardWriteTarget(path, url);
        }
        const QString error = status ? QString() : status.error();
        QMetaObject::invokeMethod(
            this,
            [this, ok, error, path]() {
                m_app->setLastMessage(ok ? tr("Exported %1").arg(QFileInfo(path).fileName()) : error,
                                      ok ? QStringLiteral("success") : QStringLiteral("error"));
            },
            Qt::QueuedConnection);
    });
}

QList<drift::RecentProject> ProjectFileController::recentProjects() const
{
    QSettings settings;
    const QStringList paths = settings.value(QStringLiteral("recentProjects")).toStringList();
    QVariantMap ids = settings.value(QStringLiteral("recentProjectIds")).toMap();
    const QString thumbDir = drift::storage::dir(drift::storage::Location::Thumbs);
    bool idsChanged = false;
    QList<drift::RecentProject> out;
    for (const QString &path : paths) {
        const bool isContent = path.startsWith(QLatin1String("content://"), Qt::CaseInsensitive);
        QString id = ids.value(path).toString();
        if (id.isEmpty() && !isContent && QFileInfo(path).isFile()) {
            if (const auto manifest = drift::bundle::readManifest(path)) {
                id = manifest->projectId;
                ids.insert(path, id);
                idsChanged = true;
            }
        }
        const QString thumbPath = id.isEmpty() ? QString() : QDir(thumbDir).filePath(drift::projectPathKey(id) + QStringLiteral(".jpg"));
        const QString thumbnail =
            !thumbPath.isEmpty() && QFileInfo::exists(thumbPath) ? QUrl::fromLocalFile(thumbPath).toString()
                                                                 : QString();
        if (isContent) {
            // QFileInfo knows nothing about a document id, so every Android recent used to render
            // as "(missing)". The provider is the only thing that can answer either question.
            out.append(drift::RecentProject{
                .path = path,
                .name = AndroidUri::displayName(QUrl(path)),
                .exists = projectLocationExists(path),
                .thumbnail = thumbnail,
                .modified = QDateTime(),
                .sizeBytes = 0,
            });
            continue;
        }
        const QFileInfo info(path);
        out.append(drift::RecentProject{
            .path = path,
            .name = info.fileName(),
            .exists = info.exists(),
            .thumbnail = thumbnail,
            .modified = info.exists() ? info.lastModified() : QDateTime(),
            .sizeBytes = info.exists() ? info.size() : qint64(0),
        });
    }
    if (idsChanged)
        settings.setValue(QStringLiteral("recentProjectIds"), ids);
    return out;
}

void ProjectFileController::queueSaveThumbnail(const QString &location)
{
    // Compositing drives the decoder pool that playback is also using, so a save while playing
    // simply goes without a new thumbnail rather than interrupting it.
    if (location.isEmpty() || m_isolatedSession || m_app->m_playing || m_app->m_project.tracks().isEmpty())
        return;
    const QString thumbs = drift::storage::dir(drift::storage::Location::Thumbs);
    if (thumbs.isEmpty())
        return;
    const QString projectId = m_app->m_project.id();
    const QString key = drift::projectPathKey(projectId);
    if (key.isEmpty())
        return;
    const QString outPath = QDir(thumbs).filePath(QStringLiteral("%1.jpg").arg(key));
    {
        QSettings settings;
        QVariantMap ids = settings.value(QStringLiteral("recentProjectIds")).toMap();
        ids.insert(location, projectId);
        settings.setValue(QStringLiteral("recentProjectIds"), ids);
    }

    const drift::TimeUs playheadUs = m_app->m_playheadUs;
    const double previewScale = m_app->m_project.width() > 640 ? 640.0 / m_app->m_project.width() : 1.0;
    const auto snapshot = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    const QPointer<ProjectFileController> self(this);
    (void)QtConcurrent::run([self, snapshot, playheadUs, previewScale, outPath]() {
        FrameCompositor compositor;
        compositor.setProject(snapshot.get());
        FrameCompositor::RenderOptions options;
        options.previewScale = previewScale;
        QImage frame = compositor.compositeAt(playheadUs, options);
        if (frame.isNull())
            return;
        if (frame.width() > 320)
            frame = frame.scaledToWidth(320, Qt::SmoothTransformation);
        QDir().mkpath(QFileInfo(outPath).absolutePath());
        if (!frame.convertToFormat(QImage::Format_RGB32).save(outPath, "JPEG", 85))
            return;
        if (self)
            QMetaObject::invokeMethod(self, [self]() { if (self) emit self->recentProjectsChanged(); }, Qt::QueuedConnection);
    });
}

void ProjectFileController::addRecentProject(const QString &path)
{
    if (path.isEmpty() || m_isolatedSession)
        return;
    QSettings settings;
    QStringList paths = settings.value(QStringLiteral("recentProjects")).toStringList();
    paths.removeAll(path);
    paths.prepend(path);
    while (paths.size() > kMaxRecentProjects)
        paths.removeLast();
    settings.setValue(QStringLiteral("recentProjects"), paths);
    emit recentProjectsChanged();
}

void ProjectFileController::clearRecentProjects()
{
    QSettings settings;
    settings.remove(QStringLiteral("recentProjects"));
    emit recentProjectsChanged();
}

void ProjectFileController::removeRecentProject(const QString &path)
{
    if (path.isEmpty())
        return;
    QSettings settings;
    QStringList paths = settings.value(QStringLiteral("recentProjects")).toStringList();
    if (paths.removeAll(path) == 0)
        return;
    settings.setValue(QStringLiteral("recentProjects"), paths);
    emit recentProjectsChanged();
}

void ProjectFileController::landWrite(const SaveCapture &capture)
{
    // The baseline follows the file even when edits came in during the write: those are what is
    // unsaved now, not what the file holds.
    const std::shared_ptr<const drift::Project> &written = capture.project;
    if (m_dirtyRevision != capture.dirtyRevision) {
        if (written)
            m_savedProject = written;
        return;
    }
    if (written)
        markClean(written);
    else
        setDirty(false);
    clearOwnSession(true);
}

void ProjectFileController::markClean(std::shared_ptr<const drift::Project> baseline)
{
    m_savedProject = std::move(baseline);
    m_packagesUnsaved = false;
    if (!m_dirty)
        return;
    m_dirty = false;
    emit dirtyChanged();
}

void ProjectFileController::setDirty(bool dirty)
{
    if (!dirty) {
        markClean(std::make_shared<const drift::Project>(m_app->m_project)); // a full copy (TrackList copies its clips)
        return;
    }
    ++m_dirtyRevision;
    emit documentEdited();
    if (m_dirty)
        return;
    m_dirty = true;
    emit dirtyChanged();
}

void ProjectFileController::packagesEdited()
{
    markPackagesUnsaved();
    refreshSceneCode();
    m_app->playback()->refreshFrame();
    emit packagesChanged();
}

void ProjectFileController::markPackagesUnsaved()
{
    setDirty(true);
    m_packagesUnsaved = true;
}

void ProjectFileController::flushSceneGraph()
{
    // Missing while the app is built and torn down.
    if (m_app->sceneGraph())
        m_app->sceneGraph()->flush();
}

void ProjectFileController::adoptUsedPackages(const drift::Project &project)
{
    const auto added = ProceduralPackageStore::adoptUsedPackages(project, m_packages.root());
    if (!added)
        m_app->setLastMessage(added.error(), QStringLiteral("warning"));
    if (!added || *added) {
        reloadProceduralCatalog();
        refreshSceneCode();
        emit packagesChanged();
    }
}

void ProjectFileController::openPackages(const drift::Project &project)
{
    m_app->sceneGraph()->close();
    const PendingPackages pending = std::exchange(m_pendingPackages, {});
    if (pending.folder.isEmpty())
        m_packages.open(project.id(), pending.seed, pending.takeSeed);
    else
        m_packages.openFolder(project.id(), pending.folder);
    // Projects older than version 56 left their packages in the library.
    adoptUsedPackages(project);
    refreshSceneCode(/*opened=*/true);
    emit packagesOpened();
}

void ProjectFileController::refreshSceneCode(bool opened)
{
    QStringList scenes;
    bool unseen = opened;
    for (const drift::ProceduralPackage &package : withheldProcedurals()) {
        scenes.append(package.contentHash);
        unseen = unseen || !m_untrustedScenes.contains(package.contentHash);
    }
    const bool notice = !scenes.isEmpty() && (m_sceneCodeNotice || unseen);
    if (scenes == m_untrustedScenes && notice == m_sceneCodeNotice)
        return;
    m_untrustedScenes = scenes;
    m_sceneCodeNotice = notice;
    emit sceneCodeChanged();
}

void ProjectFileController::acceptSceneCode()
{
    acceptWithheldProcedurals();
    refreshSceneCode();
    redrawScenes();
}

void ProjectFileController::redrawScenes()
{
    m_app->playback()->refreshFrame();
    m_app->notifyTracksChanged();
    emit m_app->selectedClipDataChanged();
}

void ProjectFileController::dismissSceneCodeNotice()
{
    m_sceneCodeNotice = false;
    emit sceneCodeChanged();
}

void ProjectFileController::showSceneCodeNotice()
{
    // What was refused may have changed on disk since the project was opened.
    reloadProceduralCatalog();
    const QStringList before = m_untrustedScenes;
    refreshSceneCode();
    if (m_untrustedScenes != before)
        redrawScenes();
    m_sceneCodeNotice = !m_untrustedScenes.isEmpty();
    emit sceneCodeChanged();
}

void ProjectFileController::relocatePackages()
{
    flushSceneGraph();
    const auto moved = m_packages.relocate(m_app->m_project.id(), m_folder->active() ? m_folder->folderPath() : QString());
    if (!moved)
        m_app->setLastMessage(moved.error(), QStringLiteral("error"));
    refreshSceneCode();
    emit packagesChanged();
}

void ProjectFileController::setCurrentProjectPath(const QString &path)
{
    if (m_currentProjectPath == path)
        return;
    if (m_folder->active() && QDir::cleanPath(path) != m_folder->folderPath())
        m_folder->close();
    m_currentProjectPath = path;
    // Cleared by newProject(); set after load/save/package so next launch can reopen.
    if (!m_isolatedSession)
        QSettings().setValue(QStringLiteral("lastSessionPath"), path);
    emit currentProjectPathChanged();
}

void ProjectFileController::flushRecoverySnapshot()
{
    flushSceneGraph();
    // Same two things aboutToQuit does, because on Android it never runs: without the settings
    // write, "reopen last project at startup" also silently never has a path to reopen.
    if (!m_isolatedSession)
        QSettings().setValue(QStringLiteral("lastSessionPath"), m_currentProjectPath);
    if (m_dirty && !recoveryUpToDate())
        writeRecoveryFile();
}
namespace {

// A snapshot without the history beats none: a history too large to serialize must not leave
// the session with no crash recovery at all.
bool writeSessionSnapshot(const drift::RecoveryStore &store, const QString &sessionId,
                          const drift::Project &project, const QJsonObject &session,
                          const drift::parts::PreservedParts &preserved,
                          const drift::HistoryCapture &history, const drift::RecoveryMeta &meta)
{
    Expected<QByteArray> payload = std::unexpected(QString());
    try {
        payload = buildSnapshotPayload(project, session, preserved, history, meta);
    } catch (...) {
    }
    if (!payload && !history.steps.isEmpty()) {
        qWarning("Recovery snapshot with undo history failed; writing it without the history");
        payload = buildSnapshotPayload(project, session, preserved, {}, meta);
    }
    return payload && store.writeSnapshot(sessionId, *payload, meta, QStringLiteral("drift"));
}

} // namespace

void ProjectFileController::writeRecoveryFile(bool synchronous)
{
    // An isolated instance writes nothing of its own: an agent's scratch project is not work
    // anyone would be offered back.
    if (m_isolatedSession)
        return;
    const drift::RecoveryStore store(drift::storage::dir(drift::storage::Location::AppDataRoot));
    if (!m_sessionLock) {
        m_sessionLock = store.claim(m_sessionId);
        if (!m_sessionLock)
            qWarning("Could not lock recovery session %s; another instance may offer it", qPrintable(m_sessionId));
    }

    drift::RecoveryMeta meta;
    meta.originalPath = m_currentProjectPath;
    meta.projectName = m_app->m_project.name();
    meta.savedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    meta.packagesDir = m_packages.root();
    meta.projectId = m_app->m_project.id();
    meta.pid = QCoreApplication::applicationPid();
    const QJsonObject session = m_app->sessionJson();
    const QString sessionId = m_sessionId;

    if (synchronous) {
        // Waits on the worker only: its continuation needs this thread's event loop.
        m_recoveryWrite.waitForFinished();
        ++m_recoveryGeneration;
        if (writeSessionSnapshot(store, sessionId, m_app->m_project, session, m_preserved,
                                 drift::captureHistory(m_app->m_undoStack), meta)) {
            m_recoveryRevision = m_dirtyRevision;
            discardEarlierSession(m_restoredSessionId);
        }
        return;
    }

    // Serializing a large project took tens of milliseconds on the GUI thread every 15 seconds,
    // playing or not. The snapshot playback already keeps is reused when it is current, so the
    // only GUI-thread cost left is the session fields above.
    // Also while a finished write's continuation is still queued, which may be about to clear
    // what this one would write.
    if (m_recoveryWrite.isRunning() || m_recoveryPromotePending)
        return;
    std::shared_ptr<const drift::Project> snapshot = m_app->m_playback.projectSnapshot(&m_app->m_project);
    if (!snapshot)
        snapshot = std::make_shared<const drift::Project>(m_app->m_project.detachedCopy());
    const drift::HistoryCapture history = drift::captureHistory(m_app->m_undoStack);
    const quint64 generation = m_recoveryGeneration;
    const quint64 revision = m_dirtyRevision;
    m_recoveryPromotePending = true;
    m_recoveryWrite = QtConcurrent::run([store, sessionId, snapshot, session, preserved = m_preserved, history, meta]() -> bool {
        // An exception would skip the continuation below and leave the pending flag set, which
        // would stop every later snapshot: report it as a failed write instead.
        try {
            return writeSessionSnapshot(store, sessionId, *snapshot, session, preserved, history, meta);
        } catch (...) {
            return false;
        }
    });
    m_recoveryWrite.then(this, [this, store, sessionId, generation, revision](bool written) {
        m_recoveryPromotePending = false;
        // The session was cleared (a save, a new project) while this was being written.
        if (generation != m_recoveryGeneration) {
            if (written)
                store.clearSnapshots(sessionId);
            return;
        }
        if (!written)
            return;
        m_recoveryRevision = revision;
        discardEarlierSession(m_restoredSessionId);
    });
}

void ProjectFileController::clearOwnSession(bool documentSaved)
{
    ++m_recoveryGeneration;
    m_recoveryRevision = std::numeric_limits<quint64>::max();
    if (!m_isolatedSession)
        drift::RecoveryStore(drift::storage::dir(drift::storage::Location::AppDataRoot)).clearSnapshots(m_sessionId);
    if (documentSaved)
        discardEarlierSession(m_restoredSessionId);
    else
        m_restoredSessionId.clear();
}

void ProjectFileController::discardEarlierSession(const QString &sessionId)
{
    if (sessionId.isEmpty() || m_isolatedSession)
        return;
    drift::RecoveryStore(drift::storage::dir(drift::storage::Location::AppDataRoot)).remove(sessionId);
    if (m_restoredSessionId == sessionId)
        m_restoredSessionId.clear();
    m_restoredSessions.remove(sessionId);
    m_sessionPackagesDirs.remove(sessionId);
    refreshRecoverySessions();
}

void ProjectFileController::detectRecoveryFile()
{
    refreshRecoverySessions();
}

void ProjectFileController::refreshRecoverySessions()
{
    if (m_isolatedSession)
        return;
    const drift::RecoveryStore store(drift::storage::dir(drift::storage::Location::AppDataRoot));
    store.sweepSettledPending();

    QList<drift::RecoveryInfo> sessions;
    const QList<drift::RecoverySession> dead = store.deadSessions(m_sessionId);
    for (const drift::RecoverySession &session : dead) {
        if (m_restoredSessions.contains(session.id))
            continue;
        drift::RecoveryInfo info;
        info.sessionId = session.id;
        if (session.kind == drift::RecoverySession::Kind::PendingSave) {
            // A bundle that cannot even be opened is no use to anyone.
            if (!drift::bundle::readManifest(session.files.constFirst()))
                continue;
            info.projectName = session.meta.projectName;
            info.savedAt = session.meta.savedAt;
            info.originalPath = session.destination;
            sessions.append(info);
            continue;
        }
        // Only a session with a snapshot that can be read is offered: choosing it must not end
        // in "couldn't read".
        const auto contents = drift::readSessionContents(store, session.id);
        if (!contents) {
            qWarning("Recovery session %s has no readable snapshot", qPrintable(session.id));
            continue;
        }
        const auto either = [](const QString &noted, const QString &inFile) { return noted.isEmpty() ? inFile : noted; };
        info.originalPath = either(session.meta.originalPath, contents->meta.originalPath);
        info.projectName = either(session.meta.projectName, contents->meta.projectName);
        info.savedAt = either(session.meta.savedAt, contents->meta.savedAt);
        m_sessionPackagesDirs.insert(session.id, either(session.meta.packagesDir, contents->meta.packagesDir));
        sessions.append(info);
    }

    const drift::RecoveryInfo newest = sessions.isEmpty() ? drift::RecoveryInfo{} : sessions.constFirst();
    if (sessions == m_recoverySessions && newest == m_recoveryInfo)
        return;
    m_recoverySessions = sessions;
    m_recoveryInfo = newest;
    m_recoveryAvailable = !sessions.isEmpty();
    emit recoveryChanged();
}

void ProjectFileController::restoreAutosave(const QString &sessionId)
{
    const QString id = sessionId.isEmpty() ? m_recoveryInfo.sessionId : sessionId;
    drift::RecoveryInfo info;
    for (const drift::RecoveryInfo &candidate : std::as_const(m_recoverySessions)) {
        if (candidate.sessionId == id)
            info = candidate;
    }
    if (id.isEmpty() || info.sessionId.isEmpty()) {
        m_app->setLastMessage(tr("No recovery file found"), QStringLiteral("warning"));
        return;
    }

    const QString base = drift::storage::dir(drift::storage::Location::AppDataRoot);
    if (id.startsWith(QLatin1String("pending-"))) {
        const drift::RecoveryStore store(base);
        QString bundle;
        const QList<drift::RecoverySession> all = store.allSessions();
        for (const drift::RecoverySession &session : all) {
            if (session.id == id)
                bundle = session.files.constFirst();
        }
        if (bundle.isEmpty()) {
            m_app->setLastMessage(tr("No recovery file found"), QStringLiteral("warning"));
            return;
        }
        m_loadAsRecovered = true;
        m_loadRecoveredId = id;
        loadProject(QUrl::fromLocalFile(bundle));
        return;
    }

    m_recoveryPackagesDir = m_sessionPackagesDirs.value(id);
    loadSnapshot(info.originalPath, id, tr("Recovered unsaved work"), [base, id](const auto &accept) {
        return drift::RecoveryStore(base).read(id, accept);
    });
}

void ProjectFileController::loadSnapshot(const QString &originalPath, const QString &sessionId,
                                         const QString &note, SnapshotReader reader)
{
    if (!beginProjectLoad()) {
        m_app->setLastMessage(tr("Still opening a project — try again in a moment."),
                       QStringLiteral("warning"));
        return;
    }

    const int generation = ++m_loadGeneration;
    (void)QtConcurrent::run([this, originalPath, sessionId, note, reader = std::move(reader), generation]() {
        auto result = std::make_shared<LoadResult>();
        result->kind = LoadResult::Kind::Recovery;
        result->originalPath = originalPath;
        result->sessionId = sessionId;
        result->note = note;
        QString error;
        // The newest snapshot that is whole, then the older ones: a write cut short must not cost the
        // session. One with parts missing is better than nothing.
        std::optional<AppController::ParsedProject> partial;
        (void)reader([&](const QByteArray &payload) {
            auto loaded = readSnapshot(payload);
            if (!loaded) {
                error = loaded.error();
                return false;
            }
            const bool whole = loaded->report.lost.isEmpty();
            auto &target = whole ? result->parsed : partial;
            if (!target)
                target = AppController::parsedFrom(std::move(*loaded));
            return whole;
        });
        if (!result->parsed)
            result->parsed = std::move(partial);
        if (!result->parsed) {
            result->error = error.isEmpty() ? QCoreApplication::translate("ProjectFileController", "Couldn’t read the recovery file")
                                            : error;
        }
        QMetaObject::invokeMethod(
            this, [this, generation, result]() { finishLoad(generation, QUrl(), result); },
            Qt::QueuedConnection);
    });
}

QList<drift::BackupInfo> ProjectFileController::projectBackups() const
{
    QList<drift::BackupInfo> backups;
    const QList<drift::BackupEntry> entries =
        drift::BackupStore(drift::storage::dir(drift::storage::Location::AppDataRoot)).list(drift::projectPathKey(m_app->m_project.id()));
    for (const drift::BackupEntry &entry : entries)
        backups.append({entry.id, entry.time, entry.size});
    return backups;
}

void ProjectFileController::restoreBackup(const QString &id)
{
    const QString base = drift::storage::dir(drift::storage::Location::AppDataRoot);
    const QString key = drift::projectPathKey(m_app->m_project.id());
    if (!drift::BackupStore(base).read(key, id)) {
        m_app->setLastMessage(tr("That earlier version is no longer available"), QStringLiteral("warning"));
        return;
    }
    // Untitled, so Save asks where to put it and the file this came from stays as it is.
    loadSnapshot(QString(), QString(), tr("Restored an earlier version, unsaved"),
                 [base, key, id](const auto &accept) -> std::optional<QByteArray> {
                     const auto bytes = drift::BackupStore(base).read(key, id);
                     if (bytes && accept(*bytes))
                         return bytes;
                     return std::nullopt;
                 });
}

void ProjectFileController::backupFolderDocument(const std::shared_ptr<const drift::Project> &project)
{
    if (m_isolatedSession || !project)
        return;
    storeBackup(drift::storage::dir(drift::storage::Location::AppDataRoot), guardedBackup([&] {
        drift::SaveParts save;
        save.session = sessionDocFromJson(m_app->sessionJson());
        drift::bundle::WriteRequest request;
        drift::parts::WriteOptions options;
        options.preserved = &m_preserved;
        request.parts = drift::parts::writeParts(*project, save, options);
        request.projectId = project->id();
        request.title = project->name();
        request.author = project->author();
        request.description = project->description();
        request.createdAt = project->createdAt();
        request.modifiedAt = project->modifiedAt();
        return drift::bundle::backupOf(request);
    }));
}

namespace {

// "timeline/tracks/01-video-main/masks.json#<clip id>" entries as text, one line per part.
QStringList describeParts(const QStringList &entries)
{
    static const QHash<QString, const char *> names = {
        {QStringLiteral("project"), QT_TRANSLATE_NOOP("ProjectFileController", "Project settings")},
        {QStringLiteral("bin"), QT_TRANSLATE_NOOP("ProjectFileController", "Bin folders")},
        {QStringLiteral("markers"), QT_TRANSLATE_NOOP("ProjectFileController", "Markers")},
        {QStringLiteral("guides"), QT_TRANSLATE_NOOP("ProjectFileController", "Guides")},
        {QStringLiteral("rhythm"), QT_TRANSLATE_NOOP("ProjectFileController", "Beat maps")},
        {QStringLiteral("session"), QT_TRANSLATE_NOOP("ProjectFileController", "Editor state")},
        {QStringLiteral("asset"), QT_TRANSLATE_NOOP("ProjectFileController", "Media entry")},
        {QStringLiteral("transcript"), QT_TRANSLATE_NOOP("ProjectFileController", "Transcript")},
        {QStringLiteral("sequence"), QT_TRANSLATE_NOOP("ProjectFileController", "Nested timeline")},
        {QStringLiteral("track"), QT_TRANSLATE_NOOP("ProjectFileController", "Clips")},
        {QStringLiteral("transform"), QT_TRANSLATE_NOOP("ProjectFileController", "Position and size")},
        {QStringLiteral("speed"), QT_TRANSLATE_NOOP("ProjectFileController", "Speed")},
        {QStringLiteral("audio"), QT_TRANSLATE_NOOP("ProjectFileController", "Audio settings")},
        {QStringLiteral("fades"), QT_TRANSLATE_NOOP("ProjectFileController", "Fades")},
        {QStringLiteral("text"), QT_TRANSLATE_NOOP("ProjectFileController", "Text")},
        {QStringLiteral("subtitles"), QT_TRANSLATE_NOOP("ProjectFileController", "Subtitles")},
        {QStringLiteral("shape"), QT_TRANSLATE_NOOP("ProjectFileController", "Shapes")},
        {QStringLiteral("effects"), QT_TRANSLATE_NOOP("ProjectFileController", "Effects")},
        {QStringLiteral("masks"), QT_TRANSLATE_NOOP("ProjectFileController", "Masks")},
        {QStringLiteral("media3d"), QT_TRANSLATE_NOOP("ProjectFileController", "3D models")},
        {QStringLiteral("scene3d"), QT_TRANSLATE_NOOP("ProjectFileController", "3D scene settings")},
        {QStringLiteral("sources"), QT_TRANSLATE_NOOP("ProjectFileController", "Graphic sources")},
        {QStringLiteral("tracking"), QT_TRANSLATE_NOOP("ProjectFileController", "Tracking")},
        {QStringLiteral("stabilize"), QT_TRANSLATE_NOOP("ProjectFileController", "Stabilization")},
        {QStringLiteral("cache"), QT_TRANSLATE_NOOP("ProjectFileController", "Cached previews")},
        {QStringLiteral("manifest"), QT_TRANSLATE_NOOP("ProjectFileController", "File index")},
    };
    QStringList order;
    QHash<QString, int> clips;
    for (const QString &entry : entries) {
        const QString path = entry.section(QLatin1Char('#'), 0, 0);
        if (!order.contains(path))
            order.append(path);
        if (entry.contains(QLatin1Char('#')))
            ++clips[path];
    }
    QStringList lines;
    for (const QString &path : std::as_const(order)) {
        QString type = drift::parts::partTypeForPath(path);
        if (path == QLatin1String("manifest.json"))
            type = QStringLiteral("manifest");
        const char *name = names.value(type);
        QString line = name ? QCoreApplication::translate("ProjectFileController", name) : path;
        const QString dir = drift::parts::trackDirOf(path);
        if (!dir.isEmpty()) {
            // "01-video-main": the number is the stacking order.
            line = ProjectFileController::tr("%1 on track %2").arg(line, dir.section(QLatin1Char('/'), -1).section(QLatin1Char('-'), 1));
        } else if (type == QLatin1String("asset") || type == QLatin1String("transcript")) {
            line = QStringLiteral("%1: %2").arg(line, QFileInfo(path).completeBaseName());
        }
        if (const int count = clips.value(path))
            line = ProjectFileController::tr("%1 (%n clip(s))", nullptr, count).arg(line);
        lines.append(line);
    }
    return lines;
}

} // namespace

void ProjectFileController::takeLoadOutcome(drift::parts::PreservedParts preserved, const drift::parts::LoadReport &report)
{
    m_preserved = std::move(preserved);
    const drift::ProjectLoadReport next{
        .lost = describeParts(report.lost),
        .repaired = describeParts(report.repaired),
        .newer = describeParts(report.newer),
    };
    if (next == m_loadReport)
        return;
    m_loadReport = next;
    emit loadReportChanged();
}

void ProjectFileController::dismissLoadReport()
{
    if (m_loadReport.isEmpty())
        return;
    m_loadReport = {};
    emit loadReportChanged();
}

void ProjectFileController::markSessionRestored(const QString &sessionId)
{
    if (sessionId.isEmpty())
        return;
    m_restoredSessionId = sessionId;
    m_restoredSessions.insert(sessionId);
    m_recoverySessions.removeIf([&](const drift::RecoveryInfo &info) { return info.sessionId == sessionId; });
    m_recoveryInfo = m_recoverySessions.isEmpty() ? drift::RecoveryInfo{} : m_recoverySessions.constFirst();
    m_recoveryAvailable = !m_recoverySessions.isEmpty();
    emit recoveryChanged();
}

void ProjectFileController::discardAutosave(const QString &sessionId)
{
    const QString id = sessionId.isEmpty() ? m_recoveryInfo.sessionId : sessionId;
    // Not restoring is the user's answer, so the session is gone for good.
    m_restoredSessions.remove(id);
    discardEarlierSession(id);
    // Work opened from the shell, or anything edited since launch, is not what was being thrown away.
    if (!m_currentProjectPath.isEmpty() || m_dirty) {
        m_app->setLastMessage(tr("Discarded unsaved work from the last session"));
        return;
    }
    newProject();
    m_app->setLastMessage(tr("Started new session"));
}

void ProjectFileController::setIsolatedSession(bool isolated)
{
    m_isolatedSession = isolated;
    // AppController's constructor already looked for the user's recovery file; an isolated
    // instance must not offer it.
    if (isolated && m_recoveryAvailable) {
        m_recoveryAvailable = false;
        m_recoveryInfo = {};
        m_recoverySessions.clear();
        emit recoveryChanged();
    }
}

bool ProjectFileController::restoreLastSessionIfEnabled()
{
    if (m_isolatedSession || !m_app->m_preferences->reopenLastProject())
        return false;

    // Unsaved (or crashed) session takes priority over the last clean .drift path.
    if (m_recoveryAvailable) {
        restoreAutosave();
        return true;
    }

    const QString path = QSettings().value(QStringLiteral("lastSessionPath")).toString();
    if (path.isEmpty() || !projectLocationExists(path))
        return false;

    // fileUrl, not fromLocalFile: lastSessionPath mirrors currentProjectPath, which on Android is
    // the encoded content:// URI projectLocation() stored — fromLocalFile turns that into
    // "file:///content:/…" and the load fails with "That project location isn't valid".
    loadProject(m_app->fileUrl(path));
    return true;
}

QUrl ProjectFileController::startupProjectUrlFromArguments(const QStringList &args)
{
    for (int i = 1; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg.isEmpty() || arg.startsWith(QLatin1Char('-')))
            continue;
        const QUrl url = QUrl::fromUserInput(arg, QDir::currentPath(), QUrl::AssumeLocalFile);
        if (url.isValid())
            return url;
    }
    return {};
}

void ProjectFileController::queueExternalProject(const QUrl &url)
{
    if (!url.isValid() || url.isEmpty())
        return;
    if (url == m_lastExternalProject)
        return;
    m_lastExternalProject = url;
    if (m_uiReady)
        emit m_app->externalProjectOpenRequested(url);
    else
        m_pendingStartupProject = url;
}

bool ProjectFileController::consumeStartupProject()
{
    m_uiReady = true;
    if (!m_pendingStartupProject.isValid() || m_pendingStartupProject.isEmpty())
        return false;
    const QUrl url = m_pendingStartupProject;
    m_pendingStartupProject.clear();
    loadProject(url);
    return true;
}

void ProjectFileController::discardUnsavedChanges()
{
    // Don't Save before quit: clear dirty so aboutToQuit does not write a
    // recovery file the user just chose to throw away. Timeline is left alone —
    // the window is closing (or the caller is about to replace the project).
    setDirty(false);
    clearOwnSession();
}

#include "moc_ProjectFileController.cpp"
