#include "app/scenegraph/SceneGraphController.h"

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneRegistry.h"
#include "core/base/Time.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <QColor>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

using namespace drift::scenegraph;

namespace {

constexpr int kLivePollMs = 500;

const QStringList &vectorParts()
{
    static const QStringList parts{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")};
    return parts;
}

SceneOp makeOp(SceneOp::Kind kind, const QString &node = {})
{
    SceneOp op;
    op.kind = kind;
    op.node = node;
    return op;
}

SceneOp setInput(const QString &node, const QString &input, const QVariant &value)
{
    SceneOp op = makeOp(SceneOp::Kind::Set, node);
    op.inputs.insert(input, value);
    return op;
}

QString hexName(const QVariant &value)
{
    const QColor color(value.toString());
    return color.isValid() ? color.name(QColor::HexRgb) : value.toString();
}

QList<double> numbers(const QVariant &value)
{
    QList<double> out;
    const QVariantList list = value.toList();
    for (const QVariant &v : list)
        out << v.toDouble();
    return out;
}

int decimalsFor(double step, bool integer)
{
    if (integer || step >= 1)
        return 0;
    return step >= 0.1 ? 1 : 2;
}

bool isValued(SocketType type)
{
    return type == SocketType::Number || type == SocketType::Vec3 || type == SocketType::Color || type == SocketType::Bool;
}

} // namespace

SceneGraphController::SceneGraphController(AppController *app, ProceduralEditorController *editor, QObject *parent)
    : NodeGraphController(parent)
    , m_app(app)
    , m_editor(editor)
    , m_service(app->sceneGraph())
{
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(0);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (std::exchange(m_rebuild, false))
            rebuild();
        bump();
    });
    m_live.setInterval(kLivePollMs);
    connect(&m_live, &QTimer::timeout, this, &SceneGraphController::pollLive);

    connect(m_service, &SceneGraphService::sessionChanged, this, &SceneGraphController::attachSession);
    connect(this, &NodeGraphController::selectionChanged, this, [this] {
        if (m_session)
            m_session->setSelection(selection());
    });
    connect(m_app, &AppController::selectionChanged, this, &SceneGraphController::follow);
    connect(m_app, &AppController::selectedClipDataChanged, this, [this] {
        follow();
        scheduleRefresh();
    });
    connect(m_app, &AppController::playheadSecondsChanged, this, [this] {
        // Only an animated clip's values move with the playhead.
        const drift::Clip *shown = clip();
        if (shown && shown->procedural.isAnimated())
            scheduleRefresh();
    });
    attachSession();
}

SceneGraphSession *SceneGraphController::session() const
{
    return m_session.data();
}

void SceneGraphController::watch(QObject *viewer)
{
    if (!viewer || m_viewers.contains(viewer))
        return;
    m_viewers.append(viewer);
    connect(viewer, &QObject::destroyed, this, [this] {
        m_viewers.removeIf([](const QPointer<QObject> &p) { return p.isNull(); });
        if (m_viewers.isEmpty())
            m_live.stop();
    });
    m_live.start();
    follow();
}

void SceneGraphController::follow()
{
    if (m_viewers.isEmpty())
        return;
    const QList<drift::Track> &tracks = m_app->project()->tracks();
    const int t = m_app->selectedTrack();
    const int c = m_app->selectedClip();
    if (t < 0 || t >= tracks.size() || c < 0 || c >= tracks.at(t).clips.size())
        return;
    const drift::Clip &selected = tracks.at(t).clips.at(c);
    if (selected.type != drift::ClipType::Procedural)
        return;
    if (m_session && m_session->clipId() == selected.id && m_session->packageId() == selected.procedural.packageId)
        return;
    if (hasProcedural(selected.procedural.packageId))
        m_service->openClip(selected.id);
}

void SceneGraphController::attachSession()
{
    if (m_session)
        m_session->disconnect(this);
    m_session = m_service->session();
    m_projectCopy = false;
    m_liveErrors.clear();
    m_moveStart.clear();
    m_confirm.reset();
    emit confirmChanged();
    if (SceneGraphSession *s = session()) {
        connect(s, &SceneGraphSession::documentChanged, this, [this] {
            m_lines.reset();
            m_rebuild = true;
            rebuild();
            bump();
            emit historyChanged();
        });
        connect(s, &SceneGraphSession::statusChanged, this, [this] {
            m_rebuild = true;
            scheduleRefresh();
            emit statusChanged();
        });
        connect(s, &SceneGraphSession::stateChanged, this, [this] {
            emit sceneChanged();
            emit historyChanged();
            emit luaChanged();
        });
        connect(s, &SceneGraphSession::historyChanged, this, &NodeGraphController::historyChanged);
        connect(s, &SceneGraphSession::selectionChanged, this, [this, s] { setSelection(s->selection()); });
        connect(s, &SceneGraphSession::usesChanged, this, &SceneGraphController::scheduleRefresh);
        connect(s, &SceneGraphSession::clipChanged, this, &SceneGraphController::scheduleRefresh);
        connect(s, &SceneGraphSession::shown, this, [this] {
            emit luaChanged();
            emit sceneChanged();
        });
        connect(s, &SceneGraphSession::copiedToProject, this, [this] {
            m_projectCopy = true;
            emit sceneChanged();
        });
        connect(s, &SceneGraphSession::restoreFinished, this, [this](bool ok) {
            if (ok && m_session && m_editor->packageId() == m_session->packageId() && !m_editor->dirty())
                m_editor->revert();
            else if (!ok)
                warn(tr("The script could not be restored from the graph."));
        });
    }
    m_lines.reset();
    rebuild();
    setSelection(session() ? session()->selection() : QStringList());
    bump();
    emit sceneChanged();
    emit statusChanged();
    emit luaChanged();
    emit historyChanged();
    emit sceneOpened();
    // The project was closed or another one opened; its selected clip has a scene of its own.
    if (!session())
        QMetaObject::invokeMethod(this, &SceneGraphController::follow, Qt::QueuedConnection);
}

