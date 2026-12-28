#include "app/mcp/tools/McpWorkspace.h"

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/jobs/JobRegistry.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/tools/McpCatalog.h"
#include "core/storage/StorageManager.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QMimeDatabase>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>

namespace drift::mcp::workspace {
namespace {

constexpr int kMaxEntries = 1000;
constexpr int kMaxNameLength = 200;

bool inside(const QString &rootDir, const QString &canonical)
{
    if (canonical == rootDir)
        return true;
    const QString prefix = rootDir.endsWith(QLatin1Char('/')) ? rootDir : rootDir + QLatin1Char('/');
    return canonical.startsWith(prefix);
}

// The last path segment of `raw` with nothing a file system or a shell would trip on: folders in a
// name (a Content-Disposition of "../../x") must not place the file anywhere but downloads/.
QString sanitizeFileName(const QString &raw)
{
    const QString last = QString(raw).replace(QLatin1Char('\\'), QLatin1Char('/')).section(QLatin1Char('/'), -1);
    QString out;
    out.reserve(last.size());
    for (const QChar c : last) {
        const bool bad = c.category() == QChar::Other_Control || QStringLiteral("<>:\"|?*").contains(c);
        out += bad ? QLatin1Char('_') : c;
    }
    out = out.trimmed();
    // A leading dot hides the file (and "." or ".." are not names at all).
    while (out.startsWith(QLatin1Char('.')))
        out.remove(0, 1);
    if (out.size() > kMaxNameLength) {
        const QString suffix = QFileInfo(out).suffix();
        const int keep = suffix.size() < 16 ? int(suffix.size()) + 1 : 0;
        out = out.left(kMaxNameLength - keep) + (keep > 0 ? out.right(keep) : QString());
    }
    return out.trimmed();
}

// RFC 6266: filename* (RFC 5987, percent-encoded, UTF-8 assumed) wins over a plain filename.
QString contentDispositionName(const QByteArray &header)
{
    static const QRegularExpression extended(QStringLiteral(R"(filename\*\s*=\s*[^']*'[^']*'([^;]+))"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression plain(QStringLiteral(R"re(filename\s*=\s*(?:"([^"]*)"|([^;]+)))re"),
                                          QRegularExpression::CaseInsensitiveOption);
    const QString value = QString::fromLatin1(header);
    if (const QRegularExpressionMatch m = extended.match(value); m.hasMatch())
        return QUrl::fromPercentEncoding(m.captured(1).trimmed().toLatin1());
    if (const QRegularExpressionMatch m = plain.match(value); m.hasMatch())
        return m.captured(1).isEmpty() ? m.captured(2).trimmed() : m.captured(1);
    return {};
}

// Runs on a JobRegistry pool thread: the blocking event loop here is that thread's, never the GUI's.
void download(JobContext &ctx, const QUrl &url, const QString &dir, const QString &requestedName)
{
    ctx.progress(0.0, QStringLiteral("Connecting…"));
    // Hidden, and unique per job: two downloads of the same name never share a .part file, and
    // list_files does not show one half written.
    const QString partPath = QDir(dir).filePath(
        QStringLiteral(".import-%1.part").arg(QUuid::createUuid().toString(QUuid::Id128).left(12)));
    QFile part(partPath);
    if (!part.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return ctx.fail(QStringLiteral("io_error"), QStringLiteral("Cannot write in %1").arg(dir));

    QNetworkAccessManager nam;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    // A server that stops sending fails the job instead of holding the network lane forever.
    request.setTransferTimeout(60000);
    QNetworkReply *reply = nam.get(request);

    QEventLoop loop;
    bool writeFailed = false;
    const auto okStatus = [&] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        return status == 0 || (status >= 200 && status < 300);
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        const QByteArray chunk = reply->readAll();
        // An error page is not the file.
        if (!okStatus() || writeFailed)
            return;
        if (part.write(chunk) != chunk.size()) {
            writeFailed = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 received, qint64 total) {
        if (total > 0)
            ctx.progress(double(received) / double(total), QStringLiteral("Downloading…"));
        else
            ctx.progress(0.0, QStringLiteral("Downloading… %1 MB").arg(double(received) / 1e6, 0, 'f', 1));
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    // cancel_job only sets a flag the work has to look at; same polling as CloudProviders::run.
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (ctx.cancelled())
            reply->abort();
    });
    poll.start(200);
    loop.exec();
    poll.stop();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray tail = reply->readAll();
    if (okStatus() && !writeFailed && part.write(tail) != tail.size())
        writeFailed = true;
    if (!part.flush())
        writeFailed = true;
    part.close();

    const auto fail = [&](const char *code, const QString &message) {
        QFile::remove(partPath);
        ctx.fail(QString::fromLatin1(code), message);
    };
    if (ctx.cancelled()) {
        QFile::remove(partPath);
        return; // JobRegistry reports it as cancelled
    }
    if (writeFailed)
        return fail("io_error", QStringLiteral("Could not write %1").arg(partPath));
    if (status != 0 && (status < 200 || status >= 300))
        return fail("http_error", QStringLiteral("HTTP %1 from %2").arg(status).arg(reply->url().toString()));
    if (reply->error() != QNetworkReply::NoError)
        return fail("network", reply->errorString());

    QString name = sanitizeFileName(requestedName);
    if (name.isEmpty())
        name = sanitizeFileName(contentDispositionName(reply->rawHeader("Content-Disposition")));
    if (name.isEmpty())
        name = sanitizeFileName(reply->url().fileName()); // after redirects
    if (name.isEmpty())
        name = QStringLiteral("download");
    if (QFileInfo(name).suffix().isEmpty()) {
        // The bin picks a decoder by extension as much as by content.
        const QString type =
            reply->header(QNetworkRequest::ContentTypeHeader).toString().section(QLatin1Char(';'), 0, 0).trimmed();
        const QString suffix = type.isEmpty() ? QString() : QMimeDatabase().mimeTypeForName(type).preferredSuffix();
        if (!suffix.isEmpty())
            name += QLatin1Char('.') + suffix;
    }

    // QFile::rename never replaces an existing file, so a name taken meanwhile just moves on to the
    // next suffix.
    const QFileInfo nameInfo(name);
    const QString stem = nameInfo.completeBaseName();
    const QString dotSuffix = nameInfo.suffix().isEmpty() ? QString() : QLatin1Char('.') + nameInfo.suffix();
    QString saved;
    for (int n = 1; n < 1000 && saved.isEmpty(); ++n) {
        const QString candidate =
            QDir(dir).filePath(n == 1 ? name : QStringLiteral("%1-%2%3").arg(stem).arg(n).arg(dotSuffix));
        const QFileInfo existing(candidate);
        if (existing.exists() || existing.isSymLink())
            continue;
        if (QFile::rename(partPath, candidate))
            saved = candidate;
    }
    if (saved.isEmpty())
        return fail("io_error", QStringLiteral("Could not name the download %1 in %2").arg(name, dir));

    QJsonObject result{
        {QStringLiteral("path"), saved},
        {QStringLiteral("name"), QFileInfo(saved).fileName()},
        {QStringLiteral("bytes"), double(QFileInfo(saved).size())},
    };
    if (const QString served = fileUrl(saved); !served.isEmpty())
        result.insert(QStringLiteral("url"), served);
    ctx.succeed(result);
}

} // namespace

QString root()
{
    // Nothing in Drift changes the working directory, so the first read is the one at startup.
    static const QString startDir = QDir::currentPath();
    const QString env = qEnvironmentVariable("DRIFT_WORKSPACE");
    return QFileInfo(env.isEmpty() ? startDir : env).canonicalFilePath();
}

QJsonObject listFiles(const QString &dir, const QString &glob)
{
    const QString base = root();
    if (base.isEmpty())
        return err("not_found", QStringLiteral("The workspace folder does not exist"));
    QString wanted = dir.trimmed();
    if (wanted.startsWith(QLatin1String("file://")))
        wanted = QUrl(wanted).toLocalFile();
    wanted = QDir::fromNativeSeparators(wanted);
    // Refused outright rather than resolved: a path that climbs out of the workspace is a mistake to
    // name even when it happens to come back in.
    if (wanted.split(QLatin1Char('/')).contains(QStringLiteral("..")))
        return err("bad_args", QStringLiteral("dir must not contain .."));
    if (glob.contains(QLatin1Char('/')) || glob.contains(QLatin1Char('\\')))
        return err("bad_args", QStringLiteral("glob matches names in one folder; put the folder in dir"));

    const QFileInfo info(QDir::isAbsolutePath(wanted) ? wanted : QDir(base).filePath(wanted));
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty())
        return err("not_found", QStringLiteral("No folder %1 in the workspace").arg(dir));
    // Also catches a symlinked folder that resolves outside.
    if (!inside(base, canonical))
        return err("bad_args", QStringLiteral("%1 is outside the workspace").arg(dir));
    if (!QFileInfo(canonical).isDir())
        return err("bad_args", QStringLiteral("%1 is not a folder").arg(dir));

    QDir folder(canonical);
    if (!glob.trimmed().isEmpty())
        folder.setNameFilters({glob.trimmed()});
    // AllDirs keeps folders listed whatever the glob, so the agent can still walk down.
    const QFileInfoList found = folder.entryInfoList(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot,
                                                     QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    QJsonArray entries;
    bool truncated = false;
    for (const QFileInfo &entry : found) {
        // A link out of the workspace is not listed: its size and type would describe the outside.
        if (entry.isSymLink()) {
            const QString target = entry.canonicalFilePath();
            if (target.isEmpty() || !inside(base, target))
                continue;
        }
        if (entries.size() >= kMaxEntries) {
            truncated = true;
            break;
        }
        QJsonObject row{
            {QStringLiteral("name"), entry.fileName()},
            {QStringLiteral("path"), entry.absoluteFilePath()},
            {QStringLiteral("isDir"), entry.isDir()},
            {QStringLiteral("mtime"), entry.lastModified().toUTC().toString(Qt::ISODate)},
        };
        if (!entry.isDir())
            row.insert(QStringLiteral("size"), double(entry.size()));
        entries.append(row);
    }

    const QString relative = QDir(base).relativeFilePath(canonical);
    QJsonObject result{
        {QStringLiteral("root"), base},
        {QStringLiteral("dir"), relative == QLatin1String(".") ? QString() : relative},
        {QStringLiteral("entries"), entries},
    };
    if (truncated)
        result.insert(QStringLiteral("truncated"), true);
    return ok(result);
}

QJsonObject importUrl(AppController *controller, const QString &url, const QString &name, const QString &dir,
                      bool import)
{
    const QUrl parsed(url.trimmed(), QUrl::StrictMode);
    const QString scheme = parsed.scheme().toLower();
    if (!parsed.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        || parsed.host().isEmpty())
        return err("bad_args", QStringLiteral("url must be an http:// or https:// URL"));

    QString wanted = dir;
    if (wanted.startsWith(QLatin1String("file://")))
        wanted = QUrl(wanted).toLocalFile();
    wanted = QDir::fromNativeSeparators(wanted);
    const bool confined = headlessOps();
    const QString base = confined ? root() : drift::storage::dir(drift::storage::Location::AppDataRoot);
    if (base.isEmpty())
        return err("not_found", QStringLiteral("The workspace folder does not exist"));
    if (!confined && !wanted.isEmpty() && !QDir::isAbsolutePath(wanted))
        return err("bad_args", QStringLiteral("dir must be an absolute folder"));
    if (confined && wanted.split(QLatin1Char('/')).contains(QStringLiteral("..")))
        return err("bad_args", QStringLiteral("dir must not contain .."));
    const QString downloads =
        wanted.isEmpty() ? QDir(base).filePath(QStringLiteral("downloads")) : QDir(base).filePath(wanted);
    if (!QDir().mkpath(downloads))
        return err("io_error", QStringLiteral("Cannot create %1").arg(downloads));
    // The folder may itself be a symlink someone left pointing elsewhere.
    const QString target = QFileInfo(downloads).canonicalFilePath();
    if (target.isEmpty() || (confined && !inside(base, target)))
        return err("bad_args", QStringLiteral("%1 leads outside the workspace").arg(downloads));

    const QPointer<AppController> app(controller);
    const QString id = controller->jobRegistry()->start(
        QStringLiteral("import_url"), parsed.toString(), JobRegistry::Lane::Network,
        [parsed, target, name](JobContext &ctx) { download(ctx, parsed, target, name); },
        [app, import](const QJsonObject &job) -> QJsonObject {
            if (!app || !import || !job.value(QStringLiteral("ok")).toBool())
                return {};
            AssetLibrary *lib = app->assetLibrary();
            if (!lib)
                return {};
            // import_media's path into the bin; the probe runs on as it does there.
            const QString path = job.value(QStringLiteral("result")).toObject().value(QStringLiteral("path")).toString();
            return {{QStringLiteral("assets"), QJsonArray::fromStringList(lib->importLocalPaths({path}))}};
        });
    return ok({{QStringLiteral("job_id"), id}});
}

QString fileUrl(const QString &path)
{
    QString base = qEnvironmentVariable("DRIFT_FILES_URL");
    const QString rootDir = root();
    if (base.isEmpty() || path.isEmpty() || rootDir.isEmpty())
        return {};
    // The folder rather than the file: an export started with wait:false has not written it yet.
    const QFileInfo info(path);
    const QString folder = QFileInfo(info.absolutePath()).canonicalFilePath();
    if (folder.isEmpty() || info.fileName().isEmpty() || !inside(rootDir, folder))
        return {};
    const QString relative = QDir(rootDir).relativeFilePath(QDir(folder).filePath(info.fileName()));
    QStringList segments;
    for (const QString &segment : relative.split(QLatin1Char('/'), Qt::SkipEmptyParts))
        segments.append(QString::fromLatin1(QUrl::toPercentEncoding(segment)));
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    return base + QLatin1Char('/') + segments.join(QLatin1Char('/'));
}

} // namespace drift::mcp::workspace
