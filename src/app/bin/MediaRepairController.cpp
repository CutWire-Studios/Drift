#include "app/bin/MediaRepairController.h"

#include "app/bin/AssetLibrary.h"
#include "app/bin/MediaRepairFileModel.h"
#include "app/bin/MediaRepairFrameStore.h"
#include "app/editor/AppController.h"
#include "app/jobs/JobRegistry.h"
#include "core/project/Project.h"
#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/QuickHealth.h"
#include "engine/repair/RepairExport.h"
#include "engine/repair/RepairScan.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QMetaObject>
#include <QPointer>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <array>

using namespace drift::repair;

namespace {

constexpr int kKindCount = int(SpanKind::Unmapped) + 1;
constexpr int kHealthCount = int(SpanHealth::Error) + 1;

QString healthText(const QuickHealth &health, bool known)
{
    if (!known)
        return {};
    switch (health.state) {
    case QuickHealth::State::Ok:
        return QStringLiteral("ok");
    case QuickHealth::State::Damaged:
        return QStringLiteral("damaged");
    case QuickHealth::State::Unknown:
        break;
    }
    return {};
}

// A path, or a local file URL in string form (what QML file dialogs hand over).
QString localPathOf(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:")))
        return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

MediaRepairSpan spanView(const Span &span)
{
    MediaRepairSpan view;
    view.valid = true;
    view.offset = double(span.offset);
    view.size = double(span.size);
    view.kind = QString::fromLatin1(spanKindName(span.kind));
    view.health = QString::fromLatin1(spanHealthName(span.health));
    view.frame = span.frame;
    view.gop = span.gop;
    view.ptsSeconds = span.ptsUs == INT64_MIN ? -1.0 : double(span.ptsUs) / 1e6;
    view.track = span.track;
    view.box = span.kind == SpanKind::Box ? fourccText(span.fourcc) : QString();
    view.partial = (span.flags & SpanFlag::Partial) != 0;
    view.pastEof = (span.flags & SpanFlag::PastEof) != 0;
    return view;
}

bool isVideoSpan(SpanKind kind)
{
    return kind == SpanKind::VideoKey || kind == SpanKind::VideoP || kind == SpanKind::VideoB
        || kind == SpanKind::CarvedKey || kind == SpanKind::CarvedFrame;
}

// `base` + suffix, numbered until nothing on disk has the name.
QString freeName(const QString &dir, const QString &base, const QString &suffix)
{
    QString candidate = QDir(dir).filePath(base + suffix);
    for (int n = 2; QFileInfo::exists(candidate); ++n)
        candidate = QDir(dir).filePath(QStringLiteral("%1_%2%3").arg(base).arg(n).arg(suffix));
    return candidate;
}

} // namespace

MediaRepairController::MediaRepairController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
    , m_files(new MediaRepairFileModel(this))
{
}

MediaRepairController::~MediaRepairController()
{
    for (const MediaRepairFileModel::Entry &e : m_files->entries()) {
        if (e.cancel)
            e.cancel->store(true);
    }
    if (m_operationCancel)
        m_operationCancel->store(true);
}

bool MediaRepairController::scanning() const
{
    return m_scanning;
}

QStringList MediaRepairController::kindNames() const
{
    QStringList names;
    for (int i = 0; i < kKindCount; ++i)
        names.append(QString::fromLatin1(spanKindName(SpanKind(i))));
    return names;
}

QStringList MediaRepairController::healthNames() const
{
    QStringList names;
    for (int i = 0; i < kHealthCount; ++i)
        names.append(QString::fromLatin1(spanHealthName(SpanHealth(i))));
    return names;
}

void MediaRepairController::fail(const QString &message)
{
    m_lastError = message;
    emit lastErrorChanged();
    m_app->setLastMessage(message, QStringLiteral("error"));
}

void MediaRepairController::clearError()
{
    if (m_lastError.isEmpty())
        return;
    m_lastError.clear();
    emit lastErrorChanged();
}

QString MediaRepairController::resolveFileId(const QString &fileId) const
{
    return fileId.isEmpty() ? m_currentFileId : fileId;
}

// A row changed: its model roles, the current-file report, and the any-scan-running flag.
void MediaRepairController::notifyFile(const QString &fileId)
{
    m_files->touch(fileId);
    if (fileId == m_currentFileId) {
        emit reportChanged();
        emit selectionChanged();
    }
    const bool any = std::any_of(m_files->entries().cbegin(), m_files->entries().cend(),
                                 [](const MediaRepairFileModel::Entry &e) {
                                     return e.state == QLatin1String("scanning");
                                 });
    if (any != m_scanning) {
        m_scanning = any;
        emit scanningChanged();
    }
}

// ---- File list ------------------------------------------------------------------------

QString MediaRepairController::addEntry(const QString &rawPath, const QString &name, const QString &assetId)
{
    if (rawPath.isEmpty()) {
        fail(tr("Choose a video file to check."));
        return {};
    }
    const QFileInfo info(rawPath);
    const QString path = info.absoluteFilePath();
    if (const int existing = m_files->indexOfPath(path); existing >= 0) {
        MediaRepairFileModel::Entry *e = m_files->entry(m_files->entries().at(existing).id);
        if (e->assetId.isEmpty() && !assetId.isEmpty()) {
            e->assetId = assetId;
            m_files->touch(e->id, {MediaRepairFileModel::AssetIdRole});
        }
        return e->id;
    }
    if (!info.exists()) {
        fail(tr("%1 is missing from disk.").arg(QDir::toNativeSeparators(path)));
        return {};
    }
    if (!info.isFile() || !info.isReadable()) {
        fail(tr("%1 can't be read.").arg(QDir::toNativeSeparators(path)));
        return {};
    }

    MediaRepairFileModel::Entry entry;
    entry.id = QUuid::createUuid().toString(QUuid::Id128).left(12);
    entry.path = path;
    entry.name = name.isEmpty() ? info.fileName() : name;
    entry.assetId = assetId;
    m_files->append(entry);
    clearError();

    // The quick check fills the list's health column before anyone scans.
    const QString id = entry.id;
    QPointer<MediaRepairController> self(this);
    m_app->jobRegistry()->run(JobRegistry::Lane::Analysis, [self, id, path]() {
        const QuickHealth health = quickHealthCheck(path);
        QMetaObject::invokeMethod(
            self.data(),
            [self, id, health]() {
                if (!self)
                    return;
                MediaRepairFileModel::Entry *e = self->m_files->entry(id);
                if (!e)
                    return;
                e->health = health;
                e->healthKnown = true;
                self->notifyFile(id);
            },
            Qt::QueuedConnection);
    });

    if (m_currentFileId.isEmpty())
        setCurrentFile(id);
    return id;
}

QStringList MediaRepairController::addFiles(const QList<QUrl> &urls)
{
    QStringList ids;
    for (const QUrl &url : urls) {
        if (!url.isLocalFile() && !url.scheme().isEmpty()) {
            // A content:// document has no path FFmpeg or the scanner could open; on Android the
            // workspace works on bin assets, whose files were copied in at import.
            fail(tr("%1 is not a local file.").arg(url.toDisplayString()));
            continue;
        }
        const QString id = addEntry(url.isLocalFile() ? url.toLocalFile() : url.toString(), {}, {});
        if (!id.isEmpty())
            ids.append(id);
    }
    return ids;
}

QString MediaRepairController::addPath(const QString &pathOrUrl)
{
    return addEntry(localPathOf(pathOrUrl), {}, {});
}

QStringList MediaRepairController::addAssets(const QStringList &assetIds)
{
    QStringList ids;
    AssetLibrary *library = m_app->assetLibrary();
    drift::Project *project = library ? library->project() : nullptr;
    for (const QString &assetId : assetIds) {
        const drift::MediaAsset *asset = project ? project->asset(assetId) : nullptr;
        if (!asset) {
            fail(tr("That media is no longer in the bin."));
            continue;
        }
        if (asset->kind != drift::MediaKind::Video) {
            fail(tr("%1 is not a video.").arg(asset->name));
            continue;
        }
        const QString id = addEntry(asset->path, asset->name, assetId);
        if (!id.isEmpty())
            ids.append(id);
    }
    return ids;
}

QString MediaRepairController::openAsset(const QString &assetId)
{
    const QStringList ids = addAssets({assetId});
    if (ids.isEmpty())
        return {};
    setCurrentFile(ids.first());
    const MediaRepairFileModel::Entry *e = m_files->entry(ids.first());
    if (e && !e->report && e->state != QLatin1String("scanning"))
        scan(e->id);
    return ids.first();
}

QString MediaRepairController::openPath(const QString &pathOrUrl)
{
    const QString id = addPath(pathOrUrl);
    if (id.isEmpty())
        return {};
    setCurrentFile(id);
    const MediaRepairFileModel::Entry *e = m_files->entry(id);
    if (e && !e->report && e->state != QLatin1String("scanning"))
        scan(id);
    return id;
}

void MediaRepairController::removeFile(const QString &fileId)
{
    if (!m_files->entry(fileId))
        return;
    cancelScan(fileId);
    m_files->remove(fileId);
    if (fileId == m_currentFileId) {
        const QList<MediaRepairFileModel::Entry> &rest = m_files->entries();
        setCurrentFile(rest.isEmpty() ? QString() : rest.first().id);
    }
    notifyFile(QString());
}

void MediaRepairController::clearFiles()
{
    QStringList ids;
    for (const MediaRepairFileModel::Entry &e : m_files->entries())
        ids.append(e.id);
    for (const QString &id : std::as_const(ids)) {
        cancelScan(id);
        m_files->remove(id);
    }
    setCurrentFile(QString());
    notifyFile(QString());
}

void MediaRepairController::setCurrentFile(const QString &fileId)
{
    const QString id = fileId.isEmpty() || m_files->entry(fileId) ? fileId : QString();
    if (id == m_currentFileId)
        return;
    m_currentFileId = id;
    m_files->setCurrent(id);
    m_layoutChoice = -1;
    m_selectedOffset = -1;
    resetPreview();
    emit currentChanged();
    emit reportChanged();
    emit selectionChanged();
}

// ---- Reference clip -------------------------------------------------------------------

bool MediaRepairController::setReferencePath(const QString &fileId, const QString &pathOrUrl)
{
    MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    if (!e) {
        fail(tr("That file is not in the Media Repair list."));
        return false;
    }
    QString path;
    if (!pathOrUrl.isEmpty()) {
        const QFileInfo info(localPathOf(pathOrUrl));
        if (!info.isFile() || !info.isReadable()) {
            fail(tr("The reference clip %1 can't be read.").arg(QDir::toNativeSeparators(info.filePath())));
            return false;
        }
        path = info.absoluteFilePath();
        if (path == e->path) {
            fail(tr("A file can't be its own reference clip."));
            return false;
        }
    }
    clearError();
    if (e->referencePath == path)
        return true;
    e->referencePath = path;
    notifyFile(e->id);
    return true;
}

bool MediaRepairController::setReferenceAsset(const QString &fileId, const QString &assetId)
{
    if (assetId.isEmpty())
        return setReferencePath(fileId, QString());
    AssetLibrary *library = m_app->assetLibrary();
    const drift::MediaAsset *asset = library && library->project() ? library->project()->asset(assetId) : nullptr;
    if (!asset || asset->kind != drift::MediaKind::Video) {
        fail(tr("Choose a video from the bin as the reference clip."));
        return false;
    }
    return setReferencePath(fileId, asset->path);
}

// ---- Scanning -------------------------------------------------------------------------

QString MediaRepairController::scan(const QString &fileId)
{
    MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    if (!e) {
        fail(tr("That file is not in the Media Repair list."));
        return {};
    }
    if (e->state == QLatin1String("scanning"))
        return e->scanJobId;
    if (!QFileInfo::exists(e->path)) {
        e->state = QStringLiteral("failed");
        e->error = tr("%1 is missing from disk.").arg(QDir::toNativeSeparators(e->path));
        notifyFile(e->id);
        fail(e->error);
        return {};
    }
    clearError();

    auto cancel = std::make_shared<std::atomic<bool>>(false);
    e->cancel = cancel;
    e->state = QStringLiteral("scanning");
    e->progress = 0.0;
    e->phase = tr("Waiting…");
    e->error.clear();
    if (e->id == m_currentFileId)
        resetPreview();

    ScanOptions options;
    options.referencePath = e->referencePath;
    const QString id = e->id;
    const QString path = e->path;
    auto result = std::make_shared<std::shared_ptr<const FileReport>>();
    QPointer<MediaRepairController> self(this);

    e->scanJobId = m_app->jobRegistry()->start(
        QStringLiteral("repair_scan"), id, JobRegistry::Lane::Analysis,
        [self, id, path, options, cancel, result](JobContext &ctx) {
            int lastPermille = -1;
            ScanCallbacks callbacks;
            callbacks.progress = [&](double fraction, const QString &phase) {
                // cancel_job reaches the registry's flag; the scanner polls this one.
                if (ctx.cancelled())
                    cancel->store(true);
                ctx.progress(fraction, phase);
                const int permille = int(fraction * 1000);
                if (permille == lastPermille)
                    return;
                lastPermille = permille;
                QMetaObject::invokeMethod(
                    self.data(),
                    [self, id, fraction, phase]() {
                        if (self)
                            self->onScanProgress(id, fraction, phase);
                    },
                    Qt::QueuedConnection);
            };
            callbacks.partial = [&](std::shared_ptr<const FileReport> report) {
                QMetaObject::invokeMethod(
                    self.data(),
                    [self, id, report]() {
                        if (self)
                            self->onScanReport(id, report);
                    },
                    Qt::QueuedConnection);
            };
            *result = scanFile(path, options, cancel.get(), callbacks);
            if (ctx.cancelled() || cancel->load())
                return;
            if (!*result)
                return ctx.fail(QStringLiteral("scan_failed"), QObject::tr("The file could not be scanned."));
            ctx.succeed({{QStringLiteral("file"), id},
                         {QStringLiteral("verdict"), QString::fromLatin1(verdictName((*result)->verdict))}});
        },
        [this, id, result](const QJsonObject &job) {
            finishScan(id, job, *result);
            return QJsonObject{};
        });
    notifyFile(id);
    return e->scanJobId;
}

void MediaRepairController::scanAll()
{
    QStringList ids;
    for (const MediaRepairFileModel::Entry &e : m_files->entries()) {
        if (e.state != QLatin1String("scanning") && e.state != QLatin1String("done"))
            ids.append(e.id);
    }
    for (const QString &id : std::as_const(ids))
        scan(id);
}

void MediaRepairController::cancelScan(const QString &fileId)
{
    MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    if (!e || e->state != QLatin1String("scanning"))
        return;
    if (e->cancel)
        e->cancel->store(true);
    m_app->jobRegistry()->cancel(e->scanJobId);
}

void MediaRepairController::onScanProgress(const QString &fileId, double fraction, const QString &phase)
{
    MediaRepairFileModel::Entry *e = m_files->entry(fileId);
    if (!e || e->state != QLatin1String("scanning"))
        return;
    e->progress = fraction;
    if (!phase.isEmpty())
        e->phase = phase;
    m_files->touch(fileId, {MediaRepairFileModel::ProgressRole, MediaRepairFileModel::PhaseRole});
    if (fileId == m_currentFileId)
        emit reportChanged();
}

void MediaRepairController::onScanReport(const QString &fileId, std::shared_ptr<const FileReport> report)
{
    MediaRepairFileModel::Entry *e = m_files->entry(fileId);
    if (!e || !report || e->state != QLatin1String("scanning"))
        return;
    e->report = std::move(report);
    e->clean = {};
    notifyFile(fileId);
}

void MediaRepairController::finishScan(const QString &fileId, const QJsonObject &job,
                                       std::shared_ptr<const FileReport> report)
{
    MediaRepairFileModel::Entry *e = m_files->entry(fileId);
    if (!e)
        return;
    e->cancel.reset();
    const bool ok = job.value(QStringLiteral("ok")).toBool();
    const QJsonObject error = job.value(QStringLiteral("error")).toObject();
    QString message;
    if (ok && report) {
        e->report = std::move(report);
        e->clean = longestCleanRange(*e->report);
        e->state = QStringLiteral("done");
        e->progress = 1.0;
        e->phase.clear();
        e->error.clear();
    } else if (error.value(QStringLiteral("code")).toString() == QLatin1String("cancelled")) {
        // The early layout stays up, so whatever the map had already shown is not lost.
        e->state = QStringLiteral("cancelled");
        e->phase.clear();
    } else {
        message = error.value(QStringLiteral("message")).toString();
        e->state = QStringLiteral("failed");
        e->phase.clear();
        e->error = message;
        m_app->setLastMessage(tr("Could not check %1: %2").arg(e->name, message), QStringLiteral("error"));
    }
    notifyFile(fileId);
    emit scanFinished(fileId, ok, message);
}

MediaRepairReport MediaRepairController::reportFor(const QString &fileId) const
{
    MediaRepairReport view;
    const MediaRepairFileModel::Entry *e = fileId.isEmpty() ? nullptr : m_files->entry(fileId);
    if (!e)
        return view;
    view.valid = true;
    view.fileId = e->id;
    view.name = e->name;
    view.path = e->path;
    view.assetId = e->assetId;
    view.state = e->state;
    view.progress = e->progress;
    view.phase = e->phase;
    view.error = e->error;
    view.health = healthText(e->health, e->healthKnown);
    view.healthReason = e->health.reason;
    view.referencePath = e->referencePath;
    view.verdict = QString::fromLatin1(verdictName(e->report ? e->report->verdict : Verdict::Pending));
    const FileReport *r = e->report.get();
    if (!r)
        return view;
    view.scanned = true;
    view.fileSize = double(r->fileSize);
    view.container = r->container;
    view.opens = r->opens;
    view.hasIndex = r->hasIndex;
    view.fragmented = r->fragmented;
    view.truncatedAt = double(r->truncatedAt);
    view.codec = r->codecName;
    view.width = r->width;
    view.height = r->height;
    view.rotation = r->rotation;
    view.fps = r->fps;
    view.durationSeconds = double(r->durationUs) / 1e6;
    view.frameCount = MediaRepairFileModel::frameCount(*r);
    view.videoFrames = r->videoFrames;
    view.keyframes = r->keyframes;
    view.decodedOk = r->decodedOk;
    view.concealed = r->concealed;
    view.errors = r->errors;
    view.demuxErrors = r->demuxErrors;
    view.timestampGaps = r->timestampGaps;
    view.missingSamples = r->missingSamples;
    view.carved = r->carved;
    view.carvedComplete = r->carvedComplete;
    view.carvedPartial = r->carvedPartial;
    view.carvedKeys = r->carvedKeys;
    view.paramSource = r->paramSource;
    view.needsReference = r->needsReference;
    view.findings = r->findings;
    view.hasIndexLayout = !r->indexSpans.empty();
    view.hasRecoveredLayout = !r->recoveredSpans.empty();
    const bool finished = e->state == QLatin1String("done");
    if (finished && !e->clean.isEmpty()) {
        view.cleanInSeconds = double(e->clean.inUs) / 1e6;
        view.cleanOutSeconds = double(e->clean.outUs) / 1e6;
    }
    view.canExportFrames = finished && view.frameCount > 0 && !r->needsReference;
    view.canRebuild = finished && r->carved && r->carvedKeys > 0 && !r->needsReference;
    view.canTrim = finished && r->opens && r->verdict == Verdict::Damaged && !e->clean.isEmpty();
    return view;
}

std::shared_ptr<const FileReport> MediaRepairController::fileReport(const QString &fileId) const
{
    const MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    return e ? e->report : nullptr;
}

// ---- Layout ---------------------------------------------------------------------------

QList<int> MediaRepairController::blockMapFor(const QString &fileId, int cells, bool recovered) const
{
    const std::shared_ptr<const FileReport> report = fileReport(fileId);
    if (!report || cells <= 0 || report->fileSize <= 0)
        return {};
    const std::vector<Span> &spans = recovered ? report->recoveredSpans : report->indexSpans;
    if (spans.empty())
        return {};
    cells = std::min(cells, 65536);
    const int64_t total = report->fileSize;

    QList<int> out(cells, int(SpanKind::Unmapped));
    size_t first = 0;
    for (int c = 0; c < cells; ++c) {
        const int64_t lo = total * c / cells;
        const int64_t hi = std::max(lo + 1, total * (c + 1) / cells);
        while (first < spans.size() && spans[first].end() <= lo)
            ++first;
        std::array<int64_t, kKindCount> bytes{};
        int health = 0;
        int flags = 0;
        for (size_t s = first; s < spans.size() && spans[s].offset < hi; ++s) {
            const Span &span = spans[s];
            const int64_t overlap = std::min(span.end(), hi) - std::max(span.offset, lo);
            if (overlap <= 0)
                continue;
            bytes[size_t(span.kind)] += overlap;
            health = std::max(health, int(span.health));
            flags |= span.flags;
        }
        const int kind = int(std::max_element(bytes.cbegin(), bytes.cend()) - bytes.cbegin());
        out[c] = bytes[size_t(kind)] > 0 ? (kind | health << 8 | flags << 16) : int(SpanKind::Unmapped);
    }
    return out;
}

MediaRepairSpan MediaRepairController::spanAt(double offset, bool recovered) const
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    if (!report)
        return {};
    const std::vector<Span> &spans = recovered ? report->recoveredSpans : report->indexSpans;
    const int index = drift::repair::spanAt(spans, int64_t(offset));
    return index < 0 ? MediaRepairSpan{} : spanView(spans[size_t(index)]);
}

