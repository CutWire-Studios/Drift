#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QUrl>

#include <atomic>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QThread;

// Turns a source URL into a local file the decoder can open: http(s) is downloaded, a content://
// URI (Android) is copied, and the result lands in <cache>/preview-media/. Not every FFmpeg build
// has TLS, and Qt Network already carries the platform's trust store and proxy settings, so the
// transfer goes through it rather than through libavformat.
//
// One shared worker thread owns the network manager and does all file writing, so neither
// blocks the GUI thread. Jobs are addressed by the token fetch() returns.
class PreviewMediaFetcher : public QObject
{
    Q_OBJECT

public:
    static PreviewMediaFetcher *instance();
    ~PreviewMediaFetcher() override;

    // Thread-safe. The token is unique for the process.
    quint64 fetch(const QUrl &url);
    void abort(quint64 token);

    // The cache file a URL maps to. Pure string work.
    static QString cachePathFor(const QUrl &url);

signals:
    void ready(quint64 token, const QString &path);
    void failed(quint64 token, const QString &message);

private:
    struct Job
    {
        QNetworkReply *reply = nullptr;
        QFile *file = nullptr;
        QString finalPath;
        QString partPath;
        bool writeFailed = false;
    };

    PreviewMediaFetcher();

    void start(quint64 token, const QUrl &url);
    void copyContentUri(quint64 token, const QUrl &url, const QString &finalPath);
    void finish(quint64 token);
    void dropJob(quint64 token);
    void trimCache();

    QThread *m_thread = nullptr;
    QNetworkAccessManager *m_network = nullptr; // worker thread only
    QHash<quint64, Job> m_jobs;                 // worker thread only
    std::atomic<quint64> m_nextToken{1};
};
