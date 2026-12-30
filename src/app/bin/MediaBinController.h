#pragma once

#include "core/project/media/MediaAsset.h"
#include "app/bin/BinFolderListModel.h"
#include "app/bin/MediaBinHealth.h"
#include "app/bin/RelinkMediaModel.h"

#include <QAtomicInt>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>

#include <functional>

class AppController;

namespace drift {
struct MediaEditSpec;
}

// Media-bin folders and file operations, reached from QML as EditorState.bin.
class MediaBinController : public QObject
{
    friend class AppController;

    Q_OBJECT

    Q_PROPERTY(BinFolderListModel *folderModel READ folderModel CONSTANT FINAL)
    Q_PROPERTY(RelinkMediaModel *relinkModel READ relinkModel CONSTANT FINAL)
    // Which bin folder is currently being viewed; empty = bin root. Transient navigation state —
    // not persisted, not undoable, same treatment as mediaGridMode's touch-only sibling.
    Q_PROPERTY(QString currentFolderId READ currentFolderId WRITE setCurrentFolderId
                   NOTIFY currentFolderIdChanged FINAL)
    // True while importFolder's off-thread directory walk is running, so the bin can raise its
    // progress overlay over a slow tree (a big hierarchy, or a Flatpak document-portal mount).
    Q_PROPERTY(bool importingFolder READ importingFolder NOTIFY importingFolderChanged FINAL)
    // Id of the asset whose replacement is being probed, empty when idle. Only that one bin row
    // goes busy: the rest of the panel stays usable, and the wait belongs to the row the user
    // right-clicked.
    Q_PROPERTY(QString replacingAssetId READ replacingAssetId NOTIFY replacingAssetIdChanged FINAL)
    // True while a bin-row crop/trim is encoding. Progress belongs to MediaPreviewWindow.
    Q_PROPERTY(bool editing READ editing NOTIFY editChanged FINAL)
    Q_PROPERTY(double editProgress READ editProgress NOTIFY editChanged FINAL)
    Q_PROPERTY(QString editStatus READ editStatus NOTIFY editChanged FINAL)
    // The running (or, once it finishes, the last) asset edit job is a frame-rate conversion
    // rather than a crop, so the finish can be worded for it. Also carries its name while it runs,
    // since a conversion has no preview window to show progress in.
    Q_PROPERTY(bool editIsConversion READ editIsConversion NOTIFY editChanged FINAL)
    Q_PROPERTY(QString editName READ editName NOTIFY editChanged FINAL)
    Q_PROPERTY(bool relinkScanning READ relinkScanning NOTIFY relinkScanningChanged FINAL)
    Q_PROPERTY(int relinkScanFiles READ relinkScanFiles NOTIFY relinkScanProgressChanged FINAL)
    Q_PROPERTY(int relinkScanMatched READ relinkScanMatched NOTIFY relinkScanProgressChanged FINAL)

public:
    explicit MediaBinController(AppController *app, QObject *parent = nullptr);
    ~MediaBinController() override;

    BinFolderListModel *folderModel() { return &m_folderModel; }
    RelinkMediaModel *relinkModel() { return &m_relinkModel; }
    QString currentFolderId() const { return m_currentFolderId; }
    void setCurrentFolderId(const QString &folderId);
    bool importingFolder() const { return m_importingFolder; }
    QString replacingAssetId() const { return m_replacingAssetId; }
    bool editing() const { return m_editing; }
    double editProgress() const { return m_editProgress; }
    QString editStatus() const { return m_editStatus; }
    bool editIsConversion() const { return m_editIsConversion; }
    QString editName() const { return m_editKeepName; }
    bool relinkScanning() const { return m_relinkScanning; }
    int relinkScanFiles() const { return m_relinkScanFiles; }
    int relinkScanMatched() const { return m_relinkScanMatched; }

