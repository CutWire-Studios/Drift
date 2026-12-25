#pragma once

#include <QAtomicInt>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QThreadPool>

#include <functional>
#include <memory>

// Background work driven over MCP and the UI: transcription, diarization, voice generation.
// Each job gets an id an agent can poll (get_job) and cancel (cancel_job).
class JobContext
{
public:
    // Thread-safe; fraction is 0–1.
    void progress(double fraction, const QString &status = {});
    bool cancelled() const { return m_cancel.loadRelaxed() != 0; }
    void fail(const QString &code, const QString &message);
    void succeed(const QJsonObject &result);

private:
    friend class JobRegistry;
    struct State;
    std::shared_ptr<State> m_state;
    QAtomicInt m_cancel;
};

class JobRegistry : public QObject
{
    Q_OBJECT
public:
    // Local models share one lane so two big ONNX sessions never load at once; network jobs
    // run beside them. Render is for long GPU/CPU renders (range bakes) that must not hold up the
    // model lane. Analysis is for file inspection (media repair scans, the import health check):
    // disk-bound work that must not wait behind a model or a render.
    enum class Lane { Model, Network, Render, Analysis };

    explicit JobRegistry(QObject *parent = nullptr);
    ~JobRegistry() override;

    // `work` runs on a pool thread. `done` runs on this object's thread afterwards with the final
    // job JSON; use it to land results in the project. Whatever it returns is merged into the
    // job's result (ids of what it created, say).
    QString start(const QString &kind, const QString &target, Lane lane,
                  std::function<void(JobContext &)> work,
                  std::function<QJsonObject(const QJsonObject &job)> done = {});
    // Fire-and-forget work on a lane, with no job entry: nothing an agent polls or cancels by id
    // (a check on import, a preview frame), so a burst of it never pushes real jobs out of the
    // retained list. `work` posts its own result back; the destructor waits for it like any job.
    void run(Lane lane, std::function<void()> work);
    bool cancel(const QString &id);
    QJsonObject job(const QString &id) const;
    QJsonArray jobs() const;
    bool hasActive(const QString &kind, const QString &target) const;
    // Jobs queued or running, by kind.
    QHash<QString, int> activeCounts() const;

signals:
    void jobChanged(const QString &id);
    void jobFinished(const QString &id, bool ok);

private:
    struct Entry;
    QHash<QString, std::shared_ptr<Entry>> m_jobs;
    QStringList m_order;
    QThreadPool m_modelPool;
    QThreadPool m_networkPool;
    QThreadPool m_renderPool;
    QThreadPool m_analysisPool;

    QThreadPool &pool(Lane lane);
};