void SceneGraphController::scheduleRefresh()
{
    if (!m_refresh.isActive())
        m_refresh.start();
}

void SceneGraphController::bump()
{
    ++m_revision;
    emit contentChanged();
}

QList<NodeError> SceneGraphController::shownErrors() const
{
    return m_session ? m_session->errors() + m_liveErrors : QList<NodeError>();
}

void SceneGraphController::rebuild()
{
    m_rebuild = false;
    if (!m_session) {
        edges()->setEdges({});
        nodes()->setNodes({});
        return;
    }
    const SceneDoc &doc = m_session->document();
    // Wires first: the canvas looks their ends up as nodes appear.
    nodes()->setNodes(nodeItems(doc, shownErrors()));
    edges()->setEdges(edgeItems(doc));
}

void SceneGraphController::pollLive()
{
    const bool visible = std::any_of(m_viewers.cbegin(), m_viewers.cend(), [](const QPointer<QObject> &viewer) {
        return viewer && viewer->property("visible").toBool();
    });
    if (!visible)
        return;
    const QList<NodeError> now = m_session ? m_session->liveErrors() : QList<NodeError>();
    const bool same = now.size() == m_liveErrors.size()
                      && std::equal(now.cbegin(), now.cend(), m_liveErrors.cbegin(),
                                    [](const NodeError &a, const NodeError &b) {
                                        return a.node == b.node && a.message == b.message;
                                    });
    if (same)
        return;
    m_liveErrors = now;
    rebuild();
    bump();
    emit statusChanged();
}

// --- state --------------------------------------------------------------------------------------

QString SceneGraphController::sceneState() const
{
    if (!m_session)
        return QStringLiteral("none");
    switch (m_session->state()) {
    case SceneGraphSession::State::Graph: return QStringLiteral("graph");
    case SceneGraphSession::State::Script: return QStringLiteral("script");
    case SceneGraphSession::State::ChangedOutside: return QStringLiteral("changed");
    case SceneGraphSession::State::Unreadable: return QStringLiteral("unreadable");
    case SceneGraphSession::State::NewerFormat: return QStringLiteral("newer");
    }
    return QStringLiteral("none");
}

QString SceneGraphController::packageId() const
{
    return m_session ? m_session->packageId() : QString();
}

QString SceneGraphController::sceneName() const
{
    return m_session ? m_session->packageName() : QString();
}

QString SceneGraphController::problem() const
{
    return m_session ? m_session->problem() : QString();
}

bool SceneGraphController::editable() const
{
    return m_session && m_session->editable();
}

bool SceneGraphController::codeAllowed() const
{
    return !m_session || m_session->codeAllowed();
}

int SceneGraphController::clipCount() const
{
    return m_session ? m_session->clipCount() : 0;
}

bool SceneGraphController::behind() const
{
    return m_session && m_session->behind() && !m_session->busy();
}

QString SceneGraphController::errorText() const
{
    const QList<NodeError> errors = shownErrors();
    if (errors.isEmpty())
        return {};
    const NodeError &first = errors.first();
    const SceneNode *node = first.node.isEmpty() ? nullptr : m_session->document().node(first.node);
    if (!node)
        return first.message;
    const NodeDef *def = nodeDef(node->type);
    const QString name = !node->title.isEmpty() ? node->title : def ? translated(def->label) : node->type;
    return tr("%1: %2").arg(name, first.message);
}

QString SceneGraphController::errorNode() const
{
    const QList<NodeError> errors = shownErrors();
    return errors.isEmpty() ? QString() : errors.first().node;
}

QString SceneGraphController::lua() const
{
    return m_session ? QString::fromUtf8(m_session->lua()) : QString();
}

QString SceneGraphController::nodeForErrorLine(const QString &text) const
{
    if (!m_session || !text.contains(QLatin1String("main.lua:")))
        return {};
    if (!m_lines)
        m_lines = compile(m_session->document(), m_session->assets());
    return nodeForError(*m_lines, text);
}

// --- editing ------------------------------------------------------------------------------------

void SceneGraphController::warn(const QString &message) const
{
    m_app->setLastMessage(message, QStringLiteral("warning"));
}

void SceneGraphController::report(const EditResult &result)
{
    if (!result.ok())
        warn(result.message);
}

bool SceneGraphController::apply(const QList<SceneOp> &ops, const QString &text, const QString &mergeKey,
                                 bool wholeDrag)
{
    if (!m_session || ops.isEmpty())
        return false;
    // A batch has a limit that a selection of every node goes beyond.
    for (qsizetype from = 0; from < ops.size(); from += kMaxOps) {
        const EditResult result = m_session->apply(ops.mid(from, kMaxOps), {text, mergeKey, wholeDrag});
        if (!result.ok()) {
            report(result);
            return false;
        }
    }
    return true;
}

void SceneGraphController::ask(const QString &text, const QString &action, std::function<void()> run)
{
    m_confirm = Confirm{text, action, std::move(run)};
    emit confirmChanged();
}

void SceneGraphController::confirm()
{
    if (!m_confirm)
        return;
    const std::function<void()> run = m_confirm->run;
    m_confirm.reset();
    emit confirmChanged();
    run();
}

void SceneGraphController::cancelConfirm()
{
    if (!m_confirm)
        return;
    m_confirm.reset();
    emit confirmChanged();
}

