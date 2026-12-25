#pragma once

#include "app/bin/AssetView.h"
#include "app/bin/ImageSequenceView.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "core/project/media/MediaAsset.h"
#include "engine/repair/QuickHealth.h"

#include <QAbstractListModel>
#include <QFuture>
#include <QJsonArray>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>

namespace drift {
class Project;
}

class JobRegistry;

// Media bin model backed by the project's asset table.
class AssetLibrary : public QAbstractListModel
{
    Q_OBJECT
    // Read-only row count, so QML can tell an empty bin from a populated one
    // (drives the empty state) and can detect imports that produced no asset.
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    // True while importUrlsAsync's copy stage is running. The Android home screen disables its
    // CTAs and raises a progress overlay on it; on desktop it is never true for long enough to
    // see, because nothing has to be copied.
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged FINAL)
    // Flatpak (and Snap) hide host paths that the file picker would have granted through the
    // portal. A dropped file:// URL then fails to open — not because the format is unsupported.
    Q_PROPERTY(bool sandboxed READ sandboxed CONSTANT FINAL)
    // Preview proxy jobs (ReverseProxyCache preview entries), built one at a time off-thread.
    Q_PROPERTY(bool proxyBusy READ proxyBusy NOTIFY proxyJobsChanged FINAL)
    Q_PROPERTY(double proxyProgress READ proxyProgress NOTIFY proxyJobsChanged FINAL)
    Q_PROPERTY(QString proxyCurrentName READ proxyCurrentName NOTIFY proxyJobsChanged FINAL)
    Q_PROPERTY(int proxyQueuedCount READ proxyQueuedCount NOTIFY proxyJobsChanged FINAL)
    // Bumped whenever anything the bin and timeline badges show changes for any asset: proxy
    // state, the variable-frame-rate check, the edit-friendly mark, the missing-file check. The badge
    // queries are function calls QML can't track, so bindings name this alongside them to re-read.
    Q_PROPERTY(int badgeRevision READ badgeRevision NOTIFY badgeRevisionChanged FINAL)

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        NameRole,
        KindRole,
        DurationRole,
        DurationSecondsRole,
        PathRole,
        ThumbnailPathRole,
        FilmstripPathRole,
        FolderIdRole,
        RatingRole,
        RangeCountRole,
        FavoriteRangeCountRole,
        MaskRoleRole,
        // mediaHealth's answer as it stands; reading the role never starts the check.
        MediaHealthRole,
    };
    Q_ENUM(Role)

    explicit AssetLibrary(QObject *parent = nullptr);
    ~AssetLibrary() override;

    // Pass newDocument when the Project object was replaced in place (its pointer and asset ids
    // can be unchanged). Plain model resets keep an in-flight probe for a surviving asset alive.
    void setProject(drift::Project *project, bool newDocument = false);
    // Where the media health check runs (its Analysis lane). Without one there is no check and
    // every asset's health reads as unknown.
    void setJobRegistry(JobRegistry *jobs) { m_jobRegistry = jobs; }
    drift::Project *project() const { return m_project; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return rowCount(); }

    Q_INVOKABLE void importUrls(const QList<QUrl> &urls);
    // Same import, with the SAF copy moved off the GUI thread. On Android a picked document has to
    // be streamed out of the content provider before FFmpeg can open it, and doing that inline
    // froze the app for minutes on a handful of 4K clips. Returns false when an import is already
    // running; progress arrives as importProgress and the rows exist by the time importFinished
    // is emitted.
    //
    // sequencePaths are image-sequence asset paths (see imageSequenceImportPath): they need no
    // copy stage, so they join the imported paths as they are and count as materialized. urls may
    // be empty when sequencePaths is not.
    Q_INVOKABLE bool importUrlsAsync(const QList<QUrl> &urls, const QStringList &sequencePaths = {});
    // Numbered still-image runs among the local-file URLs, one per sequence. consumedUrls are
    // QUrls equal to the inputs, so a caller can filter them out. Stats files only, so it is cheap
    // enough for the GUI thread.
    Q_INVOKABLE QList<drift::ImageSequenceView> detectImageSequences(const QList<QUrl> &urls) const;
    // The asset path for a detected sequence played at `fps`.
    Q_INVOKABLE QString imageSequenceImportPath(const QString &pattern, int start, double fps) const;
    bool importing() const { return m_importing; }
    bool sandboxed() const;
    // The one place that decides what counts as media, so the file picker, the folder-import
    // walk and the kind guess can never disagree about a format. Extension-only: the real kind
    // comes from the probe once the file is open.
    static bool isVideoPath(const QString &path);
    static bool isAudioPath(const QString &path);
    static bool isImagePath(const QString &path);
    static bool isVectorPath(const QString &path);
    static bool isPdfPath(const QString &path);
    static bool isModelPath(const QString &path);
    static bool isMediaPath(const QString &path);
    // The file name a picked document's copy in app storage should carry. Only used on Android,
    // where that name is the provider's DISPLAY_NAME — an arbitrary string, not a name any
    // filesystem has agreed to store. See the definition for what it takes out and why.
    static QString sanitizedImportFileName(const QString &displayName);
    // The kind a file looks like from its extension alone, spelled the way a bin row spells it
    // ("video", "audio", "image", "vector", "model3d"), and empty for anything that is not media
    // at all. Q_INVOKABLE because the timeline's file drop has to promise a landing spot while
    // the drag is still in flight, when nothing has been opened, let alone probed. Provisional in
    // the same sense as everywhere else here: a .mkv holding only an audio stream reads as video
    // until the probe says otherwise, which costs the drag preview a track type, never the clip.
    Q_INVOKABLE QString provisionalKindForUrl(const QUrl &url) const;
    // The same set spelled as a QFileDialog name filter, e.g. "Media files (*.mp4 *.mov ...)".
    Q_INVOKABLE QString mediaNameFilter() const;
    // Imports one picked file and returns its asset id (an existing row's when the bin already holds
    // it), empty when it could not be read. The row may still be probing; see isImportPending.
    Q_INVOKABLE QString importOne(const QUrl &url);
    // Import local paths and return the asset ids involved (new or already-present).
    QStringList importLocalPaths(const QStringList &paths);
    // Q_INVOKABLE because QML has to know when a freshly imported row is still a placeholder:
    // importFinished fires before the off-thread probe fills width/height/fps/duration, so
    // anything sizing a canvas or a clip from a new asset must wait on this.
    Q_INVOKABLE bool isImportPending(const QString &assetId) const;
    // The token of the probe running for an asset (0 when none), and of the probe whose result is
    // being delivered right now (0 outside that delivery): lets a caller tell its own probe's
    // outcome from another probe of the same asset.
    quint64 probeTokenFor(const QString &assetId) const { return m_probeToken.value(assetId); }
    quint64 completingProbeToken() const { return m_completingProbeToken; }
    // Registers media the app rendered itself (freeze frames and the like). The asset is already
    // complete, so this skips the probe and thumbnail jobs the import path runs. Returns its id.
    QString addGeneratedAsset(drift::MediaAsset asset);
    Q_INVOKABLE drift::AssetView assetAt(int index) const;
    Q_INVOKABLE QString assetIdAt(int index) const;
    Q_INVOKABLE int indexOfId(const QString &id) const;
    Q_INVOKABLE QString thumbnailAt(int index) const;
    Q_INVOKABLE QString filmstripAt(int index) const;
    Q_INVOKABLE void ensureMedia(int index);
    Q_INVOKABLE void ensureAllMedia();
    Q_INVOKABLE void sortByName();
    Q_INVOKABLE void sortByKind();
    // Display name in the media bin. Does not rename the file on disk.
    Q_INVOKABLE bool setAssetName(int index, const QString &name);
    // Bin-preview rotation correction, snapped to the nearest 90°; -1 resets to the file's own
    // probed rotation. Forces the cached thumbnail/filmstrip to regenerate against it. Not
    // invokable from QML on purpose: like setAssetName, the caller owns the undo snapshot
    // (AppController::setAssetRotation).
    bool setAssetRotation(int index, int degrees);
    // The matte role the bin's "Use as mask" menu sets: "", "luma" or "alpha". Like
    // setAssetRotation, the caller owns the undo snapshot (AppController via MaskingController).
    bool setAssetMaskRole(int index, const QString &role);
    // Redraws every PDF's bin thumbnail; used after the PDF viewer addon is installed, when the
    // ones drawn without it are placeholders.
    void refreshPdfThumbnails();
    // Non-destructive bin-preview trim (microseconds); trimOutUs < 0 resets to the full duration.
    // Never touches the source file — applied to a clip's srcIn/srcOut when placed on the
    // timeline (see AppController::applyAssetLayout). Undo snapshot is the caller's, as above.
    bool setAssetTrim(int index, qint64 trimInUs, qint64 trimOutUs);
    // import_media({previews:false}): assets imported while this is set get no thumbnail or
    // filmstrip when their probe lands (the probe itself still runs); ensurePreview builds them
    // when something shows the asset.
    void setDeferPreviews(bool defer) { m_deferPreviews = defer; }
    // Starts the thumbnail and filmstrip job when the asset has none and none is running: for a
    // view showing it (the bin's cards), or anything that needs them now. Cheap to call often.
    Q_INVOKABLE void ensurePreview(int index);
    bool thumbnailJobPending(const QString &assetId) const { return m_thumbPending.contains(assetId); }
    int indexOfPath(const QString &path) const;
    // Drops the row from the project's asset table. Callers own the undo
    // snapshot and the in-use check; this only touches the bin.
    bool removeAssetAt(int index);
    // Reassigns which bin folder the row lives in (empty = root). Callers own the undo snapshot.
    bool moveAssetToFolder(int index, const QString &folderId);
    // Moves every asset currently in `folderId` to `newFolderId` in one pass — used when a folder
    // is deleted, to carry its direct-child assets up to the parent. Callers own the undo snapshot.
    int reparentAssetsInFolder(const QString &folderId, const QString &newFolderId);
    // Folder a new import lands in; empty = bin root. Set by AppController as the user navigates.
    void setImportFolderId(const QString &folderId) { m_importFolderId = folderId; }
    // Probes `absolutePath` off-thread and reports it back through assetSourceProbed without
    // touching the project, so the caller can apply the swap, the clip fixups and the undo
    // snapshot as one transaction. Returns false when nothing was started.
    bool startReplaceProbe(int index, const QString &absolutePath);
    // Re-probes the asset's own file because its content changed in place, through the same
    // assetSourceProbed path as a replace. The asset counts as import-pending until it lands,
    // and the caller applying it can tell it apart with takeRefresh(): a refresh keeps what the
    // user set on the asset (name, trim, rotation), where a replace takes the new file's.
    bool startRefreshProbe(int index);
    bool isRefreshPending(const QString &assetId) const { return m_refreshPending.contains(assetId); }
    bool takeRefresh(const QString &assetId) { return m_refreshPending.remove(assetId); }
    // The file differs from the one the asset was probed from, or there is no fingerprint to
    // compare against (projects saved before it existed) — either way a re-import re-probes.
    bool sourceNeedsRefresh(int index) const;
    // Writes a probed source over the asset at `assetId`, keeping the id. Keeping it is the
    // whole point: clips address their media through it, so they stay bound across the swap.
    // Callers own the undo snapshot and the clip fixups.
    bool applyProbedSource(const QString &assetId, const drift::MediaAsset &filled);
    // Re-reads the project after undo/redo has swapped it wholesale.
    void syncToProject();
    // Emits dataChanged for the rows whose rating or range counts moved since the last call.
    // syncToProject runs it for undo/redo; Source Lab calls it after its own edits.
    void refreshLabRoles();

    QJsonArray toJsonArray() const;
    void loadFromJsonArray(const QJsonArray &assets);
    void clear();

    // Fills hasAudio from MediaProbe off-thread when hasAudioKnown is false.
    void ensureAudioPresence(const QString &assetId);

    bool proxyBusy() const { return !m_proxyBuilding.isEmpty(); }
    double proxyProgress() const { return m_proxyProgress; }
    QString proxyCurrentName() const;
    int proxyQueuedCount() const { return m_proxyQueue.size(); }
    QString proxyBuildingId() const { return m_proxyBuilding; }
    // Background work still to land, for wait_idle: probes (imports, replaces, refreshes, and the
    // audio and frame-rate passes), bin thumbnails, and proxies building, queued or waiting for
    // their sidecar scan before they're queued.
    int pendingProbeCount() const
    {
        return int(m_importPending.size() + m_refreshPending.size() + m_audioProbePending.size()
                   + m_frameRateProbePending.size() + m_healthPending.size());
    }
    int pendingThumbnailCount() const { return int(m_thumbPending.size()); }
    // True when no job is running on the probe/scan pool or the proxy pool. Results a finished job
    // posted back may still be queued in the event loop: process events once after this turns true.
    // For tests that must assert that dropped work changed nothing (no per-frame use).
    bool backgroundJobsIdle() const { return m_jobs.activeThreadCount() == 0 && m_proxyPool.activeThreadCount() == 0; }
    int pendingProxyCount() const
    {
        return int((m_proxyBuilding.isEmpty() ? 0 : 1) + m_proxyQueue.size() + m_autoProxyPending.size());
    }
    // "none", "queued", "building", "ready" or "linked" for a video asset; empty for anything
    // else. "ready" means a proxy exists at the current proxy size, whether or not preview is set
    // to use proxies. "linked" means the proxy in use is a file made elsewhere that matched a
    // name pattern; Drift never deletes those.
    Q_INVOKABLE QString proxyState(const QString &assetId) const;
    // Whether a proxy exists for this media file at the current proxy size. By path, for timeline
    // clips, which carry their media's path but not always an asset.
    Q_INVOKABLE bool hasProxyForPath(const QString &path) const;
    int badgeRevision() const { return m_badgeRevision; }
    // The asset whose media is this file, or empty. For timeline clips, which carry their media's
    // path but not its asset id.
    Q_INVOKABLE QString assetIdForPath(const QString &path) const;
    // True once the check has found irregular frame spacing. The first ask for an asset that was
    // never checked starts the check in the background and answers false until it lands.
    Q_INVOKABLE bool isVariableFrameRate(const QString &assetId);
    Q_INVOKABLE bool isEditFriendly(const QString &assetId) const;
    // The asset's file is gone from disk. Checked when the project is set or changes, not on each ask.
    Q_INVOKABLE bool isMissing(const QString &assetId) const;
    // The quick structural check of a video's MP4/MOV container (repair::quickHealthCheck):
    // "ok", "damaged", or "" while it is unknown (not checked yet, not MP4/MOV, not a video). Runs
    // after every video import; the first ask for an asset never checked (a project just opened)
    // starts it in the background and answers "" until it lands. Session-only, never saved: the
    // check reads a few box headers, so recomputing it is cheaper than keeping it in step with the
    // file. Bindings name badgeRevision alongside it, like the other badges.
    Q_INVOKABLE QString mediaHealth(const QString &assetId);
    // Why it is damaged (translated), or empty.
    Q_INVOKABLE QString mediaHealthReason(const QString &assetId) const;
    int missingCount() const { return int(m_missing.size()); }
    Q_INVOKABLE void createProxies(const QStringList &assetIds);
    // Why the last proxy build for this asset failed, or empty. Cleared when it is queued again
    // or removed.
    QString proxyError(const QString &assetId) const { return m_proxyErrors.value(assetId); }
    // The video assets among these whose footage would preview slowly (what import's proxy
    // suggestion flags). Probes each file, in parallel.
    // Runs off the calling thread; the future yields the ids.
    QFuture<QStringList> slowToPreview(const QStringList &assetIds) const;
    // Waiting for its sidecar scan before an automatic proxy (proxySuggestion "always").
    bool isAutoProxyPending(const QString &assetId) const { return m_autoProxyPending.contains(assetId); }
    int autoProxyPendingCount() const { return int(m_autoProxyPending.size()); }
    // The proxy being built was cancelled or removed, and its job hasn't wound down yet.
    bool proxyCancelling(const QString &assetId) const
    {
        return !assetId.isEmpty() && assetId == m_proxyBuilding && m_proxyCancel.loadRelaxed() != 0;
    }
    // What the end of an import does with footage that would preview slowly: "ask" emits it in
    // importSuggestions, "always" queues proxies for it, "never" drops it (the preference).
    void setProxySuggestionMode(const QString &mode) { m_proxySuggestionMode = mode; }
    // Drops queued jobs and deletes built proxies. Not undoable, and doesn't need to be: a
    // proxy is a cache, not project content.
    Q_INVOKABLE void removeProxies(const QStringList &assetIds);
    Q_INVOKABLE void cancelProxies();

    // The patterns that find proxies made elsewhere (ProxyNaming strings). Setting them
    // re-scans every asset.
    void setProxyNamePatterns(const QStringList &patterns);
    // Where new proxies and reversed renders are saved (ProxyLocation). `folder` is scanned for
    // proxies whatever the mode, so switching modes loses nothing already made. Only the current
    // folder is scanned: after a change, proxies in the old one aren't found (not moved or
    // deleted). A changed folder re-scans every asset.
    void setProxyLocation(drift::ProxyLocation location, const QString &folder);
    drift::ProxyLocation proxyLocation() const { return m_proxyLocation; }
    QString proxyFolder() const { return m_proxyFolder; }
    // The chosen folder is missing or takes no write, so a proxy or reversed render went to the
    // app cache. Warns once per folder per session.
    void reportFolderUnavailable(const QString &folder);
    // "beside" | "folder" | "cache" | "linked" for the proxy the preview uses, "" without one.
    Q_INVOKABLE QString proxyWhere(const QString &assetId) const;
    // The file the preview uses as this asset's proxy, "" without one.
    QString proxyPath(const QString &assetId) const;
    // Re-scans the folders beside these assets' sources for proxies, off-thread. The no-argument
    // form covers every asset.
    void refreshSidecars(const QStringList &assetIds);
    void refreshSidecars();
    // A reversed render could not be written beside its source and went to the app cache; shows
    // the same notice as a proxy batch that did.
    void reportProxyFallback(const QString &sourcePath);
    // Checks that `file` can stand in as this asset's proxy and what naming pattern it implies,
    // then answers with proxyLinkProbed. Nothing is linked until commitProxyRule.
    Q_INVOKABLE void linkProxy(const QString &assetId, const QUrl &file);
    // Asks for `pattern` to be added to the saved list. The preferences own the list, so this
    // only emits proxyRuleLearned; the preferences answer through setProxyNamePatterns.
    Q_INVOKABLE void commitProxyRule(const QString &pattern);

