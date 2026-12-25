#include "app/scenegraph/SceneTemplateService.h"

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneGraphService.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace drift::scenegraph {

namespace {

// Text that is not in the catalogue, such as an addon's, comes back as it is.
QString translated(const QString &english)
{
    return english.isEmpty() ? english : QCoreApplication::translate("SceneTemplates", english.toUtf8().constData());
}

SceneTemplateResult failure(const QString &code, const QString &message)
{
    SceneTemplateResult result;
    result.code = code;
    result.message = message;
    return result;
}

SceneTemplateResult failure(const ProceduralAuthoringService::Result &made)
{
    return failure(made.code, made.errors.isEmpty() ? made.message
                                                    : made.message + QLatin1Char('\n') + made.errors.join(QLatin1Char('\n')));
}

std::optional<SceneTemplate> findTemplate(const QString &id)
{
    const QList<SceneTemplate> all = sceneTemplates();
    const auto it = std::find_if(all.cbegin(), all.cend(), [&](const SceneTemplate &item) { return item.package.id == id; });
    return it == all.cend() ? std::nullopt : std::optional(*it);
}

SceneTemplateResult noTemplate(const QString &id)
{
    return failure(QStringLiteral("not_found"),
                   QCoreApplication::translate("SceneTemplateService", "There is no 3D scene template \"%1\"").arg(id));
}

// "template.neon_ring" and "user.neon_ring" become neon_ring, or neon_ring2 when that is taken.
QString uniqueSlug(const QString &templateId)
{
    QString base = ProceduralAuthoringService::normalizeSlug(templateId.section(QLatin1Char('.'), -1)).left(40);
    if (base.isEmpty())
        base = QStringLiteral("scene");
    QString slug = base;
    for (int i = 2; hasProcedural(QStringLiteral("user.") + slug); ++i)
        slug = base + QString::number(i);
    return slug;
}

// Makes the graph's script, manifest lists and scene.json again, so a template saved by an older Drift
// gets today's Lua. False, with the reason, when it does not compile.
bool compileGraph(const SceneTemplate &item, QJsonObject *manifest, QMap<QString, QString> *files, QString *error)
{
    ParseResult parsed = parseScene(files->value(ProceduralSceneFile::fileName()).toUtf8());
    if (!parsed.ok()) {
        *error = parsed.message;
        return false;
    }
    SceneDoc &doc = parsed.doc;
    if (item.source != SceneTemplate::Source::Library) {
        for (ExposedInput &exposed : doc.exposed) {
            exposed.label = translated(exposed.label);
            exposed.group = translated(exposed.group);
        }
    }
    AssetNames assets;
    for (const ProceduralAssetFile &asset : item.package.assetFiles)
        (asset.name.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive) ? assets.models : assets.images).append(asset.name);
    const CompileResult compiled = compile(doc, assets);
    if (!compiled.ok()) {
        *error = compiled.errors.first().message;
        return false;
    }
    doc.luaSha256 = luaHash(compiled.lua);
    files->insert(QStringLiteral("main.lua"), QString::fromUtf8(compiled.lua));
    files->insert(ProceduralSceneFile::fileName(), QString::fromUtf8(writeScene(doc)));
    manifest->insert(QStringLiteral("parameters"), compiled.parameters);
    manifest->insert(QStringLiteral("texts"), compiled.texts);
    return true;
}

ProceduralAuthoringService::Result fork(AppController *app, const SceneTemplate &item)
{
    ProceduralAuthoringService::Result failed;
    failed.code = QStringLiteral("io_error");
    if (!app->sceneGraph()->flush()) {
        failed.message = QCoreApplication::translate("SceneTemplateService", "The open 3D scene could not be saved");
        return failed;
    }
    const auto listed = ProceduralPackageStore::packageFiles(item.package.packageDir);
    if (!listed) {
        failed.message = listed.error();
        return failed;
    }
    static const QStringList kText{QStringLiteral("lua"), QStringLiteral("vert"), QStringLiteral("frag"), QStringLiteral("glsl")};
    static const QStringList kIgnored{QStringLiteral("json"), QStringLiteral("txt"), QStringLiteral("md")};
    QJsonObject manifest;
    QMap<QString, QString> files;
    QMap<QString, QString> assets; // the thumbnail too, which the package lists of the project show
    for (const QFileInfo &info : *listed) {
        const QString name = info.fileName();
        const QString suffix = info.suffix().toLower();
        const bool isManifest = name == QLatin1String("procedural.json");
        const bool isText = isManifest || name == ProceduralSceneFile::fileName() || kText.contains(suffix);
        if (!isText) {
            if (!kIgnored.contains(suffix))
                assets.insert(name, info.absoluteFilePath());
            continue;
        }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            failed.message = file.errorString();
            return failed;
        }
        if (isManifest)
            manifest = QJsonDocument::fromJson(file.readAll()).object();
        else
            files.insert(name, QString::fromUtf8(file.readAll()));
    }
    manifest.insert(QStringLiteral("displayName"), item.package.displayName);
    manifest.insert(QStringLiteral("description"), item.package.description);
    manifest.remove(QStringLiteral("order")); // of the gallery
    if (item.state == ProceduralSceneFile::State::Graph && !compileGraph(item, &manifest, &files, &failed.message)) {
        failed.code = QStringLiteral("lua_error");
        return failed;
    }
    const Project &project = *app->project();
    const auto made = ProceduralAuthoringService::create(uniqueSlug(item.package.id), manifest, files,
                                                         QSize(project.width(), project.height()), assets);
    if (made.ok)
        app->projectFile()->packagesEdited();
    return made;
}

} // namespace

