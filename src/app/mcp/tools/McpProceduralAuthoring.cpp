#include "app/mcp/tools/McpProceduralAuthoring.h"

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/mcp/ViewJson.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneTemplateService.h"
#include "core/edit/TimelineOps.h"
#include "core/project/Project.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/procedural/ProceduralMaterials.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QFile>

namespace drift::mcp::procedural {
namespace {

QString paramType(const EffectParamSpec &spec)
{
    if (spec.isBoolean())
        return QStringLiteral("bool");
    if (spec.isColor())
        return QStringLiteral("color");
    if (spec.isVec2())
        return QStringLiteral("vec2");
    if (spec.isRegion())
        return QStringLiteral("region");
    if (spec.isEnum())
        return QStringLiteral("enum");
    if (spec.isInt())
        return QStringLiteral("int");
    return QStringLiteral("float");
}

QJsonArray paramsJson(const ProceduralPackage &pkg)
{
    QJsonArray params;
    for (const EffectParamSpec &spec : pkg.parameters) {
        params.append(QJsonObject{{QStringLiteral("key"), spec.key},
                                  {QStringLiteral("label"), spec.label},
                                  {QStringLiteral("type"), paramType(spec)},
                                  {QStringLiteral("min"), spec.min},
                                  {QStringLiteral("max"), spec.max},
                                  {QStringLiteral("default"), QJsonValue::fromVariant(spec.defaultVariant())}});
    }
    return params;
}

QSize canvasOf(AppController *controller, std::optional<int> width, std::optional<int> height)
{
    const int w = width.value_or(controller ? controller->project()->width() : 1920);
    const int h = height.value_or(controller ? controller->project()->height() : 1080);
    return QSize(qBound(16, w, 8192), qBound(16, h, 8192));
}

// As a script writes it: a number, or a list for a vector.
QJsonValue uniformJson(const float *values, int count)
{
    // Through the shortest decimal, or 0.3f would read 0.30000001192092896.
    const auto number = [](float v) { return QString::number(double(v), 'g', 6).toDouble(); };
    if (count == 1)
        return number(values[0]);
    QJsonArray out;
    for (int i = 0; i < count; ++i)
        out.append(number(values[i]));
    return out;
}

// The files of a graph the user has open are behind it by up to a second.
void flushSceneGraph(AppController *controller)
{
    if (controller)
        controller->sceneGraph()->flush();
}

// Packages are saved with the project, so writing one leaves it unsaved.
QJsonObject edited(AppController *controller, const ProceduralAuthoringService::Result &result)
{
    if (result.ok && controller)
        controller->projectFile()->packagesEdited();
    if (controller && result.code == QLatin1String("untrusted_scene_code"))
        controller->projectFile()->refreshSceneCode();
    return result.toJson();
}

} // namespace

QJsonObject guide()
{
    // The guide is docs/procedural.md itself, compiled in, so the tool and the docs cannot drift.
    QFile file(QStringLiteral(":/docs/procedural.md"));
    if (!file.open(QIODevice::ReadOnly))
        return err("io_error", QStringLiteral("the embedded procedural guide is missing"));
    return ok({{QStringLiteral("guide"), QString::fromUtf8(file.readAll())}});
}

QJsonObject list()
{
    QJsonArray rows;
    for (const ProceduralPackage &pkg : proceduralCatalog()) {
        QJsonObject row{{QStringLiteral("id"), pkg.id},
                        {QStringLiteral("name"), pkg.displayName},
                        {QStringLiteral("description"), pkg.description},
                        {QStringLiteral("category"), pkg.category},
                        {QStringLiteral("shaders"), QJsonArray::fromStringList(pkg.shaders.keys())},
                        {QStringLiteral("params"), paramsJson(pkg)}};
        if (ProceduralAuthoringService::isUserDir(pkg.packageDir)) {
            row.insert(QStringLiteral("user"), true);
            row.insert(QStringLiteral("scope"), ProceduralAuthoringService::isProjectDir(pkg.packageDir)
                                                    ? QStringLiteral("project") : QStringLiteral("library"));
        }
        if (pkg.codeWithheld)
            row.insert(QStringLiteral("waitingForPermission"), true);
        rows.append(row);
    }
    return ok({{QStringLiteral("procedurals"), rows}});
}

QJsonObject materialPresets()
{
    QJsonArray materials;
    for (const ProceduralMaterial &material : proceduralMaterials()) {
        QJsonArray params;
        for (const ProceduralMaterialParam &param : material.params) {
            QJsonObject row{{QStringLiteral("key"), QString::fromLatin1(param.name)},
                            {QStringLiteral("type"), param.components == 0   ? QStringLiteral("texture")
                                                     : param.components == 1 ? QStringLiteral("float")
                                                     : param.components == 3 ? QStringLiteral("vec3")
                                                                             : QStringLiteral("color")},
                            {QStringLiteral("description"), QString::fromLatin1(param.description)}};
            if (param.components > 0)
                row.insert(QStringLiteral("default"), uniformJson(param.value.data(), param.components));
            params.append(row);
        }
        materials.append(QJsonObject{{QStringLiteral("name"), QString::fromLatin1(material.name)},
                                     {QStringLiteral("description"), QString::fromLatin1(material.description)},
                                     {QStringLiteral("params"), params}});
    }
    QJsonArray presets;
    for (const ProceduralMaterialPreset &preset : proceduralMaterialPresets()) {
        QJsonObject values;
        for (const auto &[name, value] : preset.values)
            values.insert(QString::fromLatin1(name), uniformJson(value.data(), int(value.size())));
        presets.append(QJsonObject{{QStringLiteral("name"), QString::fromLatin1(preset.name)},
                                   {QStringLiteral("description"), QString::fromLatin1(preset.description)},
                                   {QStringLiteral("material"), QString::fromLatin1(preset.material)},
                                   {QStringLiteral("values"), values}});
    }
    return ok({{QStringLiteral("presets"), presets}, {QStringLiteral("materials"), materials}});
}

QJsonObject create(AppController *controller, const CreateProceduralArgs &args)
{
    flushSceneGraph(controller);
    return edited(controller,
                  ProceduralAuthoringService::create(args.slug, QJsonObject::fromVariantMap(args.manifest), args.files,
                                                     canvasOf(nullptr, std::nullopt, std::nullopt),
                                                     args.assets.value_or(QMap<QString, QString>())));
}

QJsonObject update(AppController *controller, const UpdateProceduralArgs &args)
{
    flushSceneGraph(controller);
    const QString id = args.id.trimmed();
    QMap<QString, QString> files = args.files.value_or(QMap<QString, QString>());
    const std::vector<ProceduralEditArgs> edits = args.edits.value_or(std::vector<ProceduralEditArgs>());
    if (!edits.empty()) {
        const ProceduralAuthoringService::Source current = ProceduralAuthoringService::getSource(id);
        if (!current.ok)
            return err(current.code.toUtf8().constData(), current.message);
        for (size_t i = 0; i < edits.size(); ++i) {
            const ProceduralEditArgs &edit = edits[i];
            if (edit.file.isEmpty() || edit.old.isEmpty())
                return err("bad_args", QStringLiteral("edits[%1] needs file, a non-empty old and a string new").arg(i));
            if (!files.contains(edit.file) && !current.files.contains(edit.file))
                return err("bad_args", QStringLiteral("edits[%1]: file \"%2\" does not exist in the package").arg(i).arg(edit.file));
            QString &text = files.contains(edit.file) ? files[edit.file] : (files[edit.file] = current.files.value(edit.file));
            const qsizetype found = text.count(edit.old);
            if (found != 1) {
                return err("bad_args", QStringLiteral("edits[%1] (%2): old text matched %3 times, it must match exactly once; nothing was written")
                                           .arg(i).arg(edit.file).arg(found));
            }
            text.replace(text.indexOf(edit.old), edit.old.size(), edit.new_);
        }
    }
    std::optional<QJsonObject> manifest;
    if (args.manifest)
        manifest = QJsonObject::fromVariantMap(*args.manifest);
    QStringList remove;
    for (const QString &name : args.remove_files.value_or(std::vector<QString>()))
        remove.append(name);
    return edited(controller,
                  ProceduralAuthoringService::update(id, manifest, files, remove, canvasOf(nullptr, std::nullopt, std::nullopt),
                                                     args.assets.value_or(QMap<QString, QString>())));
}

QJsonObject source(AppController *controller, const GetProceduralSourceArgs &args)
{
    flushSceneGraph(controller);
    const QString id = args.id.trimmed();
    const ProceduralAuthoringService::Source src = ProceduralAuthoringService::getSource(id);
    if (!src.ok)
        return err(src.code.toUtf8().constData(), src.message);
    QJsonObject files;
    for (auto it = src.files.cbegin(); it != src.files.cend(); ++it)
        files.insert(it.key(), it.value());
    QJsonArray assets;
    for (const ProceduralAssetFile &asset : src.assets)
        assets.append(QJsonObject{{QStringLiteral("name"), asset.name}, {QStringLiteral("size"), asset.size}});
    QJsonObject reply{{QStringLiteral("id"), id},
                      {QStringLiteral("user"), src.user},
                      {QStringLiteral("state"), ProceduralSceneFile::stateName(src.state)},
                      {QStringLiteral("manifest"), src.manifest},
                      {QStringLiteral("files"), files},
                      {QStringLiteral("assets"), assets}};
    if (src.user && controller)
        reply.insert(QStringLiteral("uses"), ProceduralAuthoringService::usesInProject(*controller->project(), id));
    return ok(reply);
}

QJsonObject remove(AppController *controller, const DeleteProceduralArgs &args)
{
    flushSceneGraph(controller);
    const QString id = args.id.trimmed();
    const int uses = controller ? ProceduralAuthoringService::usesInProject(*controller->project(), id) : 0;
    if (uses > 0 && !args.force.value_or(false)) {
        QJsonObject e = err("in_use", QStringLiteral("%1 is used %2 time(s) in this project; those clips keep their "
                                                     "data but render nothing once it is gone. Pass force:true to "
                                                     "delete anyway").arg(id).arg(uses));
        e.insert(QStringLiteral("uses"), uses);
        return e;
    }
    QJsonObject out = edited(controller, ProceduralAuthoringService::remove(id));
    if (out.value(QStringLiteral("ok")).toBool()) {
        out.insert(QStringLiteral("deleted"), true);
        out.insert(QStringLiteral("uses"), uses);
    }
    return out;
}

QJsonObject saveToLibrary(AppController *controller, const SaveProceduralToLibraryArgs &args)
{
    flushSceneGraph(controller);
    const ProceduralAuthoringService::Result result =
        ProceduralAuthoringService::saveToLibrary(args.id.trimmed(), args.overwrite.value_or(false));
    if (result.ok && controller)
        emit controller->projectFile()->packagesChanged();
    return result.toJson();
}

QStringList waitingForPermission()
{
    QStringList ids;
    for (const ProceduralPackage &pkg : withheldProcedurals())
        ids.append(pkg.id);
    return ids;
}

QJsonObject acceptSceneCode(AppController *controller, const AcceptSceneCodeArgs &args)
{
    if (!args.user_agreed)
        return err("bad_args", QStringLiteral("ask the user whether to run this project's 3D scene code, then pass user_agreed:true"));
    const QStringList ids = waitingForPermission();
    if (controller)
        controller->projectFile()->acceptSceneCode();
    return ok({{QStringLiteral("accepted"), QJsonArray::fromStringList(ids)}});
}

QJsonObject add(AppController *controller, const AddProceduralArgs &args)
{
    flushSceneGraph(controller);
    const QString id = args.id.trimmed();
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("id required - call list_procedurals"));
    if (!hasProcedural(id))
        return err("not_found", QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id));
    const double at = args.at.value_or(controller->playheadSeconds());
    drift::ProceduralClipOptions opts;
    opts.duration = args.duration.value_or(0.0);
    opts.seed = args.seed.value_or(0);
    opts.name = args.name.value_or(QString());
    const QVariantMap params = args.params.value_or(QVariantMap());
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        opts.params.append(drift::KeyValueEntry{it.key(), it.value()});
    const drift::ProceduralClipResult reply = controller->addProceduralClip(
        id, args.track.value_or(-1), at, opts);
    if (!reply.ok)
        return err("bad_args", reply.error);
    QJsonObject out = drift::json::toObject(reply);
    out.remove(QStringLiteral("error"));
    out.insert(QStringLiteral("n"), 1);
    return out;
}