signals:
    // Clips on the timeline got the thumbnail or filmstrip their asset just received (they were
    // placed before it existed).
    void clipPreviewsFilled();
    void countChanged();
    void importingChanged();
    void importProgress(int done, int total, const QString &name);
    void importFinished(int materialized, int failed);
    // Fired when probe/thumb/audio metadata lands so unlink affordances can refresh.
    void assetMetadataChanged(const QString &assetId);
    // Narrower than assetMetadataChanged: only for a change to a *card-level* field the bin grid
    // snapshots (name/kind/duration/path — see MediaAssetsTab.qml's combinedItems), so its
    // listener knows a real rebuild is warranted. A thumbnail-only change (rotate, a thumbnail
    // regenerating) does not emit this — those refresh their own delegate's image in place.
    void assetCardChanged(const QString &assetId);
    // Result of startReplaceProbe. Nothing has been applied yet; the caller decides whether the
    // probed media is an acceptable stand-in and calls applyProbedSource if so.
    void assetSourceProbed(const QString &assetId, const drift::MediaAsset &filled, bool ok);
    // A probe is about to re-read an asset's current path because the file there changed.
    // Emitted before the probe starts, so every path-keyed cache can be dropped first and the
    // probe regenerates from the new file rather than reading back the old one.
    void sourceContentChanging(const QString &path);
    // A file that passed the suffix whitelist and then could not be read at all, so its bin row
    // was withdrawn. Without this the row just disappears and the user is told nothing. For a video
    // it waits for the health check and does not fire when repairSuggested does.
    void assetImportFailed(const QString &name);
    void proxyJobsChanged();
    void proxyStateChanged(const QString &assetId);
    void badgeRevisionChanged();
    // mediaHealth for this asset has an answer, or a different one.
    void mediaHealthChanged(const QString &assetId);
    // An import met a video whose index (moov) is gone, the case Media Repair can salvage: offer
    // to open it there. assetId is empty when the file could not be opened at all and its bin row
    // was withdrawn (fired instead of assetImportFailed for it); path is the file either way.
    void repairSuggested(const QString &assetId, const QString &path, const QString &name,
                         const QString &reason);
    // A proxy appeared or went away, so what the preview reads has changed.
    void proxiesChanged();
    // A sidecar scan for the current proxy folder has been applied (also when nothing changed).
    void sidecarScanFinished();
    void proxyFailed(const QString &name, const QString &error);
    // A batch of proxies could not be written beside their sources and went to the app cache
    // instead. `folders` are the unwritable source folders, deduplicated, in native form.
    void proxyLocationFallback(const QStringList &folders);
    // The chosen proxy folder is missing or read-only; new files go to the app cache instead.
    // Native form. Once per folder per session.
    void proxyFolderUnavailable(const QString &folder);
    // Result of linkProxy. `pattern` is the rule the file implies and `otherMatches` how many
    // other video assets in the project already have a file that rule would find. `error` is
    // non-empty (user-facing) when the file was refused.
    void proxyLinkProbed(const QString &assetId, const QString &pattern, int otherMatches,
                         const QString &error);
    void proxyRuleLearned(const QString &pattern);
    // Emitted once every probe of an import has landed: assets that would preview faster from a
    // proxy, and assets with a variable frame rate. Either list may be empty, not both.
    void importSuggestions(const QStringList &proxyAssetIds, const QStringList &vfrAssetIds);