QList<SceneTemplate> sceneTemplates()
{
    QList<SceneTemplate> out = sceneTemplateCatalog();
    for (SceneTemplate &item : out) {
        item.package.displayName = translated(item.package.displayName);
        item.package.description = translated(item.package.description);
        for (EffectParamSpec &spec : item.package.parameters)
            spec.label = translated(spec.label);
    }
    for (const ProceduralPackage &package : libraryProcedurals()) {
        if (ProceduralPackageStore::isUserPackageDir(package.packageDir))
            out.append({package, SceneTemplate::Source::Library, ProceduralSceneFile::state(package.packageDir)});
    }
    return out;
}

bool matchesTemplate(const SceneTemplate &item, const QString &query)
{
    const QString wanted = query.trimmed();
    const auto has = [&](const QString &text) { return text.contains(wanted, Qt::CaseInsensitive); };
    const ProceduralPackage &package = item.package;
    return has(package.displayName) || has(package.description) || has(package.category)
        || std::any_of(package.keywords.cbegin(), package.keywords.cend(), has);
}

SceneTemplateResult addTemplate(AppController *app, const QString &templateId, const SceneTemplateOptions &options)
{
    const std::optional<SceneTemplate> item = findTemplate(templateId);
    if (!item)
        return noTemplate(templateId);
    ProceduralClipOptions clip;
    clip.duration = options.duration;
    clip.name = options.name;
    for (auto it = options.params.cbegin(); it != options.params.cend(); ++it) {
        const auto &known = item->package.parameters;
        // Before a package is made for nothing.
        if (std::none_of(known.cbegin(), known.cend(), [&](const EffectParamSpec &spec) { return spec.key == it.key(); })) {
            return failure(QStringLiteral("bad_args"),
                           QCoreApplication::translate("SceneTemplateService", "unknown param \"%1\"").arg(it.key()));
        }
        clip.params.append(KeyValueEntry{it.key(), it.value()});
    }
    const auto made = fork(app, *item);
    if (!made.ok)
        return failure(made);
    const ProceduralClipResult added = app->addProceduralClip(made.id, options.track, options.at, clip);
    if (!added.ok) {
        ProceduralAuthoringService::remove(made.id);
        app->projectFile()->packagesEdited();
        return failure(QStringLiteral("bad_args"), added.error);
    }
    return {true, {}, {}, made.id, added.id, added.track, added.index};
}

SceneTemplateResult replaceWithTemplate(AppController *app, int track, int index, const QString &templateId)
{
    const QList<Track> &tracks = app->project()->tracks();
    const bool valid = track >= 0 && track < tracks.size() && index >= 0 && index < tracks.at(track).clips.size();
    if (!valid || tracks.at(track).clips.at(index).type != ClipType::Procedural) {
        return failure(QStringLiteral("bad_args"),
                       QCoreApplication::translate("SceneTemplateService", "The clip is not a 3D scene"));
    }
    const std::optional<SceneTemplate> item = findTemplate(templateId);
    if (!item)
        return noTemplate(templateId);
    const Clip clip = tracks.at(track).clips.at(index);
    const ProceduralPackage before = proceduralForId(clip.procedural.packageId);
    const auto made = fork(app, *item);
    if (!made.ok)
        return failure(made);
    const QString name = clip.name == before.displayName ? item->package.displayName : clip.name;
    app->setProceduralPackage(track, index, made.id, false, name);
    return {true, {}, {}, made.id, clip.id, track, index};
}

} // namespace drift::scenegraph