MediaRepairSpan MediaRepairController::frameSpan(int frame) const
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    if (!report || frame < 0)
        return {};
    const std::vector<Span> &spans = report->carved ? report->recoveredSpans : report->indexSpans;
    for (const Span &span : spans) {
        if (span.frame == frame && isVideoSpan(span.kind))
            return spanView(span);
    }
    return {};
}

// ---- Selection ------------------------------------------------------------------------

bool MediaRepairController::showRecovered() const
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    if (!report || report->recoveredSpans.empty())
        return false;
    return m_layoutChoice < 0 ? report->carved : m_layoutChoice == 1;
}

void MediaRepairController::setShowRecovered(bool recovered)
{
    const bool before = showRecovered();
    m_layoutChoice = recovered ? 1 : 0;
    if (showRecovered() == before)
        return;
    // The same offset is a different span in the other layout.
    clearSelection();
    emit reportChanged();
}

MediaRepairSpan MediaRepairController::selectedSpan() const
{
    return m_selectedOffset < 0 ? MediaRepairSpan{} : spanAt(m_selectedOffset, showRecovered());
}

void MediaRepairController::clearSelection()
{
    if (m_selectedOffset < 0)
        return;
    m_selectedOffset = -1;
    emit selectionChanged();
}

void MediaRepairController::selectAt(double offset, int maxEdge)
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    if (offset < 0 || !report) {
        clearSelection();
        return;
    }
    m_selectedOffset = offset;
    emit selectionChanged();
    // Frame numbers (requestFrame's) count recovered units when the file was carved, so a frame
    // picked in the other layout has no preview to ask for.
    const bool recovered = showRecovered();
    const std::vector<Span> &spans = recovered ? report->recoveredSpans : report->indexSpans;
    const int index = drift::repair::spanAt(spans, int64_t(offset));
    if (index < 0 || recovered != report->carved)
        return;
    const Span &span = spans[size_t(index)];
    if (span.frame >= 0 && isVideoSpan(span.kind))
        requestFrame(span.frame, maxEdge);
}

