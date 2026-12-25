#include "app/editor/InterchangeController.h"

#include "app/bin/AssetLibrary.h"
#include "app/bin/MediaBinController.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "core/interchange/InterchangeFormats.h"
#include "core/interchange/TimelineExporter.h"
#include "core/interchange/premiere/MogrtReader.h"
#include "engine/decode/probe/MediaProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>

QString readTargetPath(const QUrl &url);

using drift::interchange::InterchangeFormat;
using drift::interchange::InterchangeIssue;
using drift::interchange::InterchangeReport;
using drift::InterchangeAnalysis;
using drift::InterchangeFormatInfo;
using drift::InterchangeIssueInfo;

namespace {

// VegasReader (core) cannot reach the engine, so it leaves media that exists on disk as
// MediaKind::Other for this probe to fill in.
void probeVegasMedia(drift::Project &project)
{
    for (drift::MediaAsset &asset : project.assets()) {
        if (asset.kind != drift::MediaKind::Other || !QFileInfo(asset.path).isFile())
            continue;
        const MediaInfo probed = MediaProbe::probe(asset.path);
        if (!probed.ok)
            continue;
        asset.kind = drift::MediaKind::Audio;
        asset.durationUs = probed.durationUs;
        for (const StreamInfo &st : probed.streams) {
            if (st.type == StreamInfo::Type::Video && !st.attachedPicture) {
                asset.kind = drift::MediaKind::Video;
                asset.width = st.width;
                asset.height = st.height;
                asset.fps = st.fps;
                asset.codecName = st.codecName;
                if (MediaProbe::isEditFriendlyCodec(st.codecName)
                    || asset.path.endsWith(QLatin1String(".mov"), Qt::CaseInsensitive)) {
                    asset.editFriendly = true;
                }
            } else if (st.type == StreamInfo::Type::Audio) {
                asset.channels = st.channels;
                asset.sampleRate = st.sampleRate;
                asset.hasAudio = true;
                asset.hasAudioKnown = true;
            }
        }
    }
}

QString translated(const QString &source)
{
    return QCoreApplication::translate("Interchange", source.toUtf8().constData());
}

QString stabilityKey(InterchangeFormat::Stability stability)
{
    switch (stability) {
    case InterchangeFormat::Stability::Stable:
        return QStringLiteral("stable");
    case InterchangeFormat::Stability::Beta:
        return QStringLiteral("beta");
    case InterchangeFormat::Stability::Experimental:
        break;
    }
    return QStringLiteral("experimental");
}

const InterchangeFormat *findFormat(const QString &id, bool forImport)
{
    for (const InterchangeFormat &format : drift::interchange::interchangeFormats()) {
        if (format.id == id && (forImport ? format.canImport : format.canExport))
            return &format;
    }
    return nullptr;
}

QString severityKey(InterchangeIssue::Severity severity)
{
    switch (severity) {
    case InterchangeIssue::Severity::Error:
        return QStringLiteral("error");
    case InterchangeIssue::Severity::Dropped:
        return QStringLiteral("dropped");
    case InterchangeIssue::Severity::Degraded:
        return QStringLiteral("degraded");
    case InterchangeIssue::Severity::Info:
        break;
    }
    return QStringLiteral("info");
}

int severityRank(InterchangeIssue::Severity severity)
{
    switch (severity) {
    case InterchangeIssue::Severity::Error:
        return 0;
    case InterchangeIssue::Severity::Dropped:
        return 1;
    case InterchangeIssue::Severity::Degraded:
        return 2;
    case InterchangeIssue::Severity::Info:
        break;
    }
    return 3;
}

InterchangeAnalysis analysisOf(const InterchangeReport &report, bool ok, const QString &error, const QString &path,
                               const QString &formatId, bool forImport, bool isTemplate)
{
    QList<InterchangeIssue> sorted = report.issues;
    std::stable_sort(sorted.begin(), sorted.end(), [](const InterchangeIssue &a, const InterchangeIssue &b) {
        if (severityRank(a.severity) != severityRank(b.severity))
            return severityRank(a.severity) < severityRank(b.severity);
        return a.category < b.category;
    });
    QList<InterchangeIssueInfo> issues;
    for (const InterchangeIssue &issue : std::as_const(sorted)) {
        issues.append(InterchangeIssueInfo{
            .severity = severityKey(issue.severity),
            .category = issue.category,
            .message = issue.message,
            .itemName = issue.itemName,
            .at = issue.at,
            .count = issue.count,
        });
    }

    const InterchangeFormat *format = findFormat(formatId, forImport);
    return InterchangeAnalysis{
        .ok = ok,
        .error = error,
        .path = path,
        .fileName = QFileInfo(path).fileName(),
        .formatId = formatId,
        .formatName = format ? translated(format->displayName) : QString(),
        .stability = format ? stabilityKey(format->stability) : QStringLiteral("experimental"),
        .tracks = report.tracks,
        .clips = report.clips,
        .sequences = report.sequences,
        .assets = report.assets,
        .missingAssets = report.missingAssets,
        .isTemplate = isTemplate,
        .issues = issues,
        .analysed = true,
    };
}

} // namespace

