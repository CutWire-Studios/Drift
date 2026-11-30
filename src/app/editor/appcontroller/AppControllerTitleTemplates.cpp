#include "app/editor/appcontroller/AppControllerInternal.h"
#include "app/mcp/McpController.h"
#include "app/editor/PreferencesController.h"
#include "core/text/TitleTemplate.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>

QVariantList AppController::titleTemplates() const
{
    QVariantList out;
    for (const drift::TitleTemplate &tpl : drift::TitleTemplateCatalog::instance().templates()) {
        QVariantList fields;
        for (const drift::TitleTemplateField &f : tpl.fields()) {
            fields.append(QVariantMap{{QStringLiteral("key"), f.key},
                                      {QStringLiteral("label"), f.label},
                                      {QStringLiteral("text"), f.text}});
        }
        out.append(QVariantMap{{QStringLiteral("id"), tpl.id},
                               {QStringLiteral("label"), tpl.label},
                               {QStringLiteral("category"), tpl.category},
                               {QStringLiteral("duration"), tpl.durationSec},
                               {QStringLiteral("user"), !tpl.builtIn},
                               {QStringLiteral("hash"), tpl.contentHash()},
                               {QStringLiteral("fields"), fields},
                               {QStringLiteral("elements"), tpl.elements.toVariantList()}});
    }
    return out;
}

QVariantMap AppController::insertTitleTemplate(const QString &templateId, double atSeconds, const QVariantMap &texts)
{
    const std::optional<drift::TitleTemplate> tpl = drift::TitleTemplateCatalog::instance().templateForId(templateId);
    if (!tpl) {
        return QVariantMap{{QStringLiteral("error"), QStringLiteral("not_found")},
                           {QStringLiteral("message"), tr("Unknown title template")}};
    }

    QMap<QString, QString> overrides;
    for (auto it = texts.constBegin(); it != texts.constEnd(); ++it)
        overrides.insert(it.key(), it.value().toString());

    const drift::Project before = m_project;
    const drift::TimeUs start = atSeconds < 0.0 ? m_playheadUs : drift::secondsToUs(atSeconds);
    QList<drift::Clip> clips = drift::instantiateTitleTemplate(*tpl, m_project.width(), m_project.height(), start, overrides);

    m_project.ensureTrackIds();
    const QList<QPair<QString, int>> selection = captureSelectionByTrackId();
    QList<drift::Track> &tracks = m_project.tracks();

    // Everything goes above the first video track (and its effect lanes), back to front, each
    // element on a free track of its own kind above the one before it.
    int ceiling = 0;
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks.at(i).type != drift::TrackType::Video)
            continue;
        const QList<int> lanes = drift::adjustmentLaneIndexes(m_project, i);
        ceiling = lanes.isEmpty() ? i : lanes.first();
        break;
    }

    QStringList ids;
    QString firstText;
    for (const drift::Clip &clip : std::as_const(clips)) {
        const drift::TrackType type = drift::trackTypeForClipType(clip.type);
        int target = -1;
        for (int i = ceiling - 1; i >= 0; --i) {
            const drift::Track &t = tracks.at(i);
            if (t.isAdjustmentLane() || t.locked || t.type != type || !t.allowsClipType(clip.type))
                continue;
            const bool collides = std::any_of(t.clips.cbegin(), t.clips.cend(), [&](const drift::Clip &c) {
                return clip.timelineStart < c.timelineEnd() && c.timelineStart < clip.timelineEnd();
            });
            if (!collides) {
                target = i;
                break;
            }
        }
        if (target < 0) {
            tracks.insert(ceiling, drift::Track{.type = type});
            target = ceiling;
        }
        ceiling = target;
        tracks[target].clips.append(clip);
        ids.append(clip.id);
        if (firstText.isEmpty() && clip.type == drift::ClipType::Text)
            firstText = clip.id;
    }
    normalizeAdjustmentLanes(m_project);
    restoreSelectionByTrackId(selection);

    m_preferences->pushRecentTitleTemplate(tpl->id);
    const QString undoText = tr("Insert %1").arg(tpl->label);
    pushProjectEdit(before, undoText);
    finishEdit(undoText);

    const QPair<int, int> at = m_mcpController->locateClip(firstText.isEmpty() ? ids.first() : firstText);
    if (at.first >= 0)
        selectClip(at.first, at.second);

    return QVariantMap{{QStringLiteral("clips"), ids},
                       {QStringLiteral("start"), drift::usToSeconds(start)},
                       {QStringLiteral("duration"), tpl->durationSec},
                       {QStringLiteral("text_clip"), firstText}};
}