void MediaRepairController::selectFrame(int frame, int maxEdge)
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    const int count = report ? MediaRepairFileModel::frameCount(*report) : 0;
    if (frame < 0 || count <= 0) {
        clearSelection();
        return;
    }
    frame = std::min(frame, count - 1);
    const bool before = showRecovered();
    m_layoutChoice = report->carved ? 1 : 0;
    if (showRecovered() != before)
        emit reportChanged();
    const MediaRepairSpan span = frameSpan(frame);
    m_selectedOffset = span.valid ? span.offset : -1;
    emit selectionChanged();
    requestFrame(frame, maxEdge);
}

QString MediaRepairController::label(const QString &name) const
{
    static const QHash<QString, const char *> labels = {
        {QStringLiteral("box"), QT_TR_NOOP("Container")},
        {QStringLiteral("keyframe"), QT_TR_NOOP("Keyframe")},
        {QStringLiteral("p_frame"), QT_TR_NOOP("P-frame")},
        {QStringLiteral("b_frame"), QT_TR_NOOP("B-frame")},
        {QStringLiteral("audio"), QT_TR_NOOP("Audio")},
        {QStringLiteral("other_media"), QT_TR_NOOP("Other data")},
        {QStringLiteral("recovered_keyframe"), QT_TR_NOOP("Recovered keyframe")},
        {QStringLiteral("recovered_frame"), QT_TR_NOOP("Recovered frame")},
        {QStringLiteral("gap"), QT_TR_NOOP("Skipped bytes")},
        {QStringLiteral("truncated"), QT_TR_NOOP("Cut off")},
        {QStringLiteral("unmapped"), QT_TR_NOOP("Unused")},
        {QStringLiteral("unknown"), QT_TR_NOOP("Not decoded")},
        {QStringLiteral("ok"), QT_TR_NOOP("Decodes cleanly")},
        {QStringLiteral("concealed"), QT_TR_NOOP("Decodes with glitches")},
        {QStringLiteral("error"), QT_TR_NOOP("Does not decode")},
        {QStringLiteral("pending"), QT_TR_NOOP("Not checked")},
        {QStringLiteral("healthy"), QT_TR_NOOP("Healthy")},
        {QStringLiteral("damaged"), QT_TR_NOOP("Damaged")},
        {QStringLiteral("unrecoverable"), QT_TR_NOOP("Nothing to recover")},
        {QStringLiteral("idle"), QT_TR_NOOP("Not checked")},
        {QStringLiteral("scanning"), QT_TR_NOOP("Checking…")},
        {QStringLiteral("done"), QT_TR_NOOP("Checked")},
        {QStringLiteral("failed"), QT_TR_NOOP("Check failed")},
        {QStringLiteral("cancelled"), QT_TR_NOOP("Check stopped")},
    };
    const auto it = labels.constFind(name);
    return it == labels.cend() ? name : tr(it.value());
}

