#pragma once

#include "app/bin/MediaRepairViews.h"
#include "core/base/Expected.h"
#include "engine/repair/RepairTypes.h"

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

class AppController;
class JobContext;
class MediaRepairFileModel;

// The Media Repair workspace: checks videos for damage and salvages what it can from broken ones
// (stills, a rebuilt clip from recovered frames, a trimmed copy of the clean part). Reached from
// QML as EditorState.mediaRepair.
//
// Files are addressed by a fileId of their own (the files model's fileId role), not by bin asset:
// the list also takes files from disk that were never imported, and a file that fails the import
// probe is exactly the one this is for. Scans and exports are JobRegistry jobs on the Analysis
// lane ("repair_scan", "repair_frames", "repair_rebuild", "repair_trim"), so get_job and wait_idle
// see them; nothing heavy runs on the GUI thread. Session-only: nothing here is saved.
class MediaRepairController : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("app/bin/MediaRepairFileModel.h")
    Q_PROPERTY(MediaRepairFileModel *files READ files CONSTANT FINAL)
    Q_PROPERTY(QString currentFileId READ currentFileId NOTIFY currentChanged FINAL)
    // The current file's state and last report; valid is false when there is no current file.
    Q_PROPERTY(MediaRepairReport report READ report NOTIFY reportChanged FINAL)
    // Any file is being scanned.
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged FINAL)
    // Indexed by the kind and health numbers packed into blockMap's cells.
    Q_PROPERTY(QStringList kindNames READ kindNames CONSTANT FINAL)
    Q_PROPERTY(QStringList healthNames READ healthNames CONSTANT FINAL)
    // The running export (exportFrames, rebuildClip, trimToClean); one at a time. kind is
    // "frames", "rebuild" or "trim", empty when idle.
    Q_PROPERTY(bool operationBusy READ operationBusy NOTIFY operationChanged FINAL)
    Q_PROPERTY(QString operationKind READ operationKind NOTIFY operationChanged FINAL)
    Q_PROPERTY(double operationProgress READ operationProgress NOTIFY operationChanged FINAL)
    Q_PROPERTY(QString operationStatus READ operationStatus NOTIFY operationChanged FINAL)
    // Files the last finished export wrote.
    Q_PROPERTY(QStringList lastOutputs READ lastOutputs NOTIFY operationChanged FINAL)
    // The last refusal or failure (translated), cleared when the next action starts.
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged FINAL)
    // The frame preview (requestFrame). previewUrl is image://repairframe/<serial>, empty before
    // the first frame lands; previewError is set instead when the frame would not decode.
    Q_PROPERTY(int previewFrame READ previewFrame NOTIFY previewChanged FINAL)
    Q_PROPERTY(QString previewUrl READ previewUrl NOTIFY previewChanged FINAL)
    Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewChanged FINAL)
    Q_PROPERTY(QString previewError READ previewError NOTIFY previewChanged FINAL)
    // Which layout the block map and the selection read: the carved one (true) or the indexed
    // one. Follows the file (carved when it was carved) until setShowRecovered picks; false
    // whenever there is no carved layout.
    Q_PROPERTY(bool showRecovered READ showRecovered WRITE setShowRecovered NOTIFY reportChanged FINAL)
    // The span picked on the block map (selectAt, selectFrame), re-read as the report fills in;
    // valid is false when nothing is picked. Cleared when the current file changes.
    Q_PROPERTY(MediaRepairSpan selectedSpan READ selectedSpan NOTIFY selectionChanged FINAL)