void SceneGraphController::applyAsking(QList<SceneOp> ops, const QString &text, const QStringList &keys)
{
    if (!m_session || ops.isEmpty())
        return;
    const QHash<QString, ParameterUse> uses = m_session->parameterUses();
    int clips = 0;
    int animated = 0;
    for (const QString &key : keys) {
        clips = std::max(clips, uses.value(key).clips);
        animated = std::max(animated, uses.value(key).animated);
    }
    if (clips == 0) {
        apply(ops, text);
        return;
    }
    for (SceneOp &op : ops)
        op.force = true;
    QString question = tr("Used by %n clip(s)", nullptr, clips);
    if (animated > 0)
        question = tr("%1, %2 animated").arg(question).arg(animated);
    ask(question, tr("Remove"), [this, ops, text] { apply(ops, text); });
}

QStringList SceneGraphController::keysOf(const QString &node) const
{
    QStringList keys;
    if (!m_session)
        return keys;
    for (const ExposedInput &e : m_session->document().exposed) {
        if (e.node == node)
            keys += parameterKeys(m_session->document(), e);
    }
    return keys;
}

bool SceneGraphController::canUndo() const
{
    return m_session && m_session->canUndo();
}

bool SceneGraphController::canRedo() const
{
    return m_session && m_session->canRedo();
}

void SceneGraphController::undo()
{
    if (m_session)
        m_session->undo();
}

void SceneGraphController::redo()
{
    if (m_session)
        m_session->redo();
}

void SceneGraphController::moveNodes(const QStringList &ids, qreal dx, qreal dy)
{
    if (!m_session || (dx == 0 && dy == 0))
        return;
    QList<SceneOp> ops;
    for (const QString &id : ids) {
        const SceneNode *n = m_session->document().node(id);
        if (!n)
            continue;
        if (!m_moveStart.contains(id))
            m_moveStart.insert(id, {n->x, n->y});
        SceneOp op = makeOp(SceneOp::Kind::Move, id);
        op.x = std::clamp(n->x + dx, -kMaxPosition, kMaxPosition);
        op.y = std::clamp(n->y + dy, -kMaxPosition, kMaxPosition);
        ops.append(op);
    }
    apply(ops, tr("Move nodes"), QStringLiteral("move%1").arg(m_move), true);
}

void SceneGraphController::endMove()
{
    ++m_move;
    m_moveStart.clear();
}

void SceneGraphController::cancelMove()
{
    // Back to where they were, within the same step: a step that changes nothing leaves the history.
    QList<SceneOp> ops;
    for (auto it = m_moveStart.cbegin(); it != m_moveStart.cend(); ++it) {
        SceneOp op = makeOp(SceneOp::Kind::Move, it.key());
        op.x = it->x();
        op.y = it->y();
        ops.append(op);
    }
    apply(ops, tr("Move nodes"), QStringLiteral("move%1").arg(m_move), true);
    endMove();
}

bool SceneGraphController::canConnect(const QString &fromNode, const QString &fromPort, const QString &toNode,
                                      const QString &toPort) const
{
    return editable() && canWire(m_session->document(), fromNode, fromPort, toNode, toPort);
}

bool SceneGraphController::connectPorts(const QString &fromNode, const QString &fromPort, const QString &toNode,
                                        const QString &toPort)
{
    return apply({connectOp(fromNode, fromPort, toNode, toPort)}, tr("Connect"));
}

void SceneGraphController::disconnectInput(const QString &node, const QString &port)
{
    if (m_session)
        apply(disconnectOps(m_session->document(), node, port), tr("Disconnect"));
}

void SceneGraphController::deleteSelection()
{
    if (!m_session)
        return;
    const QList<SceneOp> ops = removeOps(m_session->document(), selection(), false);
    QStringList keys;
    for (const SceneOp &op : ops)
        keys += keysOf(op.node);
    applyAsking(ops, tr("Delete nodes"), keys);
}

void SceneGraphController::copySelection()
{
    if (m_session)
        m_clipboard = copyNodes(m_session->document(), selection());
}

void SceneGraphController::duplicateSelection()
{
    if (!m_session)
        return;
    QStringList created;
    const QList<SceneOp> ops =
        pasteOps(m_session->document(), copyNodes(m_session->document(), selection()), 30, 30, &created);
    if (apply(ops, tr("Duplicate nodes")))
        setSelection(created);
}

void SceneGraphController::paste(const QPointF &at)
{
    if (!m_session || m_clipboard.nodes.isEmpty())
        return;
    QStringList created;
    const SceneNode &first = m_clipboard.nodes.first();
    const QList<SceneOp> ops =
        pasteOps(m_session->document(), m_clipboard, at.x() - first.x, at.y() - first.y, &created);
    if (apply(ops, tr("Paste nodes")))
        setSelection(created);
}

QString SceneGraphController::addNode(const QString &type, const QPointF &at)
{
    if (!m_session)
        return {};
    SceneOp op = makeOp(SceneOp::Kind::Add, freeNodeId(m_session->document(), type));
    op.type = type;
    op.x = at.x();
    op.y = at.y();
    if (!apply({op}, tr("Add node")))
        return {};
    setSelection({op.node});
    return op.node;
}

QString SceneGraphController::addNodeConnected(const QString &type, const QPointF &at, const QString &fromNode,
                                               const QString &fromPort, bool fromIsOutput)
{
    if (!m_session)
        return {};
    const int row = nodes()->rowOfNode(fromNode);
    if (row < 0)
        return {};
    const NodeItem from = nodes()->get(row);
    QString portTypeName;
    for (const NodePortView &p : fromIsOutput ? from.outputs : from.inputs) {
        if (p.id == fromPort)
            portTypeName = p.type;
    }
    QString socket;
    const QList<CatalogEntry> entries = catalog();
    for (const CatalogEntry &entry : entries) {
        if (entry.type == type)
            socket = firstCompatibleSocket(entry, portTypeName, fromIsOutput);
    }
    SceneOp op = makeOp(SceneOp::Kind::Add, freeNodeId(m_session->document(), type));
    op.type = type;
    op.x = at.x();
    op.y = at.y();
    QList<SceneOp> ops{op};
    if (!socket.isEmpty())
        ops.append(fromIsOutput ? connectOp(fromNode, fromPort, op.node, socket)
                                : connectOp(op.node, socket, fromNode, fromPort));
    if (!apply(ops, tr("Add node")))
        return {};
    setSelection({op.node});
    return op.node;
}

