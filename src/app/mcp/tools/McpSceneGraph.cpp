#include "app/mcp/tools/McpSceneGraph.h"

#include "app/editor/AppController.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneRegistry.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/procedural/ProceduralScene.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace drift::mcp::scenegraph {

using namespace drift::scenegraph;

namespace {

QJsonObject socketRow(const SocketDef &socket, bool input)
{
    QJsonObject row{{QStringLiteral("id"), socket.id}, {QStringLiteral("type"), socketTypeName(socket.type)}};
    if (!input)
        return row;
    if (socket.def.isValid())
        row.insert(QStringLiteral("default"), QJsonValue::fromVariant(socket.def));
    if (socket.type == SocketType::Number || socket.type == SocketType::Vec3) {
        if (std::isfinite(socket.min))
            row.insert(QStringLiteral("min"), socket.min);
        if (std::isfinite(socket.max))
            row.insert(QStringLiteral("max"), socket.max);
        row.insert(QStringLiteral("soft"), QJsonArray{socket.softMin, socket.softMax});
    }
    if (socket.integer)
        row.insert(QStringLiteral("integer"), true);
    if (socket.list)
        row.insert(QStringLiteral("list"), true);
    if (socket.required)
        row.insert(QStringLiteral("required"), true);
    if (!socket.unit.isEmpty())
        row.insert(QStringLiteral("unit"), socket.unit);
    return row;
}

QJsonObject optionRow(const OptionDef &option)
{
    static const char *const kKinds[] = {"choice", "toggle", "model", "image", "code", "sockets", "text", "font", "number"};
    QJsonObject row{{QStringLiteral("id"), option.id},
                    {QStringLiteral("kind"), QString::fromLatin1(kKinds[int(option.kind)])}};
    if (option.def.isValid())
        row.insert(QStringLiteral("default"), QJsonValue::fromVariant(option.def));
    QJsonArray choices;
    for (const OptionChoice &choice : option.choices)
        choices.append(QJsonValue::fromVariant(choice.value));
    if (!choices.isEmpty())
        row.insert(QStringLiteral("choices"), choices);
    if (option.kind == OptionKind::Number) {
        row.insert(QStringLiteral("min"), option.min);
        row.insert(QStringLiteral("max"), option.max);
    }
    return row;
}

QJsonArray conversions()
{
    static const SocketType kTypes[] = {SocketType::Geometry, SocketType::Points,   SocketType::Clones,
                                        SocketType::Field,    SocketType::Material, SocketType::Light,
                                        SocketType::Environment, SocketType::Camera, SocketType::Number,
                                        SocketType::Vec3,     SocketType::Color,    SocketType::Bool};
    QJsonArray out;
    for (const SocketType from : kTypes) {
        for (const SocketType to : kTypes) {
            if (from != to && socketsConnect(from, to))
                out.append(QJsonArray{socketTypeName(from), socketTypeName(to)});
        }
    }
    return out;
}

QJsonArray errorRows(const QList<NodeError> &errors)
{
    QJsonArray out;
    for (const NodeError &error : errors) {
        QJsonObject row{{QStringLiteral("code"), error.code}, {QStringLiteral("message"), error.message}};
        if (!error.node.isEmpty())
            row.insert(QStringLiteral("node"), error.node);
        if (!error.input.isEmpty())
            row.insert(QStringLiteral("input"), error.input);
        if (error.line > 0)
            row.insert(QStringLiteral("line"), error.line);
        out.append(row);
    }
    return out;
}

QJsonObject statsJson(const ProceduralScene &scene)
{
    return {{QStringLiteral("meshCount"), double(scene.stats.meshCount)},
            {QStringLiteral("vertexCount"), double(scene.stats.vertexCount)},
            {QStringLiteral("instanceCount"), double(scene.stats.instanceCount)},
            {QStringLiteral("triangleCount"), double(scene.stats.triangleCount)},
            {QStringLiteral("elapsedMs"), scene.stats.elapsedMs}};
}

QJsonObject error(const QString &code, const QString &message)
{
    return err(code.toUtf8().constData(), message);
}

QJsonObject error(const EditResult &result)
{
    QJsonObject out = error(result.code, result.message);
    if (result.opIndex >= 0)
        out.insert(QStringLiteral("op"), result.opIndex);
    return out;
}

QJsonObject notAllowed(const QString &id)
{
    return err("untrusted_scene_code",
               QStringLiteral("The code of %1 came with the project, or was changed outside Drift, and the user has not "
                              "allowed it to run. Ask, then call accept_scene_code").arg(id));
}

QJsonObject noPackage(const QString &id)
{
    return err("not_found", QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id));
}