// ---- Frame preview --------------------------------------------------------------------

void MediaRepairController::resetPreview()
{
    m_previewPending = false;
    if (m_previewFrame < 0 && m_previewUrl.isEmpty() && m_previewError.isEmpty())
        return;
    m_previewFrame = -1;
    m_previewUrl.clear();
    m_previewError.clear();
    emit previewChanged();
}

void MediaRepairController::requestFrame(int frame, int maxEdge)
{
    const std::shared_ptr<const FileReport> report = fileReport(m_currentFileId);
    if (!report) {
        m_previewError = tr("Check the file before previewing its frames.");
        emit previewChanged();
        return;
    }
    m_previewWanted = {m_currentFileId, std::max(0, frame), std::max(0, maxEdge)};
    m_previewPending = true;
    if (!m_previewInFlight)
        startPreview();
}

void MediaRepairController::startPreview()
{
    const std::shared_ptr<const FileReport> report = fileReport(m_previewWanted.fileId);
    if (!m_previewPending || !report)
        return;
    m_previewPending = false;
    m_previewInFlight = true;
    emit previewChanged();

    const PreviewRequest request = m_previewWanted;
    QPointer<MediaRepairController> self(this);
    m_app->jobRegistry()->run(JobRegistry::Lane::Analysis, [self, request, report]() {
        const Expected<QImage> image = decodeFrame(*report, request.frame, request.maxEdge);
        const int serial = image ? MediaRepairFrameStore::put(*image) : 0;
        const QString error = image ? QString() : image.error();
        QMetaObject::invokeMethod(
            self.data(),
            [self, request, serial, error]() {
                if (!self)
                    return;
                self->m_previewInFlight = false;
                if (request.fileId == self->m_currentFileId) {
                    self->m_previewFrame = request.frame;
                    self->m_previewUrl =
                        serial > 0 ? QStringLiteral("image://repairframe/%1").arg(serial) : QString();
                    self->m_previewError = error;
                }
                emit self->previewChanged();
                if (self->m_previewPending)
                    self->startPreview();
            },
            Qt::QueuedConnection);
    });
}