void SceneGraphController::setInputValue(const QString &node, const QString &input, const QVariant &value,
                                         bool coalesce)
{
    if (!m_session)
        return;
    const QString optionPrefix = QStringLiteral("option:");
    if (input.startsWith(optionPrefix)) {
        setOption(node, input.mid(optionPrefix.size()), value);
        return;
    }
    const SceneNode *n = m_session->document().node(node);
    const std::optional<SocketDef> socket = n ? nodeInput(*n, input) : std::nullopt;
    if (!socket)
        return;
    const QVariant next = socket->type == SocketType::Color ? QVariant(hexName(value)) : value;
    if (const ExposedInput *e = exposedEntry(m_session->document(), node, input); e && clip()) {
        writeClipValue(e->key, next);
        return;
    }
    // Bursts on one input become one step; a switch or a picked colour is a step of its own.
    const bool continuous = socket->type == SocketType::Number || (coalesce && socket->type == SocketType::Color);
    apply({setInput(node, input, next)}, tr("Change %1").arg(translated(socket->label)),
          continuous ? node + QLatin1Char('.') + input : QString());
}

void SceneGraphController::setComponent(const QString &node, const QString &input, int index, double value, bool all)
{
    if (!m_session || index < 0 || index > 2)
        return;
    const SceneDoc &doc = m_session->document();
    const SceneNode *n = doc.node(node);
    const std::optional<SocketDef> socket = n ? nodeInput(*n, input) : std::nullopt;
    if (!socket || socket->type != SocketType::Vec3)
        return;
    QVariantList next = inputValue(*n, *socket).toList();
    const QVariantList before = next;
    const ExposedInput *whole = exposedEntry(doc, node, input);
    const QStringList wholeKeys = whole ? parameterKeys(doc, *whole) : QStringList();
    for (int i = 0; i < 3; ++i) {
        if (!all && i != index)
            continue;
        const ExposedInput *part = exposedEntry(doc, node, input, vectorParts().at(i));
        const QString key = part ? part->key : wholeKeys.value(i);
        if (!key.isEmpty() && clip())
            writeClipValue(key, value);
        else
            next[i] = value;
    }
    if (next != before)
        apply({setInput(node, input, next)}, tr("Change %1").arg(translated(socket->label)),
              QStringLiteral("%1.%2.%3").arg(node, input).arg(all ? 3 : index));
}

void SceneGraphController::setTitle(const QString &node, const QString &title)
{
    SceneOp op = makeOp(SceneOp::Kind::Set, node);
    op.title = title.trimmed();
    apply({op}, tr("Rename node"));
}

void SceneGraphController::setOption(const QString &node, const QString &option, const QVariant &value)
{
    if (!m_session)
        return;
    const SceneNode *n = m_session->document().node(node);
    const NodeDef *def = n ? nodeDef(n->type) : nullptr;
    const OptionDef *o = def ? def->option(option) : nullptr;
    if (!o || optionValue(*n, option) == value)
        return;
    SceneOp op = makeOp(SceneOp::Kind::Set, node);
    op.options.insert(option, value);
    apply({op}, tr("Change %1").arg(translated(o->label)));
}

void SceneGraphController::importAsset(const QString &node, const QString &option, const QUrl &url)
{
    if (!m_session)
        return;
    const QString id = m_session->packageId();
    // The editor imports into the package it has open, and replaces what it had.
    if (m_editor->packageId() != id && m_editor->dirty()) {
        warn(tr("Apply or revert the edits in the code panel first."));
        return;
    }
    if (!m_session->flush() || (m_editor->packageId() != id && !m_editor->open(id)) || !m_editor->importAsset(url))
        return;
    if (m_session && m_session->packageId() == id)
        setOption(node, option, url.fileName());
}

// --- node context menu --------------------------------------------------------------------------

QList<NodeContextAction> SceneGraphController::nodeContextActions(const QString &id) const
{
    if (!m_session)
        return {};
    const QList<SceneLink> &links = m_session->document().links;
    const bool wired = std::any_of(links.cbegin(), links.cend(),
                                   [&](const SceneLink &l) { return l.fromNode == id || l.toNode == id; });
    return {{QStringLiteral("disconnect"), tr("Disconnect all"), wired && editable()}};
}

void SceneGraphController::triggerNodeAction(const QString &id, const QString &action)
{
    if (!m_session || action != QLatin1String("disconnect"))
        return;
    QList<SceneOp> ops;
    for (const SceneLink &l : m_session->document().links) {
        if (l.fromNode != id && l.toNode != id)
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Disconnect);
        op.from = l.from();
        op.to = l.to();
        ops.append(op);
    }
    apply(ops, tr("Disconnect"));
}

QList<NodeGraphController::CatalogEntry> SceneGraphController::catalog() const
{
    return catalogEntries();
}

bool SceneGraphController::socketsCompatible(const QString &outputType, const QString &inputType) const
{
    return portsCompatible(outputType, inputType);
}

// --- clip values --------------------------------------------------------------------------------

const drift::Clip *SceneGraphController::clip(int *trackIndex, int *clipIndex) const
{
    if (!m_session || m_session->clipId().isEmpty())
        return nullptr;
    const QList<drift::Track> &tracks = m_app->project()->tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        for (int c = 0; c < tracks.at(t).clips.size(); ++c) {
            const drift::Clip &candidate = tracks.at(t).clips.at(c);
            if (candidate.id != m_session->clipId())
                continue;
            if (candidate.type != drift::ClipType::Procedural
                || candidate.procedural.packageId != m_session->packageId())
                return nullptr;
            if (trackIndex)
                *trackIndex = t;
            if (clipIndex)
                *clipIndex = c;
            return &candidate;
        }
    }
    return nullptr;
}