QString stateName(SceneGraphSession::State state)
{
    switch (state) {
    case SceneGraphSession::State::Graph: return QStringLiteral("graph");
    case SceneGraphSession::State::Script: return QStringLiteral("script");
    default: return QStringLiteral("changed_outside");
    }
}

QString scopeName(SceneGraphSession::Scope scope)
{
    switch (scope) {
    case SceneGraphSession::Scope::Project: return QStringLiteral("project");
    case SceneGraphSession::Scope::Library: return QStringLiteral("library");
    case SceneGraphSession::Scope::Addon: break;
    }
    return QStringLiteral("addon");
}

// Every field an op can have, whether this one has it, and which ops take it. Needed ones in capitals.
struct FieldRule
{
    const char *name;
    bool given;
    const char *takenBy;
};

// What is wrong with the op's fields, or an empty string.
QString checkFields(const SceneGraphOpArgs &op, const QString &name)
{
    const FieldRule rules[] = {
        {"type", op.type.has_value(), "ADD"},
        {"node", op.node.has_value(), "add SET REMOVE MOVE"},
        {"title", op.title.has_value(), "add set"},
        {"inputs", op.inputs.has_value(), "add set"},
        {"options", op.options.has_value(), "add set"},
        {"x", op.x.has_value(), "add MOVE"},
        {"y", op.y.has_value(), "add MOVE"},
        {"from", op.from.has_value(), "CONNECT disconnect"},
        {"to", op.to.has_value(), "CONNECT DISCONNECT"},
        {"index", op.index.has_value(), "connect"},
        {"input", op.input.has_value(), "EXPOSE"},
        {"key", op.key.has_value(), "expose UNEXPOSE"},
        {"label", op.label.has_value(), "expose"},
        {"group", op.group.has_value(), "expose"},
        {"min", op.min.has_value(), "expose"},
        {"max", op.max.has_value(), "expose"},
        {"step", op.step.has_value(), "expose"},
        {"force", op.force.has_value(), "set remove unexpose"},
    };
    for (const FieldRule &rule : rules) {
        const QStringList takenBy = QString::fromLatin1(rule.takenBy).split(QLatin1Char(' '));
        const bool needed = takenBy.contains(name.toUpper());
        if (needed && !rule.given)
            return QStringLiteral("%1 needs \"%2\"").arg(name, QLatin1String(rule.name));
        if (rule.given && !needed && !takenBy.contains(name))
            return QStringLiteral("%1 takes no \"%2\"").arg(name, QLatin1String(rule.name));
    }
    return {};
}

QString opName(SceneGraphOpKind kind)
{
    switch (kind) {
    case SceneGraphOpKind::add: return QStringLiteral("add");
    case SceneGraphOpKind::set: return QStringLiteral("set");
    case SceneGraphOpKind::remove: return QStringLiteral("remove");
    case SceneGraphOpKind::connect: return QStringLiteral("connect");
    case SceneGraphOpKind::disconnect: return QStringLiteral("disconnect");
    case SceneGraphOpKind::expose: return QStringLiteral("expose");
    case SceneGraphOpKind::unexpose: return QStringLiteral("unexpose");
    case SceneGraphOpKind::move: break;
    }
    return QStringLiteral("move");
}

SceneOp::Kind opKind(SceneGraphOpKind kind)
{
    switch (kind) {
    case SceneGraphOpKind::add: return SceneOp::Kind::Add;
    case SceneGraphOpKind::set: return SceneOp::Kind::Set;
    case SceneGraphOpKind::remove: return SceneOp::Kind::Remove;
    case SceneGraphOpKind::connect: return SceneOp::Kind::Connect;
    case SceneGraphOpKind::disconnect: return SceneOp::Kind::Disconnect;
    case SceneGraphOpKind::expose: return SceneOp::Kind::Expose;
    case SceneGraphOpKind::unexpose: return SceneOp::Kind::Unexpose;
    case SceneGraphOpKind::move: break;
    }
    return SceneOp::Kind::Move;
}