// ---- Salvage --------------------------------------------------------------------------

QString MediaRepairController::suggestedOutputPath(const QString &fileId, const QString &kind) const
{
    const MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    if (!e)
        return {};
    const QFileInfo source(e->path);
    const bool frames = kind == QLatin1String("frames");
    QString dir = source.absolutePath();
    if (!QFileInfo(dir).isWritable()) {
        dir = QStandardPaths::writableLocation(frames ? QStandardPaths::PicturesLocation
                                                      : QStandardPaths::MoviesLocation);
    }
    const QString stem = source.completeBaseName();
    if (frames)
        return freeName(dir, stem + QStringLiteral("_frames"), QString());
    if (kind == QLatin1String("rebuild"))
        return freeName(dir, stem + QStringLiteral("_rebuilt"), QStringLiteral(".mp4"));
    const QString suffix = source.suffix().isEmpty() ? QStringLiteral("mp4") : source.suffix();
    return freeName(dir, stem + QStringLiteral("_trimmed"), QLatin1Char('.') + suffix);
}

QString MediaRepairController::startOperation(const QString &kind, const QString &fileId, bool importToBin,
                                              Work work)
{
    if (operationBusy()) {
        fail(tr("Another export is still running."));
        return {};
    }
    const MediaRepairFileModel::Entry *e = m_files->entry(resolveFileId(fileId));
    if (!e) {
        fail(tr("That file is not in the Media Repair list."));
        return {};
    }
    if (!e->report || e->state != QLatin1String("done")) {
        fail(tr("Check %1 before saving anything from it.").arg(e->name));
        return {};
    }
    clearError();

    const std::shared_ptr<const FileReport> report = e->report;
    const QString id = e->id;
    const QString name = e->name;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto outputs = std::make_shared<QStringList>();
    m_operationCancel = cancel;
    m_operationKind = kind;
    m_operationProgress = 0.0;
    m_operationStatus = tr("Starting…");
    QPointer<MediaRepairController> self(this);

    m_operationJobId = m_app->jobRegistry()->start(
        QStringLiteral("repair_") + kind, id, JobRegistry::Lane::Analysis,
        [self, report, cancel, outputs, work = std::move(work)](JobContext &ctx) {
            int lastPermille = -1;
            const std::function<void(double)> progress = [&](double fraction) {
                if (ctx.cancelled())
                    cancel->store(true);
                ctx.progress(fraction);
                const int permille = int(fraction * 1000);
                if (permille == lastPermille)
                    return;
                lastPermille = permille;
                QMetaObject::invokeMethod(
                    self.data(),
                    [self, fraction]() {
                        if (self)
                            self->onOperationProgress(fraction);
                    },
                    Qt::QueuedConnection);
            };
            const Expected<QStringList> written = work(*report, ctx, cancel.get(), progress);
            if (ctx.cancelled() || cancel->load())
                return;
            if (!written)
                return ctx.fail(QStringLiteral("export_failed"), written.error());
            *outputs = *written;
            ctx.succeed({{QStringLiteral("outputs"), QJsonArray::fromStringList(*written)}});
        },
        [this, kind, name, importToBin, outputs](const QJsonObject &job) {
            QJsonObject extra;
            const bool ok = job.value(QStringLiteral("ok")).toBool();
            const QJsonObject error = job.value(QStringLiteral("error")).toObject();
            const bool cancelled = error.value(QStringLiteral("code")).toString() == QLatin1String("cancelled");
            QString message;
            if (ok) {
                m_lastOutputs = *outputs;
                if (kind == QLatin1String("frames"))
                    message = tr("Saved %n still(s) from %1", "", int(outputs->size())).arg(name);
                else if (kind == QLatin1String("rebuild"))
                    message = tr("Rebuilt a clip from %1").arg(name);
                else
                    message = tr("Saved the clean part of %1").arg(name);
                if (importToBin && m_app->assetLibrary()) {
                    const QStringList assets = m_app->assetLibrary()->importLocalPaths(*outputs);
                    extra.insert(QStringLiteral("assets"), QJsonArray::fromStringList(assets));
                }
                m_app->setLastMessage(message, QStringLiteral("success"));
            } else {
                message = cancelled ? tr("Cancelled") : error.value(QStringLiteral("message")).toString();
                if (!cancelled)
                    fail(message);
            }
            m_operationKind.clear();
            m_operationJobId.clear();
            m_operationCancel.reset();
            m_operationProgress = ok ? 1.0 : 0.0;
            m_operationStatus = message;
            emit operationChanged();
            emit operationFinished(kind, ok, message, ok ? *outputs : QStringList());
            return extra;
        });
    emit operationChanged();
    return m_operationJobId;
}