QVariant SceneGraphController::clipValue(const QString &key, const QVariant &fallback) const
{
    const drift::Clip *shown = clip();
    if (!shown)
        return fallback;
    if (!shown->procedural.isAnimated())
        return shown->procedural.parameters.value(key, fallback);
    const drift::TimeUs at = std::clamp<drift::TimeUs>(drift::secondsToUs(m_app->playheadSeconds()) - shown->timelineStart,
                                                       0, shown->timelineDuration);
    return shown->procedural.resolvedAt(at).parameters.value(key, fallback);
}

bool SceneGraphController::writeClipValue(const QString &key, const QVariant &value)
{
    int t = -1;
    int c = -1;
    if (!clip(&t, &c))
        return false;
    // A key exposed a moment ago is not in the package before it is shown.
    const QList<drift::EffectParamSpec> specs = proceduralForId(packageId()).parameters;
    if (std::none_of(specs.cbegin(), specs.cend(), [&](const drift::EffectParamSpec &s) { return s.key == key; }))
        m_session->settle();
    const bool written = value.typeId() == QMetaType::QString
                             ? m_app->setProceduralColorParam(t, c, key, value.toString())
                             : m_app->setProceduralParam(t, c, key, value.toDouble());
    scheduleRefresh();
    return written;
}

bool SceneGraphController::keyed(const QStringList &keys) const
{
    const drift::Clip *shown = clip();
    if (!shown)
        return false;
    for (auto it = shown->procedural.paramKeyframes.cbegin(); it != shown->procedural.paramKeyframes.cend(); ++it) {
        if (!it->keyframes().isEmpty() && keys.contains(it.key().section(QLatin1Char('.'), 0, 0)))
            return true;
    }
    return false;
}

// --- inspector ----------------------------------------------------------------------------------

SceneNodeInfo SceneGraphController::nodeInfo(const QString &id) const
{
    SceneNodeInfo info;
    if (!m_session)
        return info;
    const SceneDoc &doc = m_session->document();
    const SceneNode *node = doc.node(id);
    if (!node)
        return info;
    const NodeDef *def = nodeDef(node->type);
    info.id = node->id;
    info.type = node->type;
    info.title = node->title;
    info.typeName = def ? translated(def->label) : node->type;
    info.description = def ? translated(def->description) : QString();
    info.deletable = node->type != QLatin1String("output");
    for (const NodeError &e : shownErrors()) {
        if (e.node == id) {
            info.errors << (e.line > 0 ? tr("Line %1: %2").arg(e.line).arg(e.message) : e.message);
        }
    }
    const QList<NodeError> warnings = m_session->warnings();
    for (const NodeError &e : warnings) {
        if (e.node == id)
            info.warnings << e.message;
    }
    if (!def)
        return info;

    const auto name = [&](const QString &nodeId) {
        const SceneNode *source = doc.node(nodeId);
        const NodeDef *sourceDef = source ? nodeDef(source->type) : nullptr;
        if (!source)
            return nodeId;
        return !source->title.isEmpty() ? source->title : sourceDef ? translated(sourceDef->label) : source->type;
    };

    for (const SocketDef &socket : nodeInputs(*node)) {
        if (!inputUsed(*node, socket.id))
            continue;
        SceneInputView in;
        in.id = socket.id;
        in.label = translated(socket.label);
        in.type = socketTypeName(socket.type);
        in.typeLabel = portTypeLabel(portType(socket.type));
        in.unit = socket.unit;
        in.min = std::max(socket.min, -1e9);
        in.max = std::min(socket.max, 1e9);
        in.softMin = socket.softMin;
        in.softMax = socket.softMax;
        in.step = socket.integer ? 1 : socket.step;
        in.decimals = decimalsFor(socket.step, socket.integer);
        int index = 0;
        for (const SceneLink &l : doc.links) {
            if (l.toNode != id || l.toSocket != socket.id)
                continue;
            const QString port = socket.list ? socket.id + QLatin1Char('#') + QString::number(index++) : socket.id;
            in.sources.append({name(l.fromNode), l.fromNode, port});
        }
        in.exposable = isValued(socket.type) && !socket.list && in.sources.isEmpty();
        const ExposedInput *whole = exposedEntry(doc, id, socket.id);
        in.exposed = whole != nullptr;
        const QStringList wholeKeys = whole ? parameterKeys(doc, *whole) : QStringList();
        QStringList allKeys = wholeKeys;
        QVariant value = inputValue(*node, socket);
        if (socket.type == SocketType::Vec3) {
            const QList<double> defaults = numbers(value);
            for (int i = 0; i < defaults.size() && i < 3; ++i) {
                const ExposedInput *part = exposedEntry(doc, id, socket.id, vectorParts().at(i));
                if (part) {
                    in.exposedComponents << part->component;
                    allKeys << part->key;
                }
                const QString key = part ? part->key : wholeKeys.value(i);
                in.vector << (key.isEmpty() ? defaults.at(i) : clipValue(key, defaults.at(i)).toDouble());
            }
        } else if (whole) {
            value = clipValue(whole->key, value);
        }
        in.value = socket.type == SocketType::Color ? QVariant(hexName(value)) : value;
        in.keyed = keyed(allKeys);
        info.inputs.append(in);
    }

    for (const OptionDef &option : def->options) {
        SceneOptionView row;
        row.id = option.id;
        row.label = translated(option.label);
        row.value = optionValue(*node, option.id);
        if (option.id == QLatin1String("preset")) {
            info.preset = row.value.toString();
            for (const OptionChoice &c : option.choices) {
                const QString preset = c.value.toString();
                ScenePresetView view;
                view.value = preset;
                view.label = translated(c.label);
                SceneNode with = *node;
                with.options.insert(option.id, preset);
                with.inputs.clear();
                const std::optional<SocketDef> base = nodeInput(with, QStringLiteral("baseColor"));
                view.color = base ? base->def.toString() : QString();
                if (preset != QLatin1String("none"))
                    view.picture = QUrl(QStringLiteral("qrc:/scene-presets/%1.png")
                                            .arg(preset.section(QLatin1Char('.'), -1)));
                info.presets.append(view);
            }
            continue;
        }
        switch (option.kind) {
        case OptionKind::Choice:
            row.kind = QStringLiteral("choice");
            for (const OptionChoice &c : option.choices)
                row.choices.append({c.value, translated(c.label)});
            break;
        case OptionKind::Toggle:
            row.kind = QStringLiteral("toggle");
            break;
        case OptionKind::Model:
        case OptionKind::Image: {
            const bool model = option.kind == OptionKind::Model;
            row.kind = model ? QStringLiteral("model") : QStringLiteral("image");
            row.choices.append({QString(), tr("None")});
            const AssetNames assets = m_session->assets();
            for (const QString &file : model ? assets.models : assets.images)
                row.choices.append({file, file});
            break;
        }
        case OptionKind::Text:
            row.kind = QStringLiteral("text");
            break;
        case OptionKind::Font:
            row.kind = QStringLiteral("font");
            break;
        case OptionKind::Number:
            row.kind = QStringLiteral("number");
            row.min = option.min;
            row.max = option.max;
            row.step = option.step;
            row.decimals = decimalsFor(option.step, false);
            break;
        case OptionKind::Code:
        case OptionKind::Sockets:
            continue;
        }
        info.options.append(row);
    }

    info.script = node->type == QLatin1String("script");
    if (info.script) {
        info.code = optionValue(*node, QStringLiteral("code")).toString();
        const auto sockets = [](const QList<SocketDef> &list) {
            QList<SceneSocketView> out;
            for (const SocketDef &s : list)
                out.append({s.id, s.label, socketTypeName(s.type)});
            return out;
        };
        info.scriptInputs = sockets(nodeInputs(*node));
        info.scriptOutputs = sockets(nodeOutputs(*node));
    }
    return info;
}

