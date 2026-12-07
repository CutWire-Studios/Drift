#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>

// What a finished job produced, as its producer reports it: a stock or sfx file (path, assetId,
// destinationDir), a community install (kind, itemId, id) or an addon (addonId). Empty strings mean
// absent, except destinationDir, which `hasDestinationDir` keeps present even when empty.
struct DownloadResult
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString assetId MEMBER assetId FINAL)
    Q_PROPERTY(QString destinationDir MEMBER destinationDir FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString itemId MEMBER itemId FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString addonId MEMBER addonId FINAL)
public:
    QString path;
    QString assetId;
    QString destinationDir;
    QString kind;
    QString itemId;
    QString id;
    QString addonId;
    bool hasDestinationDir = false;
    bool isEmpty() const { return *this == DownloadResult{}; }
    bool operator==(const DownloadResult &) const = default;
};

// One row of the download list as QML and MCP read it: the job's state plus what the center derives
// from it (speed, the running and finished flags, the result's path and ids). Plain data, built by
// DownloadCenter; the filePath, assetId and destinationDir fields are QVariant so an absent value
// stays null in JSON.
struct DownloadJob
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString itemId MEMBER itemId FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString mediaKind MEMBER mediaKind FINAL)
    Q_PROPERTY(QString status MEMBER status FINAL)
    Q_PROPERTY(QString phase MEMBER phase FINAL)
    Q_PROPERTY(double progress MEMBER progress FINAL)
    Q_PROPERTY(qint64 bytesReceived MEMBER bytesReceived FINAL)
    Q_PROPERTY(qint64 bytesTotal MEMBER bytesTotal FINAL)
    Q_PROPERTY(double speed MEMBER speed FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString errorMessage MEMBER errorMessage FINAL)
    Q_PROPERTY(QString errorCode MEMBER errorCode FINAL)
    Q_PROPERTY(bool retryable MEMBER retryable FINAL)
    Q_PROPERTY(bool cancellable MEMBER cancellable FINAL)
    Q_PROPERTY(bool running MEMBER running FINAL)
    Q_PROPERTY(bool finished MEMBER finished FINAL)
    Q_PROPERTY(QDateTime startedAt MEMBER startedAt FINAL)
    Q_PROPERTY(QDateTime finishedAt MEMBER finishedAt FINAL)
    Q_PROPERTY(DownloadResult result MEMBER result FINAL)
    Q_PROPERTY(QVariant filePath MEMBER filePath FINAL)
    Q_PROPERTY(QVariant assetId MEMBER assetId FINAL)
    Q_PROPERTY(QVariant destinationDir MEMBER destinationDir FINAL)
public:
    QString id;
    QString itemId;
    QString kind;
    QString title;
    QString mediaKind;
    QString status;
    QString phase;
    double progress = 0;
    qint64 bytesReceived = 0;
    qint64 bytesTotal = 0;
    double speed = 0;
    QString error;
    QString errorMessage;
    QString errorCode;
    bool retryable = false;
    bool cancellable = false;
    bool running = false;
    bool finished = false;
    QDateTime startedAt;
    QDateTime finishedAt;
    DownloadResult result;
    QVariant filePath;
    QVariant assetId;
    QVariant destinationDir;
    bool operator==(const DownloadJob &) const = default;
};

// Every download the app runs, in one list: stock, community and Drift asset installs, app
// updates and addon packages. Producers own the transfer and push their state in with
// upsert(); the center owns presentation (newest first, speed, counts) and routes cancel and
// retry back to whoever registered for the job's kind.
class DownloadCenter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QList<DownloadJob> jobs READ jobs NOTIFY jobsChanged FINAL)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY jobsChanged FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY jobsChanged FINAL)

public:
    // kind: stock | update | community | drift-asset | sfx | addon
    // status: waiting | queued | processing | downloading | importing | installing | done |
    //         failed | cancelled
    struct Job
    {
        QString id;
        QString kind;
        QString title;
        QString mediaKind;
        QString status;
        QString phase;
        double progress = 0;
        qint64 bytesReceived = 0;
        qint64 bytesTotal = 0;
        QString error;
        QString errorCode;
        bool retryable = false;
        bool cancellable = false;
        DownloadResult result;
        QDateTime startedAt;
        QDateTime finishedAt;
    };

    using Handler = std::function<void(const QString &id)>;

    explicit DownloadCenter(QObject *parent = nullptr);

    static DownloadCenter *instance();

    QList<DownloadJob> jobs() const;
    int activeCount() const;
    int revision() const { return m_revision; }

    static bool isFinished(const QString &status);

    // Adds the job or replaces its state. A new id emits jobStarted; moving into done, failed
    // or cancelled emits jobFinished; moving out of one (a retry) restarts the clock. Speed is
    // sampled here from bytesReceived, so producers never compute it.
    void upsert(const Job &job);
    bool contains(const QString &id) const { return m_jobs.contains(id); }
    Job job(const QString &id) const;
    // The row for this id, or one with an empty id when there is no such job.
    Q_INVOKABLE DownloadJob jobView(const QString &id) const;
    void registerHandler(const QString &kind, Handler cancel, Handler retry);

    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void retry(const QString &id);
    // Forgets finished, failed and cancelled jobs. Running ones stay.
    Q_INVOKABLE void clearFinished();

signals:
    void jobStarted(const QString &id);
    void jobFinished(const QString &id);
    void jobsChanged();

private:
    struct Entry
    {
        Job job;
        double speed = 0;
        QElapsedTimer sampleClock;
        qint64 sampleBytes = 0;
    };

    static DownloadJob toView(const Entry &entry);
    void bump();

    QHash<QString, Entry> m_jobs;
    QStringList m_order;
    struct Handlers
    {
        Handler cancel;
        Handler retry;
    };
    QHash<QString, Handlers> m_handlers;
    QElapsedTimer m_lastEmit;
    int m_revision = 0;
};
