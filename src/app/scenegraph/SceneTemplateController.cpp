#include "app/scenegraph/SceneTemplateController.h"

#include "app/editor/AppController.h"
#include "app/scenegraph/SceneTemplateService.h"
#include "core/project/Project.h"

#include <algorithm>
#include <utility>

using drift::SceneTemplate;

namespace {

const QString kLibrary = QStringLiteral("library");

} // namespace

SceneTemplateController::SceneTemplateController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
    connect(m_app, &AppController::tracksChanged, this, &SceneTemplateController::followClip);
}

bool SceneTemplateController::libraryEmpty() const
{
    return std::none_of(m_templates.cbegin(), m_templates.cend(), [](const SceneTemplateView &item) { return item.library; });
}

void SceneTemplateController::refresh()
{
    QList<SceneTemplateView> templates;
    // The known ones first and in this order, then those only addons use.
    QList<SceneTemplateCategoryView> categories{{QStringLiteral("backgrounds"), tr("Backgrounds")},
                                                {QStringLiteral("motion"), tr("Motion")},
                                                {QStringLiteral("accents"), tr("Accents")}};
    for (const SceneTemplate &item : drift::scenegraph::sceneTemplates()) {
        const drift::ProceduralPackage &package = item.package;
        const bool library = item.source == SceneTemplate::Source::Library;
        QStringList parameters;
        for (const drift::EffectParamSpec &spec : package.parameters)
            parameters.append(spec.label);
        templates.append({package.id, package.displayName, package.description, library ? kLibrary : package.category,
                          package.keywords.join(QLatin1Char(' ')), package.thumbnailPath,
                          parameters.join(QStringLiteral(", ")), library});
        const bool known = std::any_of(categories.cbegin(), categories.cend(),
                                       [&](const SceneTemplateCategoryView &category) { return category.id == package.category; });
        if (!library && !known) {
            QString label = package.category;
            label.replace(QLatin1Char('_'), QLatin1Char(' '));
            label[0] = label.at(0).toUpper();
            categories.append({package.category, label});
        }
    }
    categories.append({kLibrary, tr("Your library")});
    if (templates == m_templates && categories == m_categories)
        return;
    m_templates = templates;
    m_categories = categories;
    emit templatesChanged();
}

bool SceneTemplateController::use(const QString &templateId)
{
    drift::scenegraph::SceneTemplateResult result;
    if (m_replaceClipId.isEmpty()) {
        result = drift::scenegraph::addTemplate(m_app, templateId);
    } else {
        const ClipRefView at = m_app->locateClip(m_replaceClipId);
        result = drift::scenegraph::replaceWithTemplate(m_app, at.track, at.clip, templateId);
    }
    if (!result.ok) {
        m_app->setLastMessage(result.message, QStringLiteral("error"));
        return false;
    }
    cancelReplace();
    return true;
}

bool SceneTemplateController::beginReplace()
{
    const QList<drift::Track> &tracks = std::as_const(*m_app->project()).tracks();
    const int track = m_app->selectedTrack();
    const int index = m_app->selectedClip();
    if (track < 0 || track >= tracks.size() || index < 0 || index >= tracks.at(track).clips.size())
        return false;
    const drift::Clip &clip = tracks.at(track).clips.at(index);
    if (clip.type != drift::ClipType::Procedural)
        return false;
    m_replaceClipId = clip.id;
    m_replaceClipName = clip.name;
    emit replaceChanged();
    return true;
}

void SceneTemplateController::cancelReplace()
{
    if (m_replaceClipId.isEmpty())
        return;
    m_replaceClipId.clear();
    m_replaceClipName.clear();
    emit replaceChanged();
}

void SceneTemplateController::followClip()
{
    if (m_replaceClipId.isEmpty())
        return;
    const ClipRefView at = m_app->locateClip(m_replaceClipId);
    if (at.track < 0) {
        cancelReplace();
        return;
    }
    const QString name = std::as_const(*m_app->project()).tracks().at(at.track).clips.at(at.clip).name;
    if (name == m_replaceClipName)
        return;
    m_replaceClipName = name;
    emit replaceChanged();
}