void SceneGraphController::exposeInput(const QString &node, const QString &input, const QString &component)
{
    SceneOp op = makeOp(SceneOp::Kind::Expose);
    op.input = node + QLatin1Char('.') + input;
    if (!component.isEmpty())
        op.input += QLatin1Char('.') + component;
    apply({op}, tr("Expose"));
}

void SceneGraphController::unexposeInput(const QString &node, const QString &input, const QString &component)
{
    if (!m_session)
        return;
    if (const ExposedInput *e = exposedEntry(m_session->document(), node, input, component))
        unexpose(e->key);
}

void SceneGraphController::unexpose(const QString &key)
{
    if (!m_session)
        return;
    const SceneDoc &doc = m_session->document();
    for (const ExposedInput &e : doc.exposed) {
        if (e.key != key)
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Unexpose);
        op.key = key;
        applyAsking({op}, tr("Unexpose"), parameterKeys(doc, e));
        return;
    }
}

void SceneGraphController::keyframeInput(const QString &node, const QString &input)
{
    if (!m_session)
        return;
    if (!clip()) {
        warn(tr("Select a 3D scene clip to add a keyframe."));
        return;
    }
    const SceneNode *n = m_session->document().node(node);
    const std::optional<SocketDef> socket = n ? nodeInput(*n, input) : std::nullopt;
    if (!socket || !isValued(socket->type))
        return;
    const SocketType type = socket->type;
    const bool anyComponent = std::any_of(vectorParts().cbegin(), vectorParts().cend(), [&](const QString &part) {
        return exposedEntry(m_session->document(), node, input, part);
    });
    if (!exposedEntry(m_session->document(), node, input) && !anyComponent)
        exposeInput(node, input);
    // The clip has to see the parameter before it can be keyed.
    if (!m_session || !m_session->flush())
        return;

    int t = -1;
    int c = -1;
    if (!clip(&t, &c))
        return;
    const SceneDoc &doc = m_session->document();
    QList<std::pair<QString, QVariant>> values;
    const SceneNode *now = doc.node(node);
    const std::optional<SocketDef> current = now ? nodeInput(*now, input) : std::nullopt;
    if (!current)
        return;
    const QVariant value = inputValue(*now, *current);
    for (const ExposedInput &e : doc.exposed) {
        if (e.node != node || e.input != input)
            continue;
        const QStringList keys = parameterKeys(doc, e);
        for (int i = 0; i < keys.size(); ++i) {
            const int part = e.component.isEmpty() ? i : int(vectorParts().indexOf(e.component));
            const QVariant fallback = type == SocketType::Vec3 ? value.toList().value(part) : value;
            values.append({keys.at(i), clipValue(keys.at(i), fallback)});
        }
    }
    if (values.isEmpty())
        return;

    const double at = m_app->playheadSeconds();
    m_app->beginEditGroup();
    for (const auto &[key, v] : std::as_const(values)) {
        const QString prop = QStringLiteral("proc.") + key;
        if (type == SocketType::Color)
            m_app->setClipColorKeyframe(t, c, prop, at, QColor(v.toString()));
        else
            m_app->setClipKeyframe(t, c, prop, at, type == SocketType::Bool ? double(v.toBool()) : v.toDouble());
    }
    m_app->endEditGroup(tr("Add keyframe"));
    scheduleRefresh();
}