    // Bin folder CRUD. parentId empty = bin root; nesting is arbitrary depth.
    Q_INVOKABLE QString createFolder(const QString &name, const QString &parentId);
    Q_INVOKABLE bool renameFolder(const QString &folderId, const QString &name);
    // Reparents the folder itself, keeping its own assets and subfolders — they stay pointed
    // at it, so they move along without being touched individually. Refuses moving a folder
    // into itself or into one of its own descendants.
    Q_INVOKABLE bool moveFolder(const QString &folderId, const QString &newParentId);
    // Moves the folder's direct children (assets and subfolders) up to its own parent, then
    // removes it. Never blocks and never recurses into deleting contents.
    Q_INVOKABLE bool deleteFolder(const QString &folderId);
    Q_INVOKABLE bool moveAssetToFolder(int assetIndex, const QString &folderId);
    // Multi-select bulk move, one undo step for the whole batch. Returns how many were moved.
    Q_INVOKABLE int moveAssetsToFolder(const QStringList &assetIds, const QString &folderId);
    // Imports a whole directory: mirrors its subfolder tree into the bin (one new bin folder per
    // filesystem folder, including empty ones) and imports every media file into the bin folder
    // matching its containing directory. `folderUrl` must be a local (file://) directory. The
    // directory walk runs off-thread, so this returns as soon as it starts — false means the URL
    // didn't resolve to a readable directory or an import was already running, and the outcome
    // arrives as folderImportFinished. Stops after a fixed number of files so a folder picked by
    // mistake can't queue thousands of probes. Not undoable — like a plain media import, "undo"
    // is deleting the folder by hand — but still marks the project dirty, so autosave and the
    // unsaved-changes prompt cover the hierarchy it creates.
    Q_INVOKABLE bool importFolder(const QUrl &folderUrl);
    // Imports every local directory among `urls` the way importFolder does — one mirrored bin
    // folder tree each, walked one after another — and returns the URLs that were not
    // directories, for the caller to import as ordinary media. A drop is why this exists: QML
    // is handed plain file:// URLs and cannot tell a folder from a file, so dropping one used
    // to import nothing at all. The whole batch reads as one `importingFolder` stretch and
    // reports one folderImportFinished with the totals.
    Q_INVOKABLE QList<QUrl> importFoldersFrom(const QList<QUrl> &urls);
    // Points an existing bin row at a different file, keeping every clip that uses it where it
    // is — its position, trim, effects and transitions all survive. Asynchronous: true only means
    // the probe started, and the outcome arrives as replaceFinished.
    Q_INVOKABLE bool replaceSource(int assetIndex, const QUrl &url);
    // replaceSource for a caller that renders the replacement itself (Source Lab). `adjust` runs on
    // the probed asset, and may edit the project's clips, before the swap, so what it does lands
    // in the swap's own undo step. The caller keeps the asset's name, ranges and so on by copying
    // them over from the project's current row, which is untouched until after `adjust`.
    bool replaceSourceWith(int assetIndex, const QUrl &url,
                           std::function<void(drift::MediaAsset &replacement)> adjust);
    // Re-reads a bin row's own file after it changed in place: new duration and media, with the
    // name, trim and rotation the user gave the row kept, and every cache of the old content
    // dropped. Undoable. Asynchronous: true only means the probe started — the row stays
    // import-pending until it lands.
    Q_INVOKABLE bool refreshSource(int assetIndex);
    // Refreshes every row whose file no longer matches the size and modification time recorded
    // when it was probed. Run when a project opens. Rows with no record (older projects) are left
    // alone: re-probing all of them would cost every open. Returns how many probes started.
    int refreshChangedSources();
    // Whether the last refresh of `assetId` was refused (unreadable, or now another kind of
    // media), clearing the record. The fingerprint cannot say: a refused refresh leaves it as it
    // was, and an asset from an older project never had one.
    bool takeRefreshFailure(const QString &assetId) { return m_refreshFailed.remove(assetId); }
    // Writes an image asset (a freeze frame, typically) out to `url`. The format follows the
    // destination's extension, so the picker's name filter never has to be reported back.
    Q_INVOKABLE bool exportImage(int assetIndex, const QUrl &url);
    // Copies the asset's file to `url` byte for byte. Asynchronous: true only means the copy
    // started, and the outcome arrives as saveFinished.
    Q_INVOKABLE bool saveAs(int assetIndex, const QUrl &url);
    // Rewrites the bin row: trim [inSeconds, outSeconds] and crop in display-normalized 0..1.
    // outSeconds < 0 means through the end. The original name is kept. Asynchronous; the
    // outcome arrives as editFinished, and the row is then rebound via replaceSource.
    Q_INVOKABLE bool saveEdit(int assetIndex, double inSeconds, double outSeconds,
                              double cropX, double cropY, double cropW, double cropH);
    Q_INVOKABLE void cancelEdit();
    // Renders a bin video's trim and crop into a new bin item, "<name> (trimmed)", leaving the
    // original alone. Reports progress through editChanged like a save; the new item's id
    // arrives as copyRendered, a failure as editFinished(false, ...).
    Q_INVOKABLE bool renderCopy(int assetIndex, double inSeconds, double outSeconds,
                                double cropX, double cropY, double cropW, double cropH);
    // The undo-free core of addSubclip, for callers that batch several into one edit. `name`
    // empty = "<source> (<range>)"; `rating` is the new row's own. Accepts video and audio.
    QString appendSubclip(const QString &assetId, drift::TimeUs inUs, drift::TimeUs outUs,
                          const QString &name, int rating);
    // Adds a bin item for the video's or audio's [inSeconds, outSeconds] range: same file, no copy, the range
    // stored as its trim. Placed right after the source. Returns the new id, or empty when the
    // asset is neither video nor audio or the range is empty.
    Q_INVOKABLE QString addSubclip(const QString &assetId, double inSeconds, double outSeconds);
    // "Convert to edit-friendly format": re-encodes each video asset onto a constant, standard
    // frame rate and swaps it in, one at a time, the same undoable way a crop does, marking the
    // asset edit-friendly. The original file is left where it was.
    Q_INVOKABLE void convertToConstantFrameRate(const QStringList &assetIds);
    // "Convert to Apple ProRes 422": transcodes video assets to Apple ProRes 422 QuickTime MOV
    // in-process, one at a time, into a Transcodes_ProRes/ folder beside the project (or the
    // source), and swaps each in the way a crop does. Never writes onto a source file.
    Q_INVOKABLE void convertToProRes(const QStringList &assetIds);
    // The document was replaced (load, new, close) while a replace's probe ran: AssetLibrary
    // drops the probe, so finalizeReplace never runs. Clears the busy row, and the edit that
    // was waiting on it (jmn8718/Drift#74).
    void dropPendingReplace();
    // Applies the relinks offered by the last siblingRelinkAvailable, as one undoable edit.
    Q_INVOKABLE void relinkSiblings();
    // Points every path in `remap` (old file -> new file) at its new file, as one undoable edit
    // labelled `label`, and refreshes the bin and the timeline's caches. False when a locked track
    // holds one of the clips: the edit is then refused as a whole and nothing changes.
    bool relinkPaths(const QHash<QString, QString> &remap, const QString &label);
    // Project health: at most `limit` problems listed (n counts them all).
    Q_INVOKABLE drift::HealthReport validateProject(int limit = 200) const;
    // Assets whose file is gone, with how many clips use each.
    Q_INVOKABLE drift::MissingMediaReport missingMedia() const;
    // relink_media({from, to} | {search_dir}, dry_run?): see the catalog entry.
    drift::RelinkReport relinkMedia(const QJsonObject &args);
    Q_INVOKABLE drift::RelinkReport relinkFolder(const QString &from, const QString &to, bool dryRun);
    Q_INVOKABLE drift::RelinkReport relinkSearchFolder(const QUrl &folder, bool dryRun);
    // Asynchronous NAS-safe recursive search for missing files across `folderUrl`.
    Q_INVOKABLE void startRelinkScan(const QUrl &folderUrl, bool matchTranscodedExtensions = false,
                                        bool ignoreSize = false);
    Q_INVOKABLE void cancelRelinkScan();
    // Checks `pickedFileUrl`'s parent folder for missing siblings of other offline assets.
    Q_INVOKABLE QVariantMap probeRelinkCandidatesForFile(const QString &oldPath, const QUrl &pickedFileUrl,
                                                         bool matchTranscodedExtensions = false,
                                                         bool ignoreSize = false) const;
    // Applies an explicit oldPath -> newPath map as one undoable edit.
    Q_INVOKABLE drift::RelinkReport applyRelinkMap(const QVariantMap &remapVariant);
    // Refreshes relinkModel from the current missing media list.
    Q_INVOKABLE void loadMissingForRelink();
    Q_INVOKABLE void setRelinkRowTarget(const QString &oldPath, const QString &newPath);
    Q_INVOKABLE void applyRelinkReportToModel(const drift::RelinkReport &report);
    Q_INVOKABLE void applyRelinkMapToModel(const QVariantMap &map);
    Q_INVOKABLE drift::RelinkReport applySelectedRelinks();
    // Removes (or with dryRun lists) the assets no clip uses, composites and stabilize sources kept.
    Q_INVOKABLE drift::RemoveReport removeUnusedAssets(bool dryRun);

signals:
    void currentFolderIdChanged();
    void importingFolderChanged();
    void proresTranscodeFinished(int convertedCount, int failedCount);
    // Outcome of importFolder: how many bin folders and assets it actually created, how many
    // files it passed over as unrecognized, and whether the walk stopped at the file limit with
    // more still on disk.
    void folderImportFinished(int folders, int files, int skipped, bool truncated);
    // Outcome of replaceSource. `message` is a ready-to-show reason on failure and the new
    // media's name on success. `adjustedClips` counts clips whose source range no longer fitted
    // the replacement and was pulled back to it.
    void replaceFinished(bool ok, const QString &message, int adjustedClips);
    // The same outcome tagged with the asset it belongs to, for a caller (the MCP) that waits on
    // one particular replace while others may finish around it.
    void replaceFinishedFor(const QString &assetId, bool ok, const QString &message);
    void replacingAssetIdChanged();
    // A missing file was relinked, and `count` other missing files from its old folder sit under
    // the same name and size in `folder`, its new one. relinkSiblings applies them.
    void siblingRelinkAvailable(int count, const QString &folder);
    void saveFinished(bool ok, const QString &name);
    void editChanged();
    void editFinished(bool ok, const QString &message);
    void copyRendered(const QString &assetId);
    void relinkScanningChanged();
    void relinkScanProgressChanged();
    void relinkScanFinished(const drift::RelinkReport &report, bool cancelled);

private:
    // Every replace outcome goes out on both signals; one place so no outcome misses one.
    void reportReplace(const QString &assetId, bool ok, const QString &message, int adjustedClips);
    // Applies a finished replace probe as one undoable transaction, or reports why it cannot be.
    void finalizeReplace(const QString &assetId, const drift::MediaAsset &filled, bool ok);
    // Moves every clip bound to `assetId` onto the replacement media. Returns how many had a
    // source range that no longer fitted and had to be pulled back to it.
    int rebindClipsToAsset(const QString &assetId, const drift::MediaAsset &asset, int oldBinCorrection,
                           bool mediaChanged);
    // Runs spec off-thread and swaps its output in for the asset at assetIndex, reporting through
    // editChanged/editFinished. The caller has checked no edit is running.
    void startEditJob(const QString &assetId, const QString &name,
                      const drift::MediaEditSpec &spec, bool conversion,
                      const QString &status = QString(), bool reuseOutput = false);
    // The encode has ended (ok) or failed: swaps the output in for the asset, or reports why not.
    // keepOutput leaves the file alone on failure — it is not this edit's to delete.
    void landEdit(const QString &assetId, const QString &outputPath, bool ok, const QString &error,
                  bool keepOutput);
    void startNextProRes();
    void onProResEditFinished(bool ok, const QString &message);
    void finishProResBatch();
    void startNextConversion();
    // Starts the off-thread walk of `path`. Does not touch m_importingFolder: the queue owns
    // that, so a batch of folders is one busy stretch instead of flickering per folder.
    void beginFolderWalk(const QString &path);
    // Walks the next queued folder, or ends the batch and reports the totals it gathered.
    void startNextFolderImport();
    // Old path -> new path for every other missing asset that lived in oldPath's folder and has a
    // file of the same name and size in newPath's folder.
    QHash<QString, QString> findSiblingRelinks(const QString &assetId, const QString &oldPath,
                                               const QString &newPath) const;