void MediaRepairController::onOperationProgress(double fraction)
{
    if (!operationBusy())
        return;
    m_operationProgress = fraction;
    m_operationStatus = tr("Saving… %1%").arg(int(fraction * 100));
    emit operationChanged();
}

void MediaRepairController::cancelOperation()
{
    if (!operationBusy())
        return;
    if (m_operationCancel)
        m_operationCancel->store(true);
    m_app->jobRegistry()->cancel(m_operationJobId);
}

QString MediaRepairController::exportFrames(const QString &fileId, const QString &directory, int first, int last,
                                            bool keysOnly, const QString &format, bool importToBin)
{
    const QString id = resolveFileId(fileId);
    const MediaRepairFileModel::Entry *e = m_files->entry(id);
    if (e && e->report && e->report->needsReference) {
        fail(tr("Choose a reference clip and check the file again before saving its frames."));
        return {};
    }
    if (format != QLatin1String("png") && format != QLatin1String("jpg")) {
        fail(tr("Stills can be saved as PNG or JPEG."));
        return {};
    }
    FrameExportRequest request;
    request.firstFrame = std::max(0, first);
    request.lastFrame = last;
    request.keysOnly = keysOnly;
    request.format = format;
    request.directory = directory.isEmpty() ? suggestedOutputPath(id, QStringLiteral("frames"))
                                            : localPathOf(directory);
    request.baseName = e ? QFileInfo(e->path).completeBaseName() : QString();
    return startOperation(
        QStringLiteral("frames"), id, importToBin,
        [request](const FileReport &report, JobContext &, const std::atomic<bool> *cancel,
                  const std::function<void(double)> &progress) {
            return drift::repair::exportFrames(report, request, cancel, progress);
        });
}