QList<SceneExposedView> SceneGraphController::exposedInputs() const
{
    QList<SceneExposedView> out;
    if (!m_session)
        return out;
    const SceneDoc &doc = m_session->document();
    for (const ExposedInput &e : doc.exposed) {
        const SceneNode *node = doc.node(e.node);
        const std::optional<SocketDef> socket = node ? nodeInput(*node, e.input) : std::nullopt;
        if (!socket)
            continue;
        const NodeDef *def = nodeDef(node->type);
        SceneExposedView view;
        view.key = e.key;
        view.label = e.label;
        view.group = e.group;
        const QString nodeName = !node->title.isEmpty() ? node->title : def ? translated(def->label) : node->type;
        view.source = tr("%1 · %2").arg(nodeName, translated(socket->label));
        const QVariant value = inputValue(*node, *socket);
        SocketType type = socket->type;
        if (!e.component.isEmpty()) {
            view.source += QLatin1Char(' ') + e.component.toUpper();
            type = SocketType::Number;
            view.value = value.toList().value(vectorParts().indexOf(e.component));
        } else if (type == SocketType::Vec3) {
            view.vector = numbers(value);
        } else {
            view.value = type == SocketType::Color ? QVariant(hexName(value)) : value;
        }
        view.type = socketTypeName(type);
        view.min = e.min.value_or(socket->softMin);
        view.max = e.max.value_or(socket->softMax);
        out.append(view);
    }
    return out;
}

void SceneGraphController::moveExposed(const QString &key, int offset)
{
    // SceneOps has no reorder, see reorderExposedOps().
    if (m_session)
        apply(reorderExposedOps(m_session->document(), key, offset), tr("Reorder parameters"));
}

void SceneGraphController::setExposedLabel(const QString &key, const QString &label)
{
    if (!m_session || label.trimmed().isEmpty())
        return;
    for (const ExposedInput &e : m_session->document().exposed) {
        if (e.key != key || e.label == label.trimmed())
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Expose);
        op.input = e.node + QLatin1Char('.') + e.input + (e.component.isEmpty() ? QString() : QLatin1Char('.') + e.component);
        op.label = label.trimmed();
        apply({op}, tr("Rename parameter"));
        return;
    }
}

void SceneGraphController::setExposedGroup(const QString &key, const QString &group)
{
    if (!m_session)
        return;
    for (const ExposedInput &e : m_session->document().exposed) {
        if (e.key != key || e.group == group.trimmed())
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Expose);
        op.input = e.node + QLatin1Char('.') + e.input + (e.component.isEmpty() ? QString() : QLatin1Char('.') + e.component);
        op.group = group.trimmed();
        apply({op}, tr("Group parameter"));
        return;
    }
}

void SceneGraphController::setExposedRange(const QString &key, double min, double max)
{
    if (!m_session)
        return;
    for (const ExposedInput &e : m_session->document().exposed) {
        if (e.key != key || (e.min == min && e.max == max))
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Expose);
        op.input = e.node + QLatin1Char('.') + e.input + (e.component.isEmpty() ? QString() : QLatin1Char('.') + e.component);
        op.min = min;
        op.max = max;
        apply({op}, tr("Change range"));
        return;
    }
}

void SceneGraphController::setExposedDefault(const QString &key, const QVariant &value)
{
    if (!m_session)
        return;
    const SceneDoc &doc = m_session->document();
    for (const ExposedInput &e : doc.exposed) {
        if (e.key != key)
            continue;
        const SceneNode *node = doc.node(e.node);
        const std::optional<SocketDef> socket = node ? nodeInput(*node, e.input) : std::nullopt;
        if (!socket)
            return;
        QVariant next = socket->type == SocketType::Color ? QVariant(hexName(value)) : value;
        if (!e.component.isEmpty()) {
            QVariantList vector = inputValue(*node, *socket).toList();
            vector[vectorParts().indexOf(e.component)] = value;
            next = vector;
        }
        apply({setInput(e.node, e.input, next)}, tr("Change default"), QStringLiteral("default.") + key);
        return;
    }
}

// --- Script -------------------------------------------------------------------------------------

void SceneGraphController::setSocket(const QString &node, bool output, const std::function<void(QVariantList &)> &edit)
{
    if (!m_session)
        return;
    const SceneNode *n = m_session->document().node(node);
    if (!n)
        return;
    const QString option = output ? QStringLiteral("outputs") : QStringLiteral("inputs");
    QVariantList sockets = optionValue(*n, option).toList();
    const QVariantList before = sockets;
    edit(sockets);
    if (sockets == before)
        return;
    SceneOp op = makeOp(SceneOp::Kind::Set, node);
    op.options.insert(option, sockets);
    // Wires and parameters that no longer fit go in the same step; ask first when clips use one.
    applyAsking({op}, tr("Change sockets"), keysOf(node));
}

void SceneGraphController::addScriptSocket(const QString &node, bool output)
{
    setSocket(node, output, [&](QVariantList &sockets) {
        const QString base = output ? QStringLiteral("out") : QStringLiteral("in");
        QSet<QString> taken;
        for (const QVariant &s : std::as_const(sockets))
            taken.insert(s.toMap().value(QStringLiteral("id")).toString());
        QString id = base;
        for (int i = 2; taken.contains(id); ++i)
            id = base + QString::number(i);
        sockets.append(QVariantMap{{QStringLiteral("id"), id},
                                   {QStringLiteral("type"), output ? QStringLiteral("geometry") : QStringLiteral("number")}});
    });
}

void SceneGraphController::removeScriptSocket(const QString &node, bool output, int index)
{
    setSocket(node, output, [&](QVariantList &sockets) {
        if (index >= 0 && index < sockets.size())
            sockets.removeAt(index);
    });
}