    AppController *m_app = nullptr;
    BinFolderListModel m_folderModel;
    RelinkMediaModel m_relinkModel;
    QString m_currentFolderId;
    bool m_importingFolder = false;
    QString m_replacingAssetId;
    // The content:// URI the in-flight replace picked, held across the probe so it can be put back
    // on the asset once applyProbedSource has overwritten the struct.
    QString m_replacingAssetSourceUri;
    QSet<QString> m_replacesByAgent; // assets whose in-flight replace an agent call started
    std::function<void(drift::MediaAsset &)> m_replaceAdjust;
    QSet<QString> m_refreshFailed;
    QHash<QString, QString> m_siblingRelink;
    bool m_editing = false;
    double m_editProgress = 0.0;
    QString m_editStatus;
    QString m_editKeepName;
    QString m_editingAssetId;
    // The edit's render while the replace it started is pending; removed if that replace is
    // dropped (jmn8718/Drift#74).
    QString m_editOutputPath;
    QString m_editOutputAssetId;
    QAtomicInt m_editCancel = 0;
    bool m_editIsConversion = false;
    // Asset ids waiting for convertToConstantFrameRate; the edit job runs one at a time.
    QStringList m_conversionQueue;
    struct ProResJob
    {
        QString assetId;
        QString name;
        QString inputPath;
        QString outputPath;
        int rotation = 0;
        bool reuse = false; // outputPath already holds a ProRes transcode of inputPath
    };
    QList<ProResJob> m_proresQueue;
    QString m_proresProjectId;
    QString m_proresLastError;
    int m_proresTotal = 0;
    int m_proresDone = 0;
    int m_proresFailed = 0;
    bool m_proresActive = false;
    bool m_proresInFlight = false;
    bool m_proresCancelled = false;
    bool m_editOutputKeep = false;
    // Folders waiting to be walked, and the totals of the batch in progress. One walk runs at
    // a time: each mutates the bin model on the GUI thread when it lands.
    QList<QUrl> m_folderQueue;
    int m_folderBatchFolders = 0;
    int m_folderBatchFiles = 0;
    int m_folderBatchSkipped = 0;
    bool m_folderBatchTruncated = false;
    bool m_relinkScanning = false;
    int m_relinkScanFiles = 0;
    int m_relinkScanMatched = 0;
    QAtomicInt m_relinkScanCancel = 0;
    QAtomicInt m_relinkScanGen = 0;
    // Workers that capture `this`; the destructor cancels and waits for them, because the
    // controller dies before QApplication, and the global pool would outlive it.
    QThreadPool m_workers;
};