public:
    explicit MediaRepairController(AppController *app, QObject *parent = nullptr);
    ~MediaRepairController() override;

    MediaRepairFileModel *files() const { return m_files; }
    QString currentFileId() const { return m_currentFileId; }
    MediaRepairReport report() const { return reportFor(m_currentFileId); }
    bool scanning() const;
    QStringList kindNames() const;
    QStringList healthNames() const;
    bool operationBusy() const { return !m_operationKind.isEmpty(); }
    QString operationKind() const { return m_operationKind; }
    double operationProgress() const { return m_operationProgress; }
    QString operationStatus() const { return m_operationStatus; }
    QStringList lastOutputs() const { return m_lastOutputs; }
    QString lastError() const { return m_lastError; }
    int previewFrame() const { return m_previewFrame; }
    QString previewUrl() const { return m_previewUrl; }
    bool previewBusy() const { return m_previewInFlight; }
    QString previewError() const { return m_previewError; }
    bool showRecovered() const;
    void setShowRecovered(bool recovered);
    MediaRepairSpan selectedSpan() const;

    // --- The file list. Adding a file already in the list returns its existing id. Missing or
    // unreadable files are refused with lastError set (and a toast).
    // Local file URLs (a file dialog's or a drop's). Returns the ids, in order, of those taken.
    Q_INVOKABLE QStringList addFiles(const QList<QUrl> &urls);
    // A path or a file URL string. Returns its id, empty when refused.
    Q_INVOKABLE QString addPath(const QString &pathOrUrl);
    // Video bin assets. Returns the ids of those taken.
    Q_INVOKABLE QStringList addAssets(const QStringList &assetIds);
    // Adds the asset (or path) if needed, makes it current and scans it unless it has been
    // scanned already: the "Open Media Repair" action of the import toast. Returns its id.
    Q_INVOKABLE QString openAsset(const QString &assetId);
    Q_INVOKABLE QString openPath(const QString &pathOrUrl);
    // Cancels its scan first.
    Q_INVOKABLE void removeFile(const QString &fileId);
    Q_INVOKABLE void clearFiles();
    Q_INVOKABLE void setCurrentFile(const QString &fileId);

    // --- Reference clip: a healthy recording from the same camera, whose settings let frames
    // recovered from a file without its index be decoded. Empty clears it. Takes effect on the
    // next scan. Returns false (lastError set) for an unknown file or an unreadable reference.
    Q_INVOKABLE bool setReferencePath(const QString &fileId, const QString &pathOrUrl);
    Q_INVOKABLE bool setReferenceAsset(const QString &fileId, const QString &assetId);

    // --- Scanning. Returns the repair_scan job id (the running one if it is already being
    // scanned), empty when refused.
    Q_INVOKABLE QString scan(const QString &fileId);
    // Scans every file that is not being scanned and has no finished report.
    Q_INVOKABLE void scanAll();
    Q_INVOKABLE void cancelScan(const QString &fileId);
    Q_INVOKABLE MediaRepairReport reportFor(const QString &fileId) const;

    // --- The current file's layout, for the block map. The file's bytes are split into `cells`
    // equal runs (at most 65536); each cell is packed as
    //   kind | health << 8 | flags << 16
    // where kind indexes kindNames (the byte kind covering most of the cell), health indexes
    // healthNames (the worst health in the cell) and flags is the OR of the cell's span flags
    // (1 = a frame cut short, 2 = the index points past the end of the file). `recovered` reads
    // the carved layout (report.hasRecoveredLayout) instead of the indexed one. Empty when there
    // is no report yet.
    Q_INVOKABLE QList<int> blockMap(int cells, bool recovered = false) const
    {
        return blockMapFor(m_currentFileId, cells, recovered);
    }
    QList<int> blockMapFor(const QString &fileId, int cells, bool recovered) const;
    // The span holding byte `offset` (a hovered or tapped cell's detail).
    Q_INVOKABLE MediaRepairSpan spanAt(double offset, bool recovered = false) const;
    // Where frame `frame` of the current file lies (recovered layout when carved).
    Q_INVOKABLE MediaRepairSpan frameSpan(int frame) const;

    // --- Frame preview of the current file, decoded on the Analysis lane. While one decode runs,
    // only the latest request waits behind it, so scrubbing never queues up stale frames.
    Q_INVOKABLE void requestFrame(int frame, int maxEdge = 960);

    // --- Selection. selectAt picks the span holding byte `offset` in the shown layout, and for a
    // video frame also asks for its preview. selectFrame picks frame `frame` (switching to the
    // layout frame numbers address). A negative offset or frame clears the selection.
    Q_INVOKABLE void selectAt(double offset, int maxEdge = 960);
    Q_INVOKABLE void selectFrame(int frame, int maxEdge = 960);

    // The translated label of a kindNames, healthNames, verdict or file state name.
    Q_INVOKABLE QString label(const QString &name) const;

    // --- Salvage. Each returns its job id, empty when refused (lastError set). An empty fileId
    // means the current file. importToBin adds what was written to the media bin.
    // Where an output goes by default: beside the source when that folder takes writes, else the
    // user's Movies (Pictures for "frames") folder, under a name not yet taken. kind: "frames"
    // (a folder), "rebuild" or "trim" (a file).
    Q_INVOKABLE QString suggestedOutputPath(const QString &fileId, const QString &kind) const;
    // Stills of frames [first, last] (last -1: to the end) into `directory` (path or URL; empty:
    // the suggested folder). format "png" or "jpg".
    Q_INVOKABLE QString exportFrames(const QString &fileId, const QString &directory, int first = 0,
                                     int last = -1, bool keysOnly = false,
                                     const QString &format = QStringLiteral("png"), bool importToBin = false);
    // The recovered frames as a new MP4 (video only) at `fps` (<= 0: the file's own rate).
    Q_INVOKABLE QString rebuildClip(const QString &fileId, const QString &outputPath, double fps = 0,
                                    bool importToBin = false);
    // A stream copy of the longest clean stretch (report.cleanInSeconds..cleanOutSeconds).
    Q_INVOKABLE QString trimToClean(const QString &fileId, const QString &outputPath, bool importToBin = false);
    Q_INVOKABLE void cancelOperation();

    // The finished (or, mid-scan, early) report, for C++ readers such as the MCP ops.
    std::shared_ptr<const drift::repair::FileReport> fileReport(const QString &fileId) const;