QString MediaRepairController::rebuildClip(const QString &fileId, const QString &outputPath, double fps,
                                           bool importToBin)
{
    const QString id = resolveFileId(fileId);
    const MediaRepairFileModel::Entry *e = m_files->entry(id);
    if (e && e->report && !e->report->carved) {
        fail(tr("%1 still has its index, so there is nothing to rebuild. Save its clean part instead.")
                 .arg(e->name));
        return {};
    }
    if (e && e->report && e->report->needsReference) {
        fail(tr("Choose a reference clip and check the file again before rebuilding it."));
        return {};
    }
    const QString output = outputPath.isEmpty() ? suggestedOutputPath(id, QStringLiteral("rebuild"))
                                                : QFileInfo(localPathOf(outputPath)).absoluteFilePath();
    if (e && output == e->path) {
        fail(tr("The rebuilt clip can't replace the file it comes from."));
        return {};
    }
    return startOperation(
        QStringLiteral("rebuild"), id, importToBin,
        [output, fps](const FileReport &report, JobContext &, const std::atomic<bool> *cancel,
                      const std::function<void(double)> &progress) -> Expected<QStringList> {
            if (!QDir().mkpath(QFileInfo(output).absolutePath()))
                return std::unexpected(QObject::tr("The output folder could not be created."));
            if (const Expected<> rebuilt = drift::repair::rebuildClip(report, output, fps, cancel, progress); !rebuilt)
                return std::unexpected(rebuilt.error());
            return QStringList{output};
        });
}

