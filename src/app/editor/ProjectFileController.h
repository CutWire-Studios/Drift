#pragma once

#include "app/editor/ProjectPackages.h"
#include "app/editor/RecoveryStore.h"
#include "core/base/Expected.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/interchange/InterchangeReport.h"
#include "core/project/GuideSet.h"
#include "core/project/Project.h"
#include "core/project/folder/ProjectFolder.h"
#include "core/project/parts/PartDocument.h"
#include "engine/project/ProjectBundle.h"

#include <limits>
#include <QAtomicInt>
#include <QDateTime>
#include <QFuture>
#include <QHash>
#include <QList>
#include <QJsonObject>
#include <QObject>
#include <functional>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>

class QTimer;
class QLockFile;
class AppController;
class ProjectFolderController;

namespace drift {
class EarLibrary;

// Whole-value views QML reads and writes. String fields keep the form the MCP JSON has always used.
struct ProjectBackground
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(double blurStrength MEMBER blurStrength FINAL)
    Q_PROPERTY(int blurScalePercent MEMBER blurScalePercent FINAL)
public:
    QString kind;
    QString color;
    double blurStrength = 0.0;
    int blurScalePercent = 100;
    bool operator==(const ProjectBackground &) const = default;
};

struct ProjectMetadata
{
    Q_GADGET
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString author MEMBER author FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QDateTime createdAt MEMBER createdAt FINAL)
    Q_PROPERTY(QDateTime modifiedAt MEMBER modifiedAt FINAL)
public:
    QString title;
    QString author;
    QString description;
    QDateTime createdAt;
    QDateTime modifiedAt;
    bool operator==(const ProjectMetadata &) const = default;
};

// One row of the recents list. A missing file is kept listed with exists == false.
struct RecentProject
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool exists MEMBER exists FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
    Q_PROPERTY(QDateTime modified MEMBER modified FINAL)
    Q_PROPERTY(qint64 sizeBytes MEMBER sizeBytes FINAL)
public:
    QString path;
    QString name;
    bool exists = false;
    QString thumbnail;
    QDateTime modified;
    qint64 sizeBytes = 0;
    bool operator==(const RecentProject &) const = default;
};

// An addon the project needs that is not installed, for MissingAddonsDialog.
struct MissingAddon
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QStringList kinds MEMBER kinds FINAL)
public:
    QString id;
    QString name;
    QString version;
    QStringList kinds;
    bool operator==(const MissingAddon &) const = default;
};

// A font family the project uses that is not installed, with the names of the clips that use it.
struct MissingFontFamily
{
    Q_GADGET
    Q_PROPERTY(QString family MEMBER family FINAL)
    Q_PROPERTY(QStringList clips MEMBER clips FINAL)
public:
    QString family;
    QStringList clips;
    bool operator==(const MissingFontFamily &) const = default;
};

// A fonts addon the project was saved with that this machine lacks, with the families it would supply.
struct MissingFontAddon
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QList<drift::MissingFontFamily> families MEMBER families FINAL)
public:
    QString id;
    QString name;
    QString version;
    QList<MissingFontFamily> families;
    bool operator==(const MissingFontAddon &) const = default;
};

// The missing families as MissingFontsDialog shows them: `addons` supply some families, `missing`
// are families nothing is known to provide.
struct MissingFontGroups
{
    Q_GADGET
    Q_PROPERTY(QList<drift::MissingFontAddon> addons MEMBER addons FINAL)
    Q_PROPERTY(QList<drift::MissingFontFamily> missing MEMBER missing FINAL)
public:
    QList<MissingFontAddon> addons;
    QList<MissingFontFamily> missing;
    bool operator==(const MissingFontGroups &) const = default;
};

// Empty when no autosave is waiting.
struct RecoveryInfo
{
    Q_GADGET
    Q_PROPERTY(QString sessionId MEMBER sessionId FINAL)
    Q_PROPERTY(QString originalPath MEMBER originalPath FINAL)
    Q_PROPERTY(QString projectName MEMBER projectName FINAL)
    Q_PROPERTY(QString savedAt MEMBER savedAt FINAL)
public:
    QString sessionId;
    QString originalPath;
    QString projectName;
    QString savedAt;
    bool operator==(const RecoveryInfo &) const = default;
};

// One earlier save of the open project, from projectBackups(). `id` goes to restoreBackup().
struct BackupInfo
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QDateTime savedAt MEMBER savedAt FINAL)
    Q_PROPERTY(qlonglong size MEMBER size FINAL)
