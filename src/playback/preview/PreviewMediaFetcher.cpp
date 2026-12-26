#include "playback/preview/PreviewMediaFetcher.h"

#include "core/storage/StorageManager.h"
#include "engine/platform/AndroidUri.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>

namespace {

constexpr int kTransferTimeoutMs = 60'000;
constexpr qint64 kMaxCacheAgeDays = 14;

} // namespace

PreviewMediaFetcher *PreviewMediaFetcher::instance()
{
    static PreviewMediaFetcher *shared = [] {
        auto *fetcher = new PreviewMediaFetcher;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, QCoreApplication::instance(), [fetcher] {
            QThread *thread = fetcher->m_thread;
            // Aborts any transfer still running on the worker, then joins it.
            QMetaObject::invokeMethod(
                fetcher,
                [fetcher] {
                    const QList<quint64> tokens = fetcher->m_jobs.keys();
                    for (quint64 token : tokens)
                        fetcher->dropJob(token);
                    delete fetcher->m_network;
                    fetcher->m_network = nullptr;
                },
                Qt::BlockingQueuedConnection);
            thread->quit();
            thread->wait();
            fetcher->m_thread = nullptr;
            delete thread;
        });
        return fetcher;
    }();
    return shared;
}

PreviewMediaFetcher::PreviewMediaFetcher()
    : m_thread(new QThread)
{
    m_thread->setObjectName(QStringLiteral("PreviewMediaFetch"));
    moveToThread(m_thread);
    m_thread->start();
    QMetaObject::invokeMethod(this, [this] {
        m_network = new QNetworkAccessManager;
        trimCache();
    });
}

PreviewMediaFetcher::~PreviewMediaFetcher() = default;

QString PreviewMediaFetcher::cachePathFor(const QUrl &url)
{
    const QByteArray digest =
        QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha1).toHex();
    // The suffix is only a hint for FFmpeg's format probing.
    QString suffix = QFileInfo(url.path()).suffix().toLower();
    if (suffix.isEmpty() || suffix.size() > 5 || !suffix.at(0).isLetterOrNumber())
        suffix = QStringLiteral("bin");
    return drift::storage::dir(drift::storage::Location::PreviewMedia) + QLatin1Char('/') + QString::fromLatin1(digest) + QLatin1Char('.') + suffix;
}

quint64 PreviewMediaFetcher::fetch(const QUrl &url)
{
    const quint64 token = m_nextToken.fetch_add(1);
    QMetaObject::invokeMethod(this, [this, token, url] { start(token, url); }, Qt::QueuedConnection);
    return token;
}

void PreviewMediaFetcher::abort(quint64 token)
{
    QMetaObject::invokeMethod(this, [this, token] { dropJob(token); }, Qt::QueuedConnection);
}

void PreviewMediaFetcher::start(quint64 token, const QUrl &url)
{
    const QString finalPath = cachePathFor(url);
    if (QFileInfo(finalPath).size() > 0) {
        emit ready(token, finalPath);
        return;
    }
    if (!QDir().mkpath(drift::storage::dir(drift::storage::Location::PreviewMedia))) {
        emit failed(token, tr("Could not create the preview cache folder %1.").arg(drift::storage::dir(drift::storage::Location::PreviewMedia)));
        return;
    }

    if (AndroidUri::isContentUri(url)) {
        copyContentUri(token, url, finalPath);
        return;
    }

    Job job;
    job.finalPath = finalPath;
    job.partPath = finalPath + QStringLiteral(".part%1").arg(token);
    job.file = new QFile(job.partPath);
    if (!job.file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString message = tr("Could not write the preview cache file: %1").arg(job.file->errorString());
        delete job.file;
        emit failed(token, message);
        return;
    }

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kTransferTimeoutMs);
    job.reply = m_network->get(request);
    m_jobs.insert(token, job);

    connect(job.reply, &QNetworkReply::readyRead, this, [this, token] {
        Job &j = m_jobs[token];
        if (j.writeFailed)
            return;
        const QByteArray chunk = j.reply->readAll();
        if (j.file->write(chunk) != chunk.size()) {
            j.writeFailed = true;
            j.reply->abort();
        }
    });
    connect(job.reply, &QNetworkReply::finished, this, [this, token] { finish(token); });
}

void PreviewMediaFetcher::finish(quint64 token)
{
    auto it = m_jobs.find(token);
    if (it == m_jobs.end())
        return;

    Job job = it.value();
    m_jobs.erase(it);

    const QByteArray rest = job.reply->readAll();
    if (!job.writeFailed && !rest.isEmpty() && job.file->write(rest) != rest.size())
        job.writeFailed = true;
    job.file->close();

    QString message;
    if (job.writeFailed)
        message = tr("Could not write the preview cache file: %1").arg(job.file->errorString());
    else if (job.reply->error() != QNetworkReply::NoError)
        message = tr("Could not download the preview: %1").arg(job.reply->errorString());
    else if (QFileInfo(job.partPath).size() == 0)
        message = tr("The preview download was empty.");

    job.reply->deleteLater();
    delete job.file;

    if (!message.isEmpty()) {
        QFile::remove(job.partPath);
        emit failed(token, message);
        return;
    }
    // Another job for the same URL may have won the race; both files are complete, so either
    // one is fine.
    QFile::remove(job.finalPath);
    if (!QFile::rename(job.partPath, job.finalPath)) {
        QFile::remove(job.partPath);
        emit failed(token, tr("Could not store the preview in the cache."));
        return;
    }
    emit ready(token, job.finalPath);
}

void PreviewMediaFetcher::dropJob(quint64 token)
{
    auto it = m_jobs.find(token);
    if (it == m_jobs.end())
        return;

    Job job = it.value();
    m_jobs.erase(it);
    // Disconnect first: abort() emits finished() synchronously, and the job is already gone.
    job.reply->disconnect(this);
    job.reply->abort();
    job.reply->deleteLater();
    job.file->close();
    QFile::remove(job.partPath);
    delete job.file;
}

void PreviewMediaFetcher::copyContentUri(quint64 token, const QUrl &url, const QString &finalPath)
{
    const std::unique_ptr<QFile> in = AndroidUri::openForRead(url);
    if (!in) {
        emit failed(token, tr("Could not open the preview file."));
        return;
    }
    const QString partPath = finalPath + QStringLiteral(".part%1").arg(token);
    QFile out(partPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(token, tr("Could not write the preview cache file: %1").arg(out.errorString()));
        return;
    }
    constexpr qint64 kChunk = 1 << 20;
    bool ok = true;
    while (ok && !in->atEnd()) {
        const QByteArray chunk = in->read(kChunk);
        ok = !chunk.isEmpty() && out.write(chunk) == chunk.size();
    }
    out.close();
    if (!ok || QFileInfo(partPath).size() == 0 || !(QFile::remove(finalPath), QFile::rename(partPath, finalPath))) {
        QFile::remove(partPath);
        emit failed(token, tr("Could not read the preview file."));
        return;
    }
    emit ready(token, finalPath);
}

// A preview is cheap to fetch again, so the cache is only kept for the stretch in which the same
// result is likely to be looked at twice.
void PreviewMediaFetcher::trimCache()
{
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-kMaxCacheAgeDays);
    const QString folder = drift::storage::dir(drift::storage::Location::PreviewMedia);
    if (folder.isEmpty())
        return;
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files);
    for (const QFileInfo &info : files) {
        if (info.lastModified() < cutoff)
            QFile::remove(info.absoluteFilePath());
    }
}

#include "moc_PreviewMediaFetcher.cpp"