void AppController::addTitleTemplate(const QString &templateId)
{
    const QVariantMap result = insertTitleTemplate(templateId, -1.0, {});
    if (result.contains(QStringLiteral("error"))) {
        setLastMessage(result.value(QStringLiteral("message")).toString(), QStringLiteral("warning"));
        return;
    }
    const QString textClip = result.value(QStringLiteral("text_clip")).toString();
    const QPair<int, int> at = m_mcpController->locateClip(textClip);
    if (at.first < 0)
        return;
    const drift::TimeUs start = drift::secondsToUs(result.value(QStringLiteral("start")).toDouble());
    if (m_playheadUs < start || m_playheadUs >= start + drift::secondsToUs(result.value(QStringLiteral("duration")).toDouble()))
        setPlayheadSeconds(drift::usToSeconds(start));
    emit inlineTextEditRequested(at.first, at.second);
}

QVariantMap AppController::saveClipsAsTitleTemplate(const QStringList &clipIds, const QString &label, const QString &category)
{
    const auto fail = [](const QString &code, const QString &message) {
        return QVariantMap{{QStringLiteral("error"), code}, {QStringLiteral("message"), message}};
    };
    const QString name = label.trimmed();
    if (name.isEmpty())
        return fail(QStringLiteral("bad_args"), tr("A template needs a name"));
    if (drift::TitleTemplateCatalog::userDir().isEmpty())
        return fail(QStringLiteral("io"), tr("No folder to save templates in"));

    // Back to front: later tracks (higher indexes) sit behind, so they come first.
    QList<QPair<int, drift::Clip>> found;
    QStringList ids = clipIds;
    if (ids.isEmpty()) {
        for (const QPair<int, int> &sel : std::as_const(m_selection))
            ids.append(m_project.tracks().at(sel.first).clips.at(sel.second).id);
    }
    for (const QString &id : std::as_const(ids)) {
        const QPair<int, int> at = m_mcpController->locateClip(id);
        if (at.first >= 0)
            found.append({at.first, m_project.tracks().at(at.first).clips.at(at.second)});
    }
    std::stable_sort(found.begin(), found.end(), [](const QPair<int, drift::Clip> &a, const QPair<int, drift::Clip> &b) {
        return a.first != b.first ? a.first > b.first : a.second.timelineStart < b.second.timelineStart;
    });
    QList<drift::Clip> clips;
    for (const auto &entry : std::as_const(found))
        clips.append(entry.second);

    QString slug = name.toLower();
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    slug = slug.mid(slug.startsWith(QLatin1Char('-')) ? 1 : 0);
    if (slug.endsWith(QLatin1Char('-')))
        slug.chop(1);
    if (slug.isEmpty())
        slug = QStringLiteral("template");
    drift::TitleTemplateCatalog &catalog = drift::TitleTemplateCatalog::instance();
    QString id = QStringLiteral("user-") + slug;
    for (int n = 2; catalog.templateForId(id); ++n)
        id = QStringLiteral("user-%1-%2").arg(slug).arg(n);

    const std::optional<drift::TitleTemplate> tpl = drift::titleTemplateFromClips(
        clips, m_project.width(), m_project.height(), id, name, category.isEmpty() ? QStringLiteral("title") : category);
    if (!tpl)
        return fail(QStringLiteral("bad_args"), tr("Select text or shape clips to save as a template"));

    QDir().mkpath(drift::TitleTemplateCatalog::userDir());
    QFile file(QDir(drift::TitleTemplateCatalog::userDir()).filePath(id + QStringLiteral(".json")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail(QStringLiteral("io"), tr("Could not write %1").arg(file.fileName()));
    file.write(QJsonDocument(tpl->toJson()).toJson(QJsonDocument::Indented));
    file.close();

    catalog.reload();
    emit titleTemplatesChanged();
    setLastMessage(tr("Saved template %1").arg(name), QStringLiteral("info"));
    return QVariantMap{{QStringLiteral("id"), id},
                       {QStringLiteral("label"), name},
                       {QStringLiteral("elements"), tpl->elements.size()}};
}

QVariantMap AppController::saveSelectionAsTitleTemplate(const QString &label)
{
    const QVariantMap result = saveClipsAsTitleTemplate({}, label, QString());
    if (result.contains(QStringLiteral("error")))
        setLastMessage(result.value(QStringLiteral("message")).toString(), QStringLiteral("warning"));
    return result;
}

int AppController::titleTemplateSelectionCount() const
{
    int count = 0;
    for (const QPair<int, int> &sel : m_selection) {
        const drift::ClipType type = m_project.tracks().at(sel.first).clips.at(sel.second).type;
        if (type == drift::ClipType::Text || type == drift::ClipType::Shape)
            ++count;
    }
    return count;
}

bool AppController::deleteUserTitleTemplate(const QString &templateId)
{
    drift::TitleTemplateCatalog &catalog = drift::TitleTemplateCatalog::instance();
    const std::optional<drift::TitleTemplate> tpl = catalog.templateForId(templateId);
    if (!tpl || tpl->builtIn || tpl->path.isEmpty() || !QFile::remove(tpl->path))
        return false;
    catalog.reload();
    emit titleTemplatesChanged();
    return true;
}