// False with `failure` set when an op has the wrong fields.
bool readOps(const std::vector<SceneGraphOpArgs> &args, QList<SceneOp> *ops, QJsonObject *failure)
{
    for (size_t i = 0; i < args.size(); ++i) {
        const SceneGraphOpArgs &a = args[i];
        if (const QString problem = checkFields(a, opName(a.op)); !problem.isEmpty()) {
            *failure = err("bad_args", QStringLiteral("ops[%1]: %2").arg(i).arg(problem));
            failure->insert(QStringLiteral("op"), int(i));
            return false;
        }
        SceneOp op;
        op.kind = opKind(a.op);
        op.type = a.type.value_or(QString());
        op.node = a.node.value_or(QString());
        op.title = a.title;
        op.inputs = a.inputs.value_or(QVariantMap());
        op.options = a.options.value_or(QVariantMap());
        op.x = a.x;
        op.y = a.y;
        op.from = a.from.value_or(QString());
        op.to = a.to.value_or(QString());
        op.index = a.index;
        op.input = a.input.value_or(QString());
        op.key = a.key.value_or(QString());
        op.label = a.label;
        op.group = a.group;
        op.min = a.min;
        op.max = a.max;
        op.step = a.step;
        op.force = a.force.value_or(false);
        ops->append(op);
    }
    return true;
}

} // namespace

QJsonObject nodes(const ListSceneNodesArgs &args)
{
    const QString type = args.type.value_or(QString()).trimmed();
    const QString category = args.category.value_or(QString()).trimmed();
    if (!type.isEmpty() && !nodeDef(type))
        return err("unknown_type", QStringLiteral("There is no node type \"%1\" - call list_scene_nodes without arguments").arg(type));

    QJsonArray rows;
    QStringList categories;
    for (const NodeDef &def : allNodeDefs()) {
        if (!categories.contains(def.category))
            categories.append(def.category);
        if ((!type.isEmpty() && def.type != type) || (!category.isEmpty() && def.category != category))
            continue;
        QJsonObject row{{QStringLiteral("type"), def.type},
                        {QStringLiteral("label"), def.label},
                        {QStringLiteral("category"), def.category},
                        {QStringLiteral("description"), def.description}};
        if (!type.isEmpty() || !category.isEmpty()) {
            QJsonArray inputs;
            QJsonArray outputs;
            QJsonArray options;
            for (const SocketDef &socket : def.inputs)
                inputs.append(socketRow(socket, true));
            for (const SocketDef &socket : def.outputs)
                outputs.append(socketRow(socket, false));
            for (const OptionDef &option : def.options)
                options.append(optionRow(option));
            row.insert(QStringLiteral("inputs"), inputs);
            row.insert(QStringLiteral("outputs"), outputs);
            row.insert(QStringLiteral("options"), options);
        }
        rows.append(row);
    }
    if (!category.isEmpty() && !categories.contains(category))
        return err("bad_args", QStringLiteral("category must be one of %1").arg(categories.join(QStringLiteral(", "))));
    return ok({{QStringLiteral("nodes"), rows}, {QStringLiteral("conversions"), conversions()}});
}