QString MediaRepairController::trimToClean(const QString &fileId, const QString &outputPath, bool importToBin)
{
    const QString id = resolveFileId(fileId);
    const MediaRepairFileModel::Entry *e = m_files->entry(id);
    if (e && e->state == QLatin1String("done") && e->clean.isEmpty()) {
        fail(tr("No clean stretch of video was found in %1.").arg(e->name));
        return {};
    }
    const CleanRange range = e ? e->clean : CleanRange{};
    const QString output = outputPath.isEmpty() ? suggestedOutputPath(id, QStringLiteral("trim"))
                                                : QFileInfo(localPathOf(outputPath)).absoluteFilePath();
    if (e && output == e->path) {
        fail(tr("The trimmed copy can't replace the file it comes from."));
        return {};
    }
    return startOperation(
        QStringLiteral("trim"), id, importToBin,
        [output, range](const FileReport &report, JobContext &, const std::atomic<bool> *cancel,
                        const std::function<void(double)> &progress) -> Expected<QStringList> {
            if (!QDir().mkpath(QFileInfo(output).absolutePath()))
                return std::unexpected(QObject::tr("The output folder could not be created."));
            const Expected<> trimmed =
                trimToCleanRange(report, output, range, [&](double fraction) {
                    progress(fraction);
                    return !cancel->load();
                });
            if (!trimmed)
                return std::unexpected(trimmed.error());
            return QStringList{output};
        });
}

#include "moc_MediaRepairController.cpp"