QJsonObject templates(const ListSceneTemplatesArgs &args)
{
    QJsonArray rows;
    for (const SceneTemplate &item : drift::scenegraph::sceneTemplates()) {
        const ProceduralPackage &pkg = item.package;
        if (!drift::scenegraph::matchesTemplate(item, args.query.value_or(QString()))
            || (args.category && pkg.category != *args.category))
            continue;
        const QString source = item.source == SceneTemplate::Source::Library ? QStringLiteral("library")
                               : item.source == SceneTemplate::Source::Addon ? QStringLiteral("addon")
                                                                             : QStringLiteral("bundled");
        rows.append(QJsonObject{{QStringLiteral("id"), pkg.id},
                                {QStringLiteral("name"), pkg.displayName},
                                {QStringLiteral("description"), pkg.description},
                                {QStringLiteral("category"), pkg.category},
                                {QStringLiteral("source"), source},
                                {QStringLiteral("state"), ProceduralSceneFile::stateName(item.state)},
                                {QStringLiteral("keywords"), QJsonArray::fromStringList(pkg.keywords)},
                                {QStringLiteral("params"), paramsJson(pkg)}});
    }
    return ok({{QStringLiteral("templates"), rows}});
}

QJsonObject addTemplate(AppController *controller, const AddSceneTemplateArgs &args)
{
    drift::scenegraph::SceneTemplateOptions options;
    options.track = args.track.value_or(-1);
    options.at = args.at.value_or(-1.0);
    options.duration = args.duration.value_or(0.0);
    options.name = args.name.value_or(QString());
    options.params = args.params.value_or(QVariantMap());
    const auto added = drift::scenegraph::addTemplate(controller, args.template_, options);
    if (!added.ok)
        return err(added.code.toUtf8().constData(), added.message);
    return ok({{QStringLiteral("package"), added.packageId},
               {QStringLiteral("clip"), added.clipId},
               {QStringLiteral("track"), added.track},
               {QStringLiteral("index"), added.index}});
}

