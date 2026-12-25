#pragma once

#include "app/editor/ExportGadgets.h"
#include "app/farm/RenderJob.h"
#include "app/farm/RenderTask.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

namespace drift {
class Project;
}

namespace drift::farm {

class WorkerProcess;

// What a template batch did: how many rows were queued, the rows that were not, and why nothing was.
struct TemplateBatchSummary
{
    Q_GADGET
    Q_PROPERTY(int queued MEMBER queued FINAL)
    Q_PROPERTY(QStringList failures MEMBER failures FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    int queued = 0;
    QStringList failures;
    QString error;
    bool operator==(const TemplateBatchSummary &) const = default;
};

// What a per-chapter batch queued: the job ids, or why nothing was.
struct ChapterBatchSummary
{
    Q_GADGET
    Q_PROPERTY(int queued MEMBER queued FINAL)
    Q_PROPERTY(QStringList jobIds MEMBER jobIds FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    int queued = 0;
    QStringList jobIds;
    QString error;
    bool operator==(const ChapterBatchSummary &) const = default;
};

// The persistent list of renders waiting, running and finished. Jobs aimed at this machine are run
// one at a time here, in the editor's process or in a `--headless --worker` child; jobs aimed at
// the farm are only stored here and driven by FarmCoordinator through update().
class RenderQueue : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool autoStart READ autoStart WRITE setAutoStart NOTIFY autoStartChanged FINAL)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged FINAL)
    Q_PROPERTY(bool useWorkerProcess READ useWorkerProcess WRITE setUseWorkerProcess NOTIFY useWorkerProcessChanged FINAL)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY countChanged FINAL)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        NameRole,
        StateRole,
        ProgressRole,
        ErrorRole,
        OutputRole,
        TargetRole,
        LogRole,
        WorkerRole,
        ChunkDoneRole,
        ChunkTotalRole,
        CreatedRole,
        StartedMsRole,
        FinishedMsRole,
    };

    // `directory` holds queue.json and the project snapshots; empty uses the app data folder.
    explicit RenderQueue(const QString &directory = {}, QObject *parent = nullptr);
    ~RenderQueue() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool autoStart() const { return m_autoStart; }
    void setAutoStart(bool on);
    bool paused() const { return m_paused; }
    void setPaused(bool on);
    bool useWorkerProcess() const { return m_useProcess; }
    void setUseWorkerProcess(bool on);
    int activeCount() const;

    // What `addCurrent` snapshots; set by the app, which owns the open project.
    void setSnapshotProvider(std::function<drift::Project()> provider) { m_snapshot = std::move(provider); }

    // From the export dialog. `target` is "local" or "farm"; `hold` forces the job to wait for
    // start() even when the queue auto-starts. Returns the job id, empty if nothing could be queued.
    Q_INVOKABLE QString addCurrent(const QUrl &output, const drift::ExportOptions &settings, const QString &target,
                                   bool hold = false);
    // A job from a project file already on disk (the CLI, a template batch row). The file is copied
    // into the queue's own folder, and the procedural packages under packagesRoot with it.
    QString addProjectFile(const QString &projectFile, const QString &output, const QVariantMap &settings,
                           JobTarget target, bool hold, const QJsonObject &source = {},
                           const QString &packagesRoot = {});
    // From "Render with data": one job per row of the template at `folder`. `target` is "local" or
    // "farm". Returns {queued, failures, error}.
    Q_INVOKABLE drift::farm::TemplateBatchSummary addTemplateBatch(const QString &folder, const QUrl &dataFile,
                                                                   const QString &output, int row, bool all,
                                                                   const QString &target);
    // Queues one job per timeline bookmark chapter into `outputDir`, named "<01> - <Title>.<ext>".
    Q_INVOKABLE drift::farm::ChapterBatchSummary addChapterBatch(const QUrl &outputDir,
                                                                 const drift::ExportOptions &settings,
                                                                 const QString &target, bool hold = false);
    Q_INVOKABLE void start(const QString &id);
    Q_INVOKABLE void startAll();
    Q_INVOKABLE void hold(const QString &id);
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void retry(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void move(const QString &id, int delta);
    Q_INVOKABLE void openOutput(const QString &id) const;
    Q_INVOKABLE void showOutputFolder(const QString &id) const;

    // For FarmCoordinator and tests. update() applies `fn` to the job, notifies views and saves
    // soon; it does nothing for an unknown id.
    const RenderJob *find(const QString &id) const;
    QList<const RenderJob *> jobs() const;
    void update(const QString &id, const std::function<void(RenderJob &)> &fn);

signals:
    void autoStartChanged();
    void pausedChanged();
    void useWorkerProcessChanged();
    void countChanged();
    void message(const QString &text, const QString &severity);
    // The open project has 3D scene code that may not run yet.
    void sceneCodeRefused();
    // A farm job entered or left Queued, or was asked to stop.
    void farmWorkChanged();
    void jobFinished(const QString &id, bool ok);

private:
    int indexOf(const QString &id) const;
    void load();
    void save();
    void scheduleSave();
    void pump();
    void startLocal(const QString &id);
    void finishLocal(const QString &id, const TaskResult &result);
    void setProgress(const QString &id, double fraction);
    // Writes `project` beside the queue, for addProjectFile to copy. Empty after telling the user it failed.
    QString writeStaging(const drift::Project &project);
    QString directory() const { return m_directory; }

    QString m_directory;
    QList<RenderJob> m_jobs;
    bool m_autoStart = false;
    bool m_paused = false;
    bool m_useProcess = true;
    std::function<drift::Project()> m_snapshot;
    QTimer m_saveTimer;

    QString m_runningId;
    std::shared_ptr<std::atomic<bool>> m_cancelFlag;
    WorkerProcess *m_worker = nullptr;
};

} // namespace drift::farm