public:
    QString id;
    QDateTime savedAt;
    qlonglong size = 0;
    bool operator==(const BackupInfo &) const = default;
};

// What the last load could not take as it was, as text for the user. Empty for a sound file.
struct ProjectLoadReport
{
    Q_GADGET
    // Damaged in both copies: left out of the open project.
    Q_PROPERTY(QStringList lost MEMBER lost FINAL)
    // Damaged, and read from the second copy in the file.
    Q_PROPERTY(QStringList repaired MEMBER repaired FINAL)
    // Of a newer Drift: not shown, and kept by the next save.
    Q_PROPERTY(QStringList newer MEMBER newer FINAL)
    Q_PROPERTY(bool empty READ isEmpty FINAL)
public:
    QStringList lost;
    QStringList repaired;
    QStringList newer;
    bool isEmpty() const { return lost.isEmpty() && repaired.isEmpty() && newer.isEmpty(); }
    bool operator==(const ProjectLoadReport &) const = default;
};

} // namespace drift

// Project-file lifecycle and project setup: save, load, packaging, collect-media,
// autosave and the startup queue. Reached from QML as EditorState.projectFile.
// Document ↔ JSON conversion stays on AppController; this class calls it through m_app.
class ProjectFileController : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("app/editor/ProjectFolderController.h")
    friend class EditorStateTest;
    friend class ProjectFolderController;

    Q_PROPERTY(drift::ProjectBackground background READ background NOTIFY backgroundChanged FINAL)
    // How 3D sound is heard: "headphones" or "speakers", and the room it sits in ("none", "smallRoom",
    // "livingRoom", "studio", "hall", "cathedral", "outdoors"). `spatialClipCount` is how many clips
    // that can be heard use 3D sound, which is when the export bakes the listening mode in.
    Q_PROPERTY(QString spatialOutput READ spatialOutput NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(QString spatialRoom READ spatialRoom NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(int spatialClipCount READ spatialClipCount NOTIFY spatialAudioChanged FINAL)
    // The ears 3D sound is heard through: the library's sets as {id, name, builtin}, the project's choice,
    // whether that choice is not in the library (it sounds like the standard ears and the id is kept),
    // and the state of the import of a SOFA file, which runs on a worker. All change with spatialAudioChanged.
    Q_PROPERTY(QVariantList earsSets READ earsSets NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(QString spatialEars READ spatialEars NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(bool spatialEarsMissing READ spatialEarsMissing NOTIFY spatialAudioChanged FINAL)
    // The chosen ears are in the library and were imported (the only ones that can be renamed or removed).
    Q_PROPERTY(bool spatialEarsImported READ spatialEarsImported NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(bool earsImporting READ earsImporting NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(QString earsError READ earsError NOTIFY spatialAudioChanged FINAL)
    Q_PROPERTY(QString projectName READ projectName WRITE setProjectName NOTIFY projectNameChanged FINAL)
    Q_PROPERTY(drift::ProjectMetadata projectMetadata READ projectMetadata NOTIFY projectMetadataChanged FINAL)
    Q_PROPERTY(bool packaging READ packaging NOTIFY packagingChanged FINAL)
    Q_PROPERTY(double packageProgress READ packageProgress NOTIFY packageProgressChanged FINAL)
    Q_PROPERTY(bool collectingMedia READ collectingMedia NOTIFY collectingMediaChanged FINAL)
    Q_PROPERTY(double collectMediaProgress READ collectMediaProgress NOTIFY collectMediaProgressChanged FINAL)
    // True from the moment loadProject()/restoreAutosave() is called — by the header,
    // the start screen, an external open, or a startup restore — until projectLoadFinished
    // fires. Tracked here rather than by each QML call site so a load kicked off from C++
    // (consumeStartupProject, restoreLastSessionIfEnabled) is just as visible as one QML
    // started itself; nothing else may replace the document while this is true.
    Q_PROPERTY(bool projectLoadPending READ projectLoadPending NOTIFY projectLoadPendingChanged FINAL)
    // Fraction of embedded media unpacked; 0 while the load has no measurable work.
    Q_PROPERTY(double projectLoadProgress READ projectLoadProgress NOTIFY projectLoadProgressChanged FINAL)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY dirtyChanged FINAL)
    Q_PROPERTY(QString currentProjectPath READ currentProjectPath NOTIFY currentProjectPathChanged FINAL)
    Q_PROPERTY(bool recoveryAvailable READ recoveryAvailable NOTIFY recoveryChanged FINAL)
    // The newest earlier session that can still be read.
    Q_PROPERTY(drift::RecoveryInfo recoveryInfo READ recoveryInfo NOTIFY recoveryChanged FINAL)
    // Every earlier session that can be read, newest first. Sessions of running instances are not here.
    Q_PROPERTY(QList<drift::RecoveryInfo> recoverySessions READ recoverySessions NOTIFY recoveryChanged FINAL)
    Q_PROPERTY(drift::ProjectLoadReport loadReport READ loadReport NOTIFY loadReportChanged FINAL)
    Q_PROPERTY(QList<drift::RecentProject> recentProjects READ recentProjects NOTIFY recentProjectsChanged FINAL)
    // An instance an agent launched next to the user's editor (--isolated-session). It must
    // not restore or prompt for the user's last session, and must leave the per-user state
    // that session relies on alone: the crash-recovery file, lastSessionPath, recents. Set
    // before the QML engine loads and never changed after.
    Q_PROPERTY(bool isolatedSession READ isolatedSession CONSTANT FINAL)
    Q_PROPERTY(int projectWidth READ projectWidth NOTIFY projectSetupChanged FINAL)
    Q_PROPERTY(int projectHeight READ projectHeight NOTIFY projectSetupChanged FINAL)
    Q_PROPERTY(int projectFps READ projectFps NOTIFY projectSetupChanged FINAL)
    // Packages of the open project whose 3D scene code has not been allowed to run on this device.
    Q_PROPERTY(int untrustedSceneCount READ untrustedSceneCount NOTIFY sceneCodeChanged FINAL)
    // The notice about them: from opening the project until it is answered.
    Q_PROPERTY(bool sceneCodeNoticeVisible READ sceneCodeNoticeVisible NOTIFY sceneCodeChanged FINAL)
    // A project kept as a folder of JSON files. EditorState.projectFile.folder.
    Q_PROPERTY(ProjectFolderController *folder READ folder CONSTANT FINAL)

public:
    explicit ProjectFileController(AppController *app, QObject *parent = nullptr);
    ~ProjectFileController() override;

    drift::ProjectBackground background() const;
    Q_INVOKABLE void setBackground(const drift::ProjectBackground &background);

    QString spatialOutput() const;
    QString spatialRoom() const;
    int spatialClipCount() const;
    // An undoable change. A name that is not one of the above is ignored.
    Q_INVOKABLE void setSpatialOutput(const QString &output);
    Q_INVOKABLE void setSpatialRoom(const QString &room);

    // Tests give the controller a library in a temporary folder; the app uses EarLibrary::instance().
    void setEarLibrary(drift::EarLibrary &library) { m_earLibrary = &library; }
    QVariantList earsSets() const;
    QString spatialEars() const;
    bool spatialEarsMissing() const;
    bool spatialEarsImported() const;
    bool earsImporting() const { return m_earsImporting; }
    QString earsError() const { return m_earsError; }
    // Choosing is undoable and also the ears the next new project starts with. An id the library does not
    // have is refused (the project may still hold one: it is kept on save and sounds like the standard ears).
    Q_INVOKABLE bool setSpatialEars(const QString &id);
    // Converts a SOFA file on a worker, adds it to the library and chooses it. Finishes with earsImportFinished.
    Q_INVOKABLE void importEars(const QUrl &url, const QString &name = {});
    // Imported ears only. Removing the ones in use keeps the project's id, so they show as missing.
    Q_INVOKABLE bool renameEars(const QString &id, const QString &name);
    Q_INVOKABLE bool removeEars(const QString &id);

    QString projectName() const;
    Q_INVOKABLE void setProjectName(const QString &name);
    drift::ProjectMetadata projectMetadata() const;
    Q_INVOKABLE void setProjectMetadata(const QString &title, const QString &author,
                                        const QString &description);

    int projectWidth() const;
    int projectHeight() const;
    int projectFps() const;
    Q_INVOKABLE void setProjectResolution(int width, int height);
    Q_INVOKABLE void setProjectFps(int fps);
    Q_INVOKABLE void setProjectSetup(int width, int height, int fps);

    bool packaging() const { return m_packaging; }
    double packageProgress() const { return m_packageProgress; }
    bool collectingMedia() const { return m_collectingMedia; }
    double collectMediaProgress() const { return m_collectMediaProgress; }
    bool projectLoadPending() const { return m_projectLoadPending; }
    // What the last project open reported about fonts: families imported from the bundle, and
    // families still unavailable ({family, clips, addonId, addonName}).
    QStringList lastImportedFonts() const { return m_lastImportedFonts; }
    QVariantList lastMissingFonts() const { return m_lastMissingFonts; }
    // The missing families as the dialog shows them, recomputed against what is installed now:
    // `addons` are fonts addons the project was saved with that this machine lacks, each with the
    // families it would supply; `missing` are families nothing is known to provide.
    Q_INVOKABLE drift::MissingFontGroups missingFontGroups() const;
    double projectLoadProgress() const { return m_projectLoadProgress; }
    bool hasUnsavedChanges() const { return m_dirty; }
    // The project as it was when it last became clean (saved, loaded or new): what
    // inspect({dirty_detail}) compares the current state against.
    const drift::Project &savedProject() const { return *m_savedProject; }
    QString currentProjectPath() const { return m_currentProjectPath; }
    bool recoveryAvailable() const { return m_recoveryAvailable; }
    drift::RecoveryInfo recoveryInfo() const { return m_recoveryInfo; }
    QList<drift::RecoveryInfo> recoverySessions() const { return m_recoverySessions; }
    // This process's own session in <AppData>/recovery.
    QString recoverySessionId() const { return m_sessionId; }
    // The earlier saves of the open project, newest first.
    Q_INVOKABLE QList<drift::BackupInfo> projectBackups() const;
    // A project folder's backup, written when it is saved with Ctrl+S.
    void backupFolderDocument(const std::shared_ptr<const drift::Project> &project);
    // Opens one as unsaved work with no path, so Save asks where to.
    Q_INVOKABLE void restoreBackup(const QString &id);
    drift::ProjectLoadReport loadReport() const { return m_loadReport; }
    Q_INVOKABLE void dismissLoadReport();
    // Parts of the open project's file that a newer Drift wrote. Every write of the project takes them along.
    const drift::parts::PreservedParts &preservedParts() const { return m_preserved; }
    void setPreservedParts(drift::parts::PreservedParts preserved) { m_preserved = std::move(preserved); }
    // Called by AppController as a load replaces the document.
    void takeLoadOutcome(drift::parts::PreservedParts preserved, const drift::parts::LoadReport &report);
    QList<drift::RecentProject> recentProjects() const;

    ProjectFolderController *folder() const { return m_folder; }
    // Opens a <name>.driftproj folder as the project of record (loadProject routes directories here).
    void loadProjectFolder(const QString &path);
    struct FolderCapture
    {
        std::shared_ptr<const drift::Project> project;
        QJsonObject guides;
        drift::parts::PreservedParts preserved;
        quint64 revision = 0;
    };
    // Called by the folder controller; they reach AppController, which only this class may touch.
    FolderCapture captureFolder() const;
    quint64 documentRevision() const { return m_dirtyRevision; }
    QJsonObject currentDocument() const;
    // The folder changed on disk: the open project becomes `project` as one undo step.
    void applyFolderProject(drift::Project project, bool guidesPresent, bool guidesEnabled, QStringList guidesActive,
                            QList<drift::GuideSet> guideSets, const QString &label);
    // Clears generatedBy on one clip (and its track), or on everything `script` made (every script when
    // empty). One undo step; not subject to the lock that generated clips are under.
    void detachGenerated(const QString &clipId, const QString &script);
    void markFolderClean(const std::shared_ptr<const drift::Project> &project);
    // The open project is now the folder at `path`, which holds `files`.
    void adoptFolder(const QString &path, const drift::projdir::FileMap &files,
                     const std::shared_ptr<const drift::Project> &project);
    void exportBundleCopy(const QUrl &url);
    void notify(const QString &message, const QString &kind);

    // Writes a .drift bundle keeping each asset's current storage mode, so a referencing project
    // stays instant to save and a packaged one stays self-contained.
    Q_INVOKABLE void saveProject(const QUrl &url);
    // Save As: the same write, but the copy gets its own project id and takes its title from the
    // chosen file name, and the open document only adopts that identity once the write lands. The
    // file it was opened from is never touched, so the original stays as it was on disk and the
    // session carries on in the duplicate — which is the point of the command.
    Q_INVOKABLE void saveProjectAs(const QUrl &url);
    // Same container, every source asset embedded. Runs off the GUI thread — it copies the media.
    Q_INVOKABLE void packageProject(const QUrl &url);
    Q_INVOKABLE void cancelPackage();
    bool saveInFlight() const { return m_saveInFlight; }
    // Blocks until every Save / Save As started so far has landed and its completion has run.
    // For callers that need the file on disk (MCP, tests); the UI never waits.
    void waitForSave();
    // The outcome of the last Save / Save As to land.
    bool lastSaveOk() const { return m_lastSaveOk; }
    QString lastSaveError() const { return m_lastSaveError; }
    bool lastSaveDroppedHistory() const { return m_lastSaveDroppedHistory; }
    // Opens an already-parsed interchange import (see InterchangeController) as a new untitled, dirty
    // project through the same worker -> finishLoad path as loadProject. False if a load is pending.
    bool loadInterchangeProject(const drift::Project &project, const drift::interchange::InterchangeReport &report);
    // Copies (or moves) every file the project uses — bin media, the images Lottie/SVG documents
    // load, textures and the derived mattes, face tracks, depth maps and stabilized renders — into
    // Video/Audio/Images/Derived/Other under the chosen folder, then relinks the project to them.
    // Runs off the GUI thread. A move leaves the undo history pointing at files that are gone, so
    // it clears it; a copy is one undoable edit.
    Q_INVOKABLE void collectMediaToFolder(const QUrl &folder, bool move);
    Q_INVOKABLE void cancelCollectMedia();
    Q_INVOKABLE void loadProject(const QUrl &url);
    // silent skips the "New project" status message — used by Close Project, which
    // reuses this reset but reports its own "Project closed" message instead; setting
    // lastMessage twice would queue two toasts, since each change is its own toast.
    Q_INVOKABLE void newProject(bool silent = false);
    Q_INVOKABLE void openRecentProject(const QString &path);
    Q_INVOKABLE void clearRecentProjects();
    // Removes one path from the recents list without deleting the file on disk.
    Q_INVOKABLE void removeRecentProject(const QString &path);
    // An empty id is the newest session. Restoring leaves the session's files until the restored
    // document is saved or snapshotted into this process's own session.
    Q_INVOKABLE void restoreAutosave(const QString &sessionId = {});
    // Throws the session away. Starts a new project only when none is open: work the user opened
    // after launch is not theirs to lose here.
    Q_INVOKABLE void discardAutosave(const QString &sessionId = {});
    // Clears dirty + recovery without mutating the timeline. Used when the user
    // chooses Don't Save before quitting so the next launch does not offer restore.
    Q_INVOKABLE void discardUnsavedChanges();
    // When reopenLastProject is on: restore recovery silently, else load lastSessionPath.
    // Returns true if a restore/load was started (caller should skip RecoveryDialog).
    Q_INVOKABLE bool restoreLastSessionIfEnabled();
    // The autosave timer and aboutToQuit cover desktop, but Android never emits aboutToQuit when
    // the OS reclaims a backgrounded process — and backgrounding is how a phone app normally ends.
    // The shell calls this on the way out so the floor is the last edit, not the last 15s tick.
    Q_INVOKABLE void flushRecoverySnapshot();
    // 0 stops the periodic snapshot; anything else restarts it at that many seconds.
    void setAutosaveIntervalSeconds(int seconds);
    // First non-flag positional argument as a local file URL (paths, file://, portal URIs).
    static QUrl startupProjectUrlFromArguments(const QStringList &args);
    // argv / QFileOpenEvent. Queued until consumeStartupProject(); after that, emits
    // AppController::externalProjectOpenRequested so QML can confirm unsaved work.
    void queueExternalProject(const QUrl &url);
    // Load a queued startup document. True if a load started (skip recovery / last session).
    Q_INVOKABLE bool consumeStartupProject();
    // A startup document is queued and its load has not begun yet.
    bool startupProjectQueued() const { return m_pendingStartupProject.isValid(); }

    bool isolatedSession() const { return m_isolatedSession; }
    void setIsolatedSession(bool isolated);

    // C++ access for AppController. Not invokable.
    void setDirty(bool dirty);
    void setCurrentProjectPath(const QString &path);
    QHash<QString, QString> &pendingPathRemap() { return m_pendingPathRemap; }
    const QHash<QString, QString> &pendingPathRemap() const { return m_pendingPathRemap; }
    QSet<QString> &embeddedSources() { return m_embeddedSources; }
    const QSet<QString> &embeddedSources() const { return m_embeddedSources; }
    // The procedural packages the project carries: where they are, and that one was written or removed.
    QString packagesRoot() const { return m_packages.root(); }
    void packagesEdited();
    // For the scene graph, whose edits reach the files and the picture by themselves.
    void markPackagesUnsaved();
    // Package edits since the last save. They are not in the document, so no comparison shows them.
    bool packagesUnsaved() const { return m_packagesUnsaved; }
    // Copies library packages the project's clips use into the project.
    void adoptUsedPackages(const drift::Project &project);
    // Points the catalog at the packages of a project about to become the open one, as the load
    // that parsed it asked, and migrates library packages into it. Before anything draws it.
    void openPackages(const drift::Project &project);
    int untrustedSceneCount() const { return int(m_untrustedScenes.size()); }
    bool sceneCodeNoticeVisible() const { return m_sceneCodeNotice; }
    // Runs the project's 3D scene code from now on, on this device, whichever project it is in.
    Q_INVOKABLE void acceptSceneCode();
    Q_INVOKABLE void dismissSceneCodeNotice();
    // For an action that was refused over scene code. Reads the packages from disk again.
    void showSceneCodeNotice();
    // Reads from the catalog what is waiting. The notice comes back for content it has not named yet,
    // and for all of it when the project was just opened.
    void refreshSceneCode(bool opened = false);
    void remapProjectPaths(const QHash<QString, QString> &remap);
    static void remapPaths(drift::Project &project, const QHash<QString, QString> &remap);
    // The same walk over every path that names a file (assets, clips, masks, transcripts, face
    // tracks, effect files, ...): `map` returns a path's new form, or nothing to leave it.
    using PathMap = std::function<std::optional<QString>(const QString &)>;
    static void remapPaths(drift::Project &project, const PathMap &map);
    void rehydrateMissingSources();
    void reportMissingCatalogEntries();
    void sweepExtractionDirs();
    void sweepBrushMattes();
    void detectRecoveryFile();

signals:
    // Every edit to the document, however small; the folder sync debounces it.
    void documentEdited();
    // Another project's procedural packages are the ones in the catalog now.
    void packagesOpened();
    // Files of its packages were written, or read again, or are in another folder now.
    void packagesChanged();
    void sceneCodeChanged();
    void projectNameChanged();
    void projectMetadataChanged();
    // The canvas size or the frame rate, by any route: an edit, undo, a load or a new project.
    void projectSetupChanged();
    void packagingChanged();
    void packageProgressChanged();
    void packageFinished(bool ok, const QString &message);
    void collectingMediaChanged();
    void collectMediaProgressChanged();
    // Save completion when saveProject took the Android streaming path (see saveProject). Never
    // emitted on desktop or for a plain, synchronous save — setLastMessage already covers those.
    void projectSaved(bool ok);
    // A Save / Save As that did not reach the disk; the open project is still unsaved.
    void saveFailed(const QString &error);
    // Addons the freshly opened project needs but that are not installed. Each entry is
    // id / name / version / kinds, for MissingAddonsDialog.
    void missingAddons(const QList<drift::MissingAddon> &addons);
    // family / clips (names of the clips that use it), for MissingFontsDialog. Not blocking: the
    // project renders with a fallback face meanwhile.
    void missingFonts(const QVariantList &fonts);
    // Terminal result of loadProject()/restoreAutosave(): exactly one per call that
    // reaches a load generation still current when it finishes. A bundle with embedded
    // media raises the "Unpacking project media…" lastMessage first and this only once
    // extraction and apply are done — QML waiting to know whether an open landed (e.g.
    // to dismiss a "pick a project" screen) needs this rather than lastMessageChanged,
    // which fires for that progress message too.
    void projectLoadFinished(bool ok, const QString &message);
    void projectLoadPendingChanged();
    void projectLoadProgressChanged();
    void backgroundChanged();
    void spatialAudioChanged();
    // The import started by importEars() ended: the new set's id, or an empty one and the error.
    void earsImportFinished(const QString &id, const QString &error);
    void dirtyChanged();
    void currentProjectPathChanged();
    void recoveryChanged();
    void loadReportChanged();
    void recentProjectsChanged();
    // File actions from the shortcut layer — QML owns dialogs and unsaved prompts.
    void newProjectRequested();
    void openRequested();
    void saveRequested();
    void saveAsRequested();
    // MCP close_project / new_project / load_project: show or leave the start screen. GUI only; the
    // headless app has no start screen and ignores it.
    void startScreenRequested(bool visible);

private:
    // Bracket every loadProject()/restoreAutosave() call, sync or async, success or
    // failure, so projectLoadPending is accurate regardless of what triggered the load.
    // beginProjectLoad() returns false (and acquires nothing) when a load already owns
    // the flag — the caller must bail out without touching m_projectLoadPending itself,
    // so a second, unrelated request can never clear the first one's pending state.
    bool beginProjectLoad();
    void finishProjectLoad(bool ok, const QString &message);
    // What the load worker hands back to the GUI thread. Defined in the .cpp: it holds an
    // AppController::ParsedProject, and this header only forward-declares AppController.
    struct LoadResult;
    // Applies a finished load unless a newer one has started since, then releases the
    // pending flag either way the load went.
    void finishLoad(int generation, const QUrl &url, const std::shared_ptr<LoadResult> &result);
    // Everything a save reads from the open document, taken on the GUI thread and immutable after:
    // a detached copy of the project, the view state, and the undo states (shared, never the live
    // commands). The worker turns it into the document, so serializing, compressing and writing
    // all happen off the GUI thread.
    struct SaveCapture
    {
        // Metadata, addons and media of the current project; `parts` is filled by the worker.
        drift::bundle::WriteRequest request;
        std::shared_ptr<const drift::Project> project;
        QJsonObject session;
        drift::parts::PreservedParts preserved;
        drift::HistoryCapture history;
        bool embedSource = false;
        quint64 dirtyRevision = 0;
        QString projectId;
        QSet<QString> embeddedSources;
        QStringList fontsNotEmbedded;
    };
    // Shared by saveProject and packageProject. `embedSource` forces every source asset into the
    // bundle; otherwise each keeps whatever mode it had, tracked in m_embeddedSources. GUI thread
    // only.
    SaveCapture captureSave(bool embedSource) const;
    // Worker side of captureSave: the request with its parts and history media filled in.
    static drift::bundle::WriteRequest completeRequest(const SaveCapture &capture);
    // completeRequest + bundle::write on a worker, with any exception turned into an error. `written` gets
    // the request that was written.
    [[nodiscard]] static Expected<> writeBundle(const QString &path, const SaveCapture &capture,
                                                const drift::bundle::ProgressFn &progress,
                                                drift::bundle::WriteRequest *written,
                                                bool *atomicUnavailable = nullptr);
    // Who the document becomes when a Save As write succeeds. A fresh id keeps the copy from
    // sharing the original's extraction and derived-media directory, both of which are keyed on it.
    struct ProjectIdentity {
        QString id;
        QString name;
    };
    // Body of saveProject / saveProjectAs. `adopt` is empty for a plain Save; when set, the copy is
    // written under that identity and the open project only takes it on once the bytes are down.
    void writeProjectBundle(const QUrl &url, const std::optional<ProjectIdentity> &adopt);
    void runBundleSave(const QUrl &url, const std::optional<ProjectIdentity> &adopt);
    void startNextQueuedSave();
    void adoptProjectIdentity(const std::optional<ProjectIdentity> &adopt);
    void rememberEmbeddedSources(const QList<drift::bundle::MediaEntry> &media);
    void reportMissingAddons(const QList<drift::bundle::AddonRef> &addons);
    void reportMissingFonts(const QList<drift::bundle::AddonRef> &bundleAddons);
    void warnFontsNotEmbedded(const QStringList &families);
    void addRecentProject(const QString &path);
    void queueSaveThumbnail(const QString &location);
    // Off the GUI thread unless `synchronous` (quitting), which waits out any write in flight.
    void writeRecoveryFile(bool synchronous = false);
    // Removes what this process's own session holds. Never touches an earlier session, except that
    // `documentSaved` (the open document is now in its file) also removes the one it was restored from.
    void clearOwnSession(bool documentSaved = false);
    // An explicit discard, or the restored document having been saved.
    void discardEarlierSession(const QString &sessionId);
    // Rebuilds the list of earlier sessions offered; what was restored in this process is left out.
    void refreshRecoverySessions();
    // Takes the session out of the offered list; its files stay until the document is saved.
    void markSessionRestored(const QString &sessionId);
    using SnapshotReader =
        std::function<std::optional<QByteArray>(const std::function<bool(const QByteArray &)> &)>;
    // Opens a snapshot payload as unsaved work. `sessionId` ties it to the earlier session it came from.
    void loadSnapshot(const QString &originalPath, const QString &sessionId, const QString &note,
                      SnapshotReader reader);

    // The edits of an open 3D scene graph that are not in its package yet.
    void flushSceneGraph();
    // After a save landed somewhere: moves on to the packages' new home.
    void relocatePackages();

    AppController *m_app = nullptr;

    ProjectPackages m_packages;
    bool m_packagesUnsaved = false;
    // Handed to openPackages by a load, and cleared there. `seed` as in ProjectPackages::open.
    struct PendingPackages
    {
        QString folder; // a project folder
        std::optional<QString> seed;
        bool takeSeed = false;
    };
    PendingPackages m_pendingPackages;
    QString m_recoveryPackagesDir;
    void redrawScenes();
    QStringList m_untrustedScenes; // content hashes
    bool m_sceneCodeNotice = false;

    // Source paths that were embedded when this project was last read or written, so a plain Save
    // keeps a packaged project packaged instead of quietly making it depend on the cache dir.
    QSet<QString> m_embeddedSources;
    // Handed to applyProjectJson by loadProject, applied alongside the other load-time path
    // migrations and cleared there.
    QHash<QString, QString> m_pendingPathRemap;
    bool m_packaging = false;
    double m_packageProgress = 0.0;
    QAtomicInt m_packageCancel = 0;
    bool m_collectingMedia = false;
    double m_collectMediaProgress = 0.0;
    QAtomicInt m_collectMediaCancel = 0;
    QStringList m_lastImportedFonts;
    QVariantList m_lastMissingFonts;
    QList<drift::bundle::AddonRef> m_bundleAddons;
    int m_loadGeneration = 0; // bumped per loadProject; stale extracts are dropped
    bool m_projectLoadPending = false;
    double m_projectLoadProgress = 0.0;

    // Save state / autosave / crash recovery.
    QString m_currentProjectPath;
    bool m_dirty = false;
    // What projectSetupChanged last announced.
    QSize m_announcedSize;
    int m_announcedFps = 0;
    drift::SpatialAudioSettings m_announcedSpatial;
    int m_announcedSpatialClips = 0;
    drift::EarLibrary *m_earLibrary = nullptr;
    // The library's sets, the project's choice and the import state changed.
    void earsChanged() { emit spatialAudioChanged(); }
    bool m_earsImporting = false;
    QString m_earsError;
    // Shared with the save that wrote it, so landing a save costs no copy.
    std::shared_ptr<const drift::Project> m_savedProject;
    // A save or package landed: the file now holds `written`; the project is clean only if
    // nothing changed since it was captured.
    void landWrite(const SaveCapture &capture);
    // Clean, with `baseline` as what the file holds.
    void markClean(std::shared_ptr<const drift::Project> baseline);
    // Bumped by every setDirty(true). A save records it when it captures the document and only
    // clears the dirty flag if it is unchanged when the write lands: an edit made during the
    // write is not in the file.
    quint64 m_dirtyRevision = 0;
    // The dirty revision the recovery file on disk holds; none yet = the max value. The periodic
    // snapshot is skipped while it matches: with a long undo history, rewriting an unchanged
    // project and every history state each interval kept a core busy while Drift sat idle.
    quint64 m_recoveryRevision = std::numeric_limits<quint64>::max();
    bool recoveryUpToDate() const { return m_recoveryRevision == m_dirtyRevision; }
    // From dispatching a background snapshot until its continuation has run on this thread.
    bool m_recoveryPromotePending = false;
    // The Save / Save As write running on a worker. Further saves wait here, in order, and each
    // captures the document when it starts.
    struct QueuedSave
    {
        QUrl url;
        std::optional<ProjectIdentity> adopt;
    };
    QFuture<void> m_saveWrite;
    bool m_saveInFlight = false;
    bool m_lastSaveOk = true;
    QString m_lastSaveError;
    bool m_lastSaveDroppedHistory = false;
    QList<QueuedSave> m_queuedSaves;
    QTimer *m_autosaveTimer = nullptr;
    // The recovery write running on a worker, and a counter that clearOwnSession() bumps so a
    // write that finishes after the session was meant to be gone does not bring it back.
    QFuture<bool> m_recoveryWrite;
    quint64 m_recoveryGeneration = 0;
    // This process's session under <AppData>/recovery, and the lock that says it is alive.
    QString m_sessionId;
    std::unique_ptr<QLockFile> m_sessionLock;
    // The earlier session the open document was restored from. Its files go once this document is
    // saved or has a snapshot of its own.
    QString m_restoredSessionId;
    // Every earlier session restored by this process: left out of the offered list, since they stay on
    // disk until the document is saved.
    QSet<QString> m_restoredSessions;
    QHash<QString, QString> m_sessionPackagesDirs;
    drift::parts::PreservedParts m_preserved;
    drift::ProjectLoadReport m_loadReport;
    bool m_recoveryAvailable = false;
    drift::RecoveryInfo m_recoveryInfo;
    QList<drift::RecoveryInfo> m_recoverySessions;
    // Set for the next bundle load: open it as unsaved work with no path.
    bool m_loadAsRecovered = false;
    QString m_loadRecoveredId;
    QUrl m_pendingStartupProject;
    QUrl m_lastExternalProject;
    bool m_uiReady = false;
    bool m_isolatedSession = false;
    ProjectFolderController *m_folder = nullptr;

    static constexpr int kAutosaveIntervalMs = 15000;
    static constexpr int kMaxRecentProjects = 10;
};