QJsonObject replaceTemplate(AppController *controller, const ReplaceSceneTemplateArgs &args, int track, int index)
{
    const auto replaced = drift::scenegraph::replaceWithTemplate(controller, track, index, args.template_);
    if (!replaced.ok)
        return err(replaced.code.toUtf8().constData(), replaced.message);
    return ok({{QStringLiteral("package"), replaced.packageId}});
}

QJsonObject evaluate(AppController *controller, const EvaluateProceduralArgs &args, const drift::Clip *clip)
{
    flushSceneGraph(controller);
    ProceduralAuthoringService::EvaluateRequest request;
    const drift::Project *project = controller ? controller->project() : nullptr;
    if (project)
        request.canvas = QSize(project->width(), project->height());
    if (args.width || args.height)
        request.canvas = canvasOf(controller, args.width, args.height);
    request.frameRate = project && project->fps() > 0 ? int(std::lround(project->fps())) : 30;
    request.seed = args.seed.value_or(0);
    const double t = args.t.value_or(clip ? usToSeconds(clip->timelineStart) : 0.0);
    request.timeSeconds = t;

    if (clip) {
        if (clip->type != ClipType::Procedural)
            return err("type_mismatch", QStringLiteral("clip is not a procedural clip"));
        const TimeUs timelineUs = secondsToUs(t);
        const TimeUs clipTimeUs = qMax<TimeUs>(0, timelineUs - clip->timelineStart);
        request.packageId = clip->procedural.packageId;
        request.parameters = clip->procedural.resolvedAt(clipTimeUs).parameters;
        request.seed = clip->procedural.seed;
        request.timeSeconds = usToSeconds(clip->timelineToSourceUs(timelineUs));
        const QSizeF size(request.canvas.width(), request.canvas.height());
        request.camera = defaultSceneCamera(size);
        if (const Clip *cameraClip = cameraClipAt(project->tracks(), timelineUs))
            request.camera = sceneCameraFromClip(*cameraClip, timelineUs, 1.0, size);
    } else {
        request.packageId = args.id.value_or(QString()).trimmed();
        if (request.packageId.isEmpty())
            return err("bad_args", QStringLiteral("id (package) or clip required"));
    }

    const QVariantMap overrides = args.params.value_or(QVariantMap());
    const ProceduralPackage pkg = proceduralForId(request.packageId);
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
        bool known = false;
        for (const EffectParamSpec &spec : pkg.parameters)
            known = known || spec.key == it.key() || it.key().startsWith(spec.key + QLatin1Char('.'));
        if (pkg.valid && !known)
            return err("bad_args", QStringLiteral("%1 has no param \"%2\" - see list_procedurals").arg(request.packageId, it.key()));
        request.parameters.insert(it.key(), it.value());
    }

    const ProceduralAuthoringService::EvaluateResult result = ProceduralAuthoringService::evaluate(request);
    return result.toJson();
}

} // namespace drift::mcp::procedural