QJsonObject get(AppController *controller, const SceneGraphGetArgs &args)
{
    QString id = args.id.value_or(QString()).trimmed();
    const QString clipId = args.clip.value_or(QString()).trimmed();
    if (id.isEmpty() == clipId.isEmpty())
        return err("bad_args", QStringLiteral("Give either id or clip"));
    if (!clipId.isEmpty()) {
        bool found = false;
        controller->project()->forEachTrackList([&](const QList<Track> &tracks) {
            for (const Track &track : tracks) {
                for (const Clip &clip : track.clips) {
                    if (clip.id != clipId)
                        continue;
                    found = true;
                    if (clip.type == ClipType::Procedural)
                        id = clip.procedural.packageId;
                }
            }
        });
        if (!found)
            return err("not_found", QStringLiteral("No clip with id %1").arg(clipId));
        if (id.isEmpty())
            return err("type_mismatch", QStringLiteral("clip is not a procedural clip"));
    }

    std::unique_ptr<SceneGraphSession> temporary;
    SceneGraphSession *session = controller->sceneGraph()->acquire(id, &temporary);
    if (!session)
        return noPackage(id);
    if (temporary && !clipId.isEmpty())
        session->setClip(clipId);
    session->settle();

    const SceneDoc &doc = session->document();
    const QJsonObject scene = doc.nodes.isEmpty() ? QJsonObject() : QJsonDocument::fromJson(writeScene(doc)).object();
    QJsonArray nodeRows = scene.value(QStringLiteral("nodes")).toArray();
    QJsonArray links = scene.value(QStringLiteral("links")).toArray();
    QJsonArray exposed = scene.value(QStringLiteral("exposed")).toArray();
    if (args.nodes) {
        QSet<QString> wanted;
        for (const QString &node : *args.nodes) {
            if (!doc.node(node))
                return err("not_found", QStringLiteral("There is no node \"%1\"").arg(node));
            wanted.insert(node);
        }
        const auto owner = [](const QJsonValue &row, const char *key) {
            return row.toObject().value(QLatin1String(key)).toString().section(QLatin1Char('.'), 0, 0);
        };
        const auto keep = [](QJsonArray &rows, const auto &predicate) {
            QJsonArray kept;
            for (const QJsonValue &row : std::as_const(rows)) {
                if (predicate(row))
                    kept.append(row);
            }
            rows = kept;
        };
        keep(nodeRows, [&](const QJsonValue &row) { return wanted.contains(owner(row, "id")); });
        keep(links, [&](const QJsonValue &row) { return wanted.contains(owner(row, "from")) || wanted.contains(owner(row, "to")); });
        keep(exposed, [&](const QJsonValue &row) { return wanted.contains(owner(row, "input")); });
    }

    QList<NodeError> errors = session->errors();
    if (errors.isEmpty())
        errors = session->liveErrors();
    QJsonObject reply{{QStringLiteral("id"), id},
                      {QStringLiteral("name"), session->packageName()},
                      {QStringLiteral("revision"), session->revision()},
                      {QStringLiteral("state"), stateName(session->state())},
                      {QStringLiteral("scope"), scopeName(session->scope())},
                      {QStringLiteral("uses"), session->clipCount()},
                      {QStringLiteral("published"), !session->behind()},
                      {QStringLiteral("nodes"), nodeRows},
                      {QStringLiteral("links"), links},
                      {QStringLiteral("exposed"), exposed},
                      {QStringLiteral("errors"), errorRows(errors)},
                      {QStringLiteral("warnings"), errorRows(session->warnings())}};
    if (!session->problem().isEmpty())
        reply.insert(QStringLiteral("reason"), session->problem());
    if (!session->codeAllowed())
        reply.insert(QStringLiteral("waitingForPermission"), true);
    if (args.lua.value_or(false))
        reply.insert(QStringLiteral("lua"), QString::fromUtf8(session->lua()));
    return ok(reply);
}