signals:
    void currentChanged();
    void reportChanged();
    void scanningChanged();
    void operationChanged();
    void lastErrorChanged();
    void previewChanged();
    void selectionChanged();
    // ok is false for a failed or cancelled scan; message is the error then.
    void scanFinished(const QString &fileId, bool ok, const QString &message);
    // kind as operationKind. outputs are the files written.
    void operationFinished(const QString &kind, bool ok, const QString &message, const QStringList &outputs);

private:
    using Work = std::function<Expected<QStringList>(const drift::repair::FileReport &, JobContext &,
                                                     const std::atomic<bool> *,
                                                     const std::function<void(double)> &)>;

    QString addEntry(const QString &path, const QString &name, const QString &assetId);
    QString resolveFileId(const QString &fileId) const;
    void fail(const QString &message);
    void clearError();
    void notifyFile(const QString &fileId);
    void onScanProgress(const QString &fileId, double fraction, const QString &phase);
    void onScanReport(const QString &fileId, std::shared_ptr<const drift::repair::FileReport> report);
    void finishScan(const QString &fileId, const QJsonObject &job,
                    std::shared_ptr<const drift::repair::FileReport> report);
    void startPreview();
    void clearSelection();
    void resetPreview();
    QString startOperation(const QString &kind, const QString &fileId, bool importToBin, Work work);
    void onOperationProgress(double fraction);

    AppController *m_app = nullptr;
    MediaRepairFileModel *m_files = nullptr;
    QString m_currentFileId;
    bool m_scanning = false;

    QString m_operationKind;
    QString m_operationJobId;
    double m_operationProgress = 0.0;
    QString m_operationStatus;
    std::shared_ptr<std::atomic<bool>> m_operationCancel;
    QStringList m_lastOutputs;
    QString m_lastError;

    struct PreviewRequest
    {
        QString fileId;
        int frame = -1;
        int maxEdge = 0;
    };
    PreviewRequest m_previewWanted;
    bool m_previewPending = false;
    bool m_previewInFlight = false;
    int m_previewFrame = -1;
    QString m_previewUrl;
    QString m_previewError;

    // -1 follows the file, 0 indexed, 1 carved.
    int m_layoutChoice = -1;
    double m_selectedOffset = -1;
};