struct InterchangeController::Analysis
{
    bool ok = false;
    QString error;
    QString path;
    QString formatId;
    bool isTemplate = false;
    QDateTime mtime;
    std::shared_ptr<drift::Project> project;
    InterchangeReport report;
};

InterchangeController::InterchangeController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
    if (qApp)
        qApp->installEventFilter(this);
    connect(m_app->projectFile(), &ProjectFileController::projectLoadFinished, this,
            [this](bool ok, const QString &) {
                if (!m_importing)
                    return;
                m_importing = false;
                setBusy(false);
                emit importFinished(ok);
            });
}

bool InterchangeController::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::LanguageChange && watched == qApp)
        emit formatsChanged();
    return QObject::eventFilter(watched, event);
}

QList<InterchangeFormatInfo> InterchangeController::formats() const
{
    QList<InterchangeFormatInfo> list;
    for (const InterchangeFormat &format : drift::interchange::interchangeFormats()) {
        QStringList gaps;
        for (const QString &gap : format.knownGaps)
            gaps.append(translated(gap));
        list.append(InterchangeFormatInfo{
            .id = format.id,
            .name = translated(format.displayName),
            .extensions = format.extensions,
            .canImport = format.canImport,
            .canExport = format.canExport,
            .stability = stabilityKey(format.stability),
            .knownGaps = gaps,
        });
    }
    return list;
}

void InterchangeController::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void InterchangeController::clear()
{
    ++m_generation;
    m_importAfterAnalysis = false;
    m_project.reset();
    m_report = {};
    m_path.clear();
    m_formatId.clear();
    m_isTemplate = false;
    if (!m_importing)
        setBusy(false);
    if (m_analysis.analysed) {
        m_analysis = {};
        emit analysisChanged();
    }
}

void InterchangeController::analyze(const QUrl &url)
{
    if (m_importing)
        return;
    clear();
    const int generation = m_generation;
    setBusy(true);
    (void)QtConcurrent::run([this, url, generation]() {
        auto result = std::make_shared<Analysis>();
        result->path = readTargetPath(url);
        if (result->path.isEmpty()) {
            result->error = tr("That file location isn’t valid");
        } else {
            result->mtime = QFileInfo(result->path).lastModified();
            result->formatId = drift::interchange::detectImportFormat(result->path);
            if (result->formatId.isEmpty()) {
                result->error = tr("Drift doesn’t recognise this file as an importable format.");
            } else if (result->formatId == QLatin1String("mogrt")) {
                result->isTemplate = true;
                result->report.formatId = result->formatId;
                drift::mogrt::MogrtTemplate tmpl;
                const auto analyzed = drift::mogrt::analyzeTemplate(result->path, &tmpl, &result->report);
                result->ok = analyzed.has_value();
                if (!analyzed)
                    result->error = analyzed.error().isEmpty() ? tr("Failed to read the Motion Graphics Template")
                                                               : analyzed.error();
            } else {
                const auto project = drift::interchange::readImport(result->formatId, result->path, &result->report);
                result->ok = project.has_value();
                if (project) {
                    result->project = std::make_shared<drift::Project>(*project);
                    if (result->formatId == QLatin1String("veg"))
                        probeVegasMedia(*result->project);
                }
                else
                    result->error = project.error().isEmpty() ? tr("Failed to read this file") : project.error();
            }
        }
        QMetaObject::invokeMethod(
            this, [this, generation, result]() { applyAnalysis(generation, result); }, Qt::QueuedConnection);
    });
}