QJsonObject update(AppController *controller, const SceneGraphUpdateArgs &args)
{
    QString id = args.id.value_or(QString()).trimmed();
    if (id.isEmpty() != args.create.has_value())
        return err("bad_args", QStringLiteral("Give either id or create"));
    if (!args.create && !args.ops)
        return err("bad_args", QStringLiteral("ops required"));
    if (args.create && args.revision)
        return err("bad_args", QStringLiteral("revision is for a scene that exists"));
    QList<SceneOp> ops;
    QJsonObject failure;
    if (args.ops && !readOps(*args.ops, &ops, &failure))
        return failure;
    const bool dryRun = args.dry_run.value_or(false);

    SceneGraphService *service = controller->sceneGraph();
    if (args.create) {
        const bool filled = args.create->start.value_or(SceneGraphStart::empty) == SceneGraphStart::default_;
        // Tried first, so that a batch with a mistake leaves no package behind.
        SceneDoc doc = filled ? defaultScene() : emptyScene();
        EditResult tried;
        tried.doc = doc;
        if (args.ops) {
            tried = applyOps(doc, ops);
            if (!tried.ok())
                return error(tried);
        }
        if (dryRun) {
            const QString slug = ProceduralAuthoringService::normalizeSlug(args.create->slug);
            if (slug.isEmpty())
                return err("bad_args", QStringLiteral("slug must be 1-48 of a-z, 0-9, _ (got \"%1\")").arg(args.create->slug));
            if (hasProcedural(QStringLiteral("user.") + slug))
                return err("exists", QStringLiteral("user.%1 already exists - pass it as id, or pick another slug").arg(slug));
            const CompileResult compiled = compile(tried.doc, {});
            return ok({{QStringLiteral("id"), QString(QStringLiteral("user.") + slug)},
                       {QStringLiteral("dry_run"), true},
                       {QStringLiteral("created"), QJsonArray::fromStringList(tried.created)},
                       {QStringLiteral("exposed_keys"), QJsonArray::fromStringList(tried.exposedKeys)},
                       {QStringLiteral("errors"), errorRows(compiled.errors)},
                       {QStringLiteral("warnings"), errorRows(compiled.warnings)}});
        }
        const ProceduralAuthoringService::Result made =
            service->createScene(args.create->slug, args.create->name.value_or(QString()),
                                 filled ? SceneGraphService::Start::Default : SceneGraphService::Start::Empty);
        if (!made.ok)
            return error(made.code, made.message);
        id = made.id;
    }

    std::unique_ptr<SceneGraphSession> temporary;
    SceneGraphSession *session = service->acquire(id, &temporary);
    if (!session)
        return noPackage(id);
    if (args.revision && *args.revision != session->revision()) {
        QJsonObject out = err("conflict", QStringLiteral("The graph has changed since revision %1; read it again with scene_graph_get")
                                              .arg(*args.revision));
        out.insert(QStringLiteral("revision"), session->revision());
        return out;
    }

    if (dryRun) {
        const TryResult tried = session->tryOut(ops);
        if (!tried.edit.ok())
            return error(tried.edit);
        QJsonObject reply{{QStringLiteral("id"), id},
                          {QStringLiteral("dry_run"), true},
                          {QStringLiteral("revision"), session->revision()},
                          {QStringLiteral("created"), QJsonArray::fromStringList(tried.edit.created)},
                          {QStringLiteral("exposed_keys"), QJsonArray::fromStringList(tried.edit.exposedKeys)},
                          {QStringLiteral("runs"), tried.runs},
                          {QStringLiteral("errors"), errorRows(tried.errors)},
                          {QStringLiteral("warnings"), errorRows(tried.warnings)}};
        if (tried.runs)
            reply.insert(QStringLiteral("stats"), statsJson(*tried.scene));
        return ok(reply);
    }

    EditResult result;
    if (args.ops) {
        result = session->apply(ops, {QCoreApplication::translate("SceneGraph", "Edit by an agent"), {}, false});
        if (!result.ok())
            return error(result);
    }
    if (!session->flush()) {
        if (!session->codeAllowed())
            return notAllowed(id);
        return session->state() == SceneGraphSession::State::Graph
                   ? err("io_error", QStringLiteral("The files of %1 could not be written; see the app's last message").arg(id))
                   : err("changed_outside", QStringLiteral("The files of %1 were changed by something else meanwhile, so the edit was not saved").arg(id));
    }
    const bool published = !session->behind();
    QJsonObject reply{{QStringLiteral("id"), id},
                      {QStringLiteral("revision"), session->revision()},
                      {QStringLiteral("created"), QJsonArray::fromStringList(result.created)},
                      {QStringLiteral("exposed_keys"), QJsonArray::fromStringList(result.exposedKeys)},
                      {QStringLiteral("published"), published},
                      {QStringLiteral("errors"), errorRows(session->errors())},
                      {QStringLiteral("warnings"), errorRows(session->warnings())}};
    if (published && session->scene())
        reply.insert(QStringLiteral("stats"), statsJson(*session->scene()));
    return ok(reply);
}

QJsonObject toScript(AppController *controller, const SceneToScriptArgs &args)
{
    const QString id = args.id.trimmed();
    if (id.isEmpty())
        return err("bad_args", QStringLiteral("id required - call list_procedurals"));
    std::unique_ptr<SceneGraphSession> temporary;
    SceneGraphSession *session = controller->sceneGraph()->acquire(id, &temporary);
    if (!session)
        return noPackage(id);
    if (session->state() == SceneGraphSession::State::Script)
        return err("script_scene", QStringLiteral("%1 is a script already").arg(id));
    if (!session->codeAllowed())
        return notAllowed(id);
    if (const auto converted = session->convertToScript(); !converted)
        return session->codeAllowed() ? err("io_error", converted.error()) : notAllowed(id);
    return ok({{QStringLiteral("id"), id}, {QStringLiteral("file"), QStringLiteral("main.lua")}});
}

} // namespace drift::mcp::scenegraph