private:
    // `sourceUris` maps an absolute path to the content:// URI it was materialized from, so the
    // asset can be rehydrated after its copy is gone. Empty on desktop. `destinationFolderId` is
    // captured by the caller at import *start*, not read from m_importFolderId here — the async
    // path's copy stage can outlive the user navigating to a different folder, and a member read
    // at completion would land new assets wherever they'd navigated to instead.
    void importFiles(const QStringList &paths, const QHash<QString, QString> &sourceUris,
                     const QString &destinationFolderId);
    QStringList importFilesReturningIds(const QStringList &paths,
                                        const QHash<QString, QString> &sourceUris,
                                        const QString &destinationFolderId);
    bool containsPath(const QString &path) const;
    void refreshMediaAt(int index);
    void startImportJob(const QString &assetId, const QString &absolutePath, bool imageOnly);
    void startThumbJob(const QString &assetId);
    void applyImportResult(const QString &assetId, const drift::MediaAsset &filled, bool ok,
                           bool suggestProxy = false);
    void startNextProxy();
    void bumpBadges();
    void refreshMissing();
    // `announce`: an import, so a lost index raises repairSuggested.
    void startHealthCheck(const QString &assetId, bool announce);
    void checkFailedImport(const QString &path, const QString &name);
    // `sourcePath` is the file the job actually read. It is compared against the asset's current
    // path on landing so a result for media that has since been replaced is dropped.
    void applyThumbResult(const QString &assetId, const QString &sourcePath, const QString &thumb,
                          const QString &strip);
    void applyAudioPresence(const QString &assetId, const QString &sourcePath, bool hasAudio,
                            int sampleRate, int channels);
    void emitAssetRowChanged(int index, const QList<int> &roles);
    void snapshotAssets();
    QList<QString> currentPaths() const;
    QList<QString> currentFolderIds() const;
    QList<QString> currentEdits() const;
    // Rating and range counts per asset, in order: what the bin filters read. Separate from
    // currentEdits so a rating change does not look like a trim and regenerate thumbnails.
    QList<QString> currentLabState() const;
    QList<QString> m_syncedLab;
    const drift::MediaAsset *assetAtIndex(int index) const;
    drift::MediaAsset *assetAtIndex(int index);

    drift::Project *m_project = nullptr;
    bool m_importing = false;
    // Asset order and per-row source paths as of the last change this model itself made, so
    // syncToProject() can tell an undone asset edit from every other undo. A replaced source
    // leaves the order alone and only moves a path, which is why both are tracked.
    QList<QString> m_syncedOrder;
    QList<QString> m_syncedPaths;
    QList<QString> m_syncedFolderIds;
    // Per-row rotation override and trim, for the same reason: an undone bin rotate/trim leaves
    // order, path and folder alone, and the card (thumbnail, duration text) has to follow it.
    QList<QString> m_syncedEdits;
    QString m_importFolderId;
    QSet<QString> m_importPending;
    QSet<QString> m_refreshPending;
    // The latest replace probe started per asset. setProject() clears the pending flags, which is
    // what lets a second probe start for an asset whose first is still running — after a reload,
    // say, where the asset id survives. The older one is then superseded: its result is dropped
    // and the newer one, which always lands, does the bookkeeping. Not cleared by setProject(),
    // which also runs for a mere model refresh (template import, collect media) with the asset
    // still there and its probe still the one to wait for.
    QHash<QString, quint64> m_probeToken;
    quint64 m_completingProbeToken = 0;
    quint64 m_lastProbeToken = 0;
    bool m_deferPreviews = false;
    // ensurePreview tried these already (an asset whose first frame won't decode never gets a
    // thumbnail); cleared when the project changes under the bin (undo, load).
    QSet<QString> m_previewTried;
    // Imported with previews deferred, probe still running.
    QSet<QString> m_previewsDeferred;
    QSet<QString> m_thumbPending;
    // Asset ids whose settings (rotation/trim) changed again while a thumbnail job for them was
    // already in flight — the in-flight job's result is stale the moment it lands, so its landing
    // immediately kicks a fresh job rather than silently keeping the outdated image.
    QSet<QString> m_thumbStale;
    QSet<QString> m_audioProbePending;
    QSet<QString> m_frameRateProbePending;
    struct HealthEntry
    {
        QString path; // the file the answer is for; a replaced source makes it stale
        drift::repair::QuickHealth health;
    };
    QHash<QString, HealthEntry> m_health;
    QSet<QString> m_healthPending;
    JobRegistry *m_jobRegistry = nullptr;
    // Probe and thumbnail jobs run here rather than on the global pool, because the destructor
    // has to be able to wait for them: each captures `this` and posts its result back with
    // QMetaObject::invokeMethod(this, ...). Nothing joined them before, so a job outliving the
    // object called into freed memory — the tests are where that bites, since AssetLibrary is a
    // stack local per test function and the address is handed straight to the next one.
    QThreadPool m_jobs;

    // Collected across one import's probes, flushed as importSuggestions when the last lands.
    QStringList m_suggestProxyIds;
    QStringList m_suggestVfrIds;

    // Asset ids, FIFO. The building one is not in the queue.
    QStringList m_proxyQueue;
    QStringList m_proxyNamePatterns;
    QString m_proxySuggestionMode = QStringLiteral("ask");
    // "always": imported assets waiting for a sidecar scan before a proxy is queued for them, so
    // an existing proxy (generated or external) is found first and never re-encoded or overwritten.
    QSet<QString> m_autoProxyPending;
    // Unwritable source folders met since the queue last drained.
    QStringList m_proxyFallbackFolders;
    drift::ProxyLocation m_proxyLocation = drift::ProxyLocation::Beside;
    QString m_proxyFolder;
    QSet<QString> m_proxyFolderWarned;
    QString m_proxyBuilding;
    double m_proxyProgress = 0.0;
    int m_badgeRevision = 0;
    // Asset ids whose file is absent from disk. Image sequences and composites are never in it.
    QSet<QString> m_missing;
    QAtomicInt m_proxyCancel;
    QHash<QString, QString> m_proxyErrors;
    // Its own single-thread pool: a proxy render runs for minutes and must not hold up the
    // probe and thumbnail jobs on m_jobs.
    QThreadPool m_proxyPool;
};