void InterchangeController::applyAnalysis(int generation, const std::shared_ptr<Analysis> &result)
{
    if (generation != m_generation)
        return;
    m_project = result->project;
    m_report = result->report;
    m_path = result->path;
    m_formatId = result->formatId;
    m_mtime = result->mtime;
    m_isTemplate = result->isTemplate;
    m_analysis = analysisOf(result->report, result->ok, result->error, result->path, result->formatId, true,
                            result->isTemplate);
    emit analysisChanged();

    const bool wantedImport = m_importAfterAnalysis;
    m_importAfterAnalysis = false;
    if (wantedImport && result->ok) {
        startImport();
        return;
    }
    setBusy(false);
    if (wantedImport)
        emit importFinished(false);
}

void InterchangeController::importAnalyzed()
{
    if (m_busy || m_path.isEmpty() || !m_analysis.ok) {
        emit importFinished(false);
        return;
    }
    if (QFileInfo(m_path).lastModified() != m_mtime) {
        const QString path = m_path;
        analyze(QUrl::fromLocalFile(path));
        m_importAfterAnalysis = true;
        return;
    }
    startImport();
}

void InterchangeController::startImport()
{
    if (m_isTemplate) {
        importTemplate();
        return;
    }
    if (!m_project) {
        emit importFinished(false);
        return;
    }
    setBusy(true);
    m_importing = true;
    if (!m_app->projectFile()->loadInterchangeProject(*m_project, m_report)) {
        m_importing = false;
        setBusy(false);
        emit importFinished(false);
    }
}

void InterchangeController::importTemplate()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString destDir =
        QDir(base).filePath(QStringLiteral("templates/%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QDir().mkpath(destDir);

    const auto tmpl = drift::mogrt::readTemplate(m_path, destDir);
    if (!tmpl) {
        const QString &readError = tmpl.error();
        m_app->setLastMessage(readError.isEmpty() ? tr("Failed to unpack Motion Graphics Template") : readError,
                              QStringLiteral("error"));
        setBusy(false);
        emit importFinished(false);
        return;
    }

    const drift::Project before = m_app->m_project;

    drift::TimeUs insertTime = 0;
    bool hasClips = false;
    for (const drift::Track &t : m_app->m_project.tracks()) {
        if (!t.clips.isEmpty()) {
            hasClips = true;
            break;
        }
    }
    if (hasClips)
        insertTime = m_app->m_playheadUs;

    if (const auto applied = drift::mogrt::applyTemplateToProject(*tmpl, m_app->m_project, insertTime); !applied) {
        const QString &applyError = applied.error();
        m_app->setLastMessage(applyError.isEmpty() ? tr("Failed to apply template to project") : applyError,
                              QStringLiteral("error"));
        setBusy(false);
        emit importFinished(false);
        return;
    }

    m_app->pushProjectEdit(before, tr("Import template: %1").arg(tmpl->title));

    if (m_app->m_assetLibrary)
        m_app->m_assetLibrary->setProject(&m_app->m_project);
    m_app->m_bin->folderModel()->setProject(&m_app->m_project);

    m_app->projectFile()->setDirty(true);
    m_app->finishEdit(tr("Template imported: %1").arg(tmpl->title));
    m_app->setLastMessage(tr("Template imported: %1").arg(tmpl->title), QStringLiteral("success"));
    setBusy(false);
    emit importFinished(true);
}

InterchangeAnalysis InterchangeController::analyzeExport(const QString &formatId)
{
    const InterchangeReport report = drift::interchange::analyzeExport(m_app->m_project, formatId);
    return analysisOf(report, true, QString(), QString(), formatId, false, false);
}

void InterchangeController::exportTo(const QString &formatId, const QUrl &url)
{
    const QString path = url.toLocalFile();
    if (path.isEmpty()) {
        m_app->setLastMessage(tr("That export location isn’t valid"), QStringLiteral("error"));
        return;
    }
    const QString format = formatId == QLatin1String("tsv") ? QStringLiteral("txt") : formatId;
    if (const auto exported = drift::interchange::exportProjectInterchange(m_app->m_project, path, format); !exported) {
        const QString &error = exported.error();
        m_app->setLastMessage(error.isEmpty() ? tr("Export failed") : error, QStringLiteral("error"));
        return;
    }
    m_app->setLastMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), QStringLiteral("success"));
}