void SceneGraphController::setScriptSocket(const QString &node, bool output, int index, const QString &id,
                                           const QString &type)
{
    setSocket(node, output, [&](QVariantList &sockets) {
        if (index < 0 || index >= sockets.size())
            return;
        QVariantMap socket = sockets.at(index).toMap();
        // A default of another type would not fit.
        if (socket.value(QStringLiteral("type")).toString() != type)
            socket.remove(QStringLiteral("default"));
        socket.insert(QStringLiteral("id"), id.trimmed());
        socket.insert(QStringLiteral("type"), type);
        sockets[index] = socket;
    });
}

void SceneGraphController::setCode(const QString &node, const QString &code)
{
    setOption(node, QStringLiteral("code"), code);
}

// --- the scene ----------------------------------------------------------------------------------

QString SceneGraphController::editScene(int track, int clipIndex)
{
    if (!m_editor->editScene(track, clipIndex))
        return {};
    const QString id = m_app->project()->tracks().at(track).clips.at(clipIndex).procedural.packageId;
    return panelFor(id);
}

QString SceneGraphController::panelFor(const QString &packageId) const
{
    const auto source = drift::ProceduralAuthoringService::getSource(packageId);
    return source.state == ProceduralSceneFile::State::Graph ? QStringLiteral("sceneGraph")
                                                                    : QStringLiteral("proceduralEditor");
}

QList<NodePortChoice> SceneGraphController::scriptSocketTypes() const
{
    QList<NodePortChoice> types;
    for (const SocketType type : {SocketType::Number, SocketType::Vec3, SocketType::Color, SocketType::Bool,
                                  SocketType::Geometry, SocketType::Points, SocketType::Material, SocketType::Light,
                                  SocketType::Environment, SocketType::Camera}) {
        types.append({socketTypeName(type), portTypeLabel(portType(type))});
    }
    return types;
}

QString SceneGraphController::uniqueSlug(const QString &base) const
{
    QString slug = base;
    for (int i = 2; hasProcedural(QStringLiteral("user.") + slug); ++i)
        slug = base + QString::number(i);
    return slug;
}

bool SceneGraphController::addClip(const QString &packageId)
{
    const drift::ProceduralClipResult added = m_app->addProceduralClip(packageId, -1, -1);
    if (!added.ok) {
        warn(added.error);
        return false;
    }
    m_app->selectClip(added.track, added.index);
    return true;
}

bool SceneGraphController::newScene()
{
    const QString slug = uniqueSlug(QStringLiteral("scene"));
    const int number = slug.mid(5).toInt();
    const QString name = number > 0 ? tr("Scene %1").arg(number) : tr("Scene");
    const auto result = m_service->createScene(slug, name, SceneGraphService::Start::Default);
    if (!result.ok) {
        warn(result.message);
        return false;
    }
    if (!addClip(result.id))
        return false;
    follow();
    return true;
}

bool SceneGraphController::newScript()
{
    const QString slug = uniqueSlug(QStringLiteral("script"));
    const QString id = m_editor->createNew(slug);
    return !id.isEmpty() && addClip(id);
}

bool SceneGraphController::makeCopy()
{
    using drift::ProceduralAuthoringService;
    int t = -1;
    int c = -1;
    const drift::Clip *current = clip(&t, &c);
    if (!current || !m_session->flush())
        return false;
    const drift::ProceduralSource before = current->procedural;
    // A copy is a package of the user's own, so making one would let the code run.
    if (!ProceduralAuthoringService::checkAccepted(before.packageId).ok) {
        warn(tr("Choose “Run scene code” before copying this 3D scene"));
        m_app->projectFile()->showSceneCodeNotice();
        return false;
    }
    const ProceduralAuthoringService::Source source = ProceduralAuthoringService::getSource(before.packageId);
    if (!source.ok) {
        warn(source.message);
        return false;
    }
    QJsonObject manifest = source.manifest;
    manifest.insert(QStringLiteral("displayName"), tr("%1 copy").arg(sceneName()));
    QMap<QString, QString> assets;
    for (const drift::ProceduralAssetFile &asset : proceduralForId(before.packageId).assetFiles)
        assets.insert(asset.name, asset.path);
    const QString base = before.packageId.section(QLatin1Char('.'), -1).left(40) + QStringLiteral("_copy");
    const drift::Project *project = m_app->project();
    const auto result = ProceduralAuthoringService::create(uniqueSlug(base), manifest, source.files,
                                                           QSize(project->width(), project->height()), assets);
    if (!result.ok) {
        warn(result.message);
        return false;
    }
    m_app->projectFile()->packagesEdited();

    // Its parameters have the same keys, so the clip's own values and keyframes carry over.
    const bool moved = m_app->setProceduralPackage(t, c, result.id, true);
    follow();
    return moved;
}

void SceneGraphController::askConvert(const QString &packageId)
{
    if (packageId.isEmpty())
        return;
    if (m_editor->packageId() == packageId && m_editor->dirty()) {
        warn(tr("Apply or revert the edits in the code panel first."));
        return;
    }
    const QString clipId = m_session && m_session->packageId() == packageId ? m_session->clipId() : QString();
    if (!m_service->open(packageId, clipId))
        return;
    ask(tr("Convert to script? The node graph is deleted for good."), tr("Convert"), [this, packageId] {
        if (!m_session || m_session->packageId() != packageId)
            return;
        if (const auto converted = m_session->convertToScript(); !converted) {
            warn(converted.error());
            return;
        }
        if (m_editor->packageId() == packageId && !m_editor->dirty())
            m_editor->revert();
    });
}

void SceneGraphController::askRestore()
{
    ask(tr("Restore the script from the graph? The changes made to the script are lost."), tr("Restore"), [this] {
        if (!m_session)
            return;
        if (const auto started = m_session->restoreFromGraph(); !started)
            warn(started.error());
    });
}
