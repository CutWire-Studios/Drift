#include "app/scenegraph/SceneGraphMapping.h"

#include "app/scenegraph/SceneRegistry.h"

#include <QCoreApplication>

#include <algorithm>

namespace drift::scenegraph {

namespace {

constexpr double kNodeWidth = 220.0;

const NodeError *errorOf(const QList<NodeError> &errors, const QString &node)
{
    const auto it = std::find_if(errors.cbegin(), errors.cend(), [&](const NodeError &e) { return e.node == node; });
    return it == errors.cend() ? nullptr : &*it;
}

QString vectorText(const QVariantList &v)
{
    QStringList parts;
    for (const QVariant &n : v)
        parts << formatNumber(n.toDouble());
    return parts.join(QStringLiteral(", "));
}

NodePortView outputView(const SceneDoc &doc, const SceneNode &node, const SocketDef &socket)
{
    NodePortView out;
    out.id = socket.id;
    out.label = translated(socket.label);
    out.type = portType(socket.type);
    out.typeLabel = portTypeLabel(out.type);
    out.connected = std::any_of(doc.links.cbegin(), doc.links.cend(), [&](const SceneLink &l) {
        return l.fromNode == node.id && l.fromSocket == socket.id;
    });
    return out;
}

NodePortView inputView(const SceneDoc &doc, const SceneNode &node, const SocketDef &socket)
{
    NodePortView in;
    in.id = socket.id;
    in.label = translated(socket.label);
    in.type = portType(socket.type);
    in.typeLabel = portTypeLabel(in.type);
    if (const ExposedInput *e = exposedEntry(doc, node.id, socket.id)) {
        in.hasExposed = true;
        in.exposed = e->label;
    }
    const QVariant value = inputValue(node, socket);
    switch (socket.type) {
    case SocketType::Number: {
        const double v = value.toDouble();
        in.value = v;
        in.hasMin = in.hasMax = in.hasStep = true;
        // The slider spans the soft range, and whatever value was typed beyond it.
        in.min = std::min(socket.softMin, v);
        in.max = std::max(socket.softMax, v);
        in.step = socket.integer ? 1 : socket.step;
        break;
    }
    case SocketType::Vec3:
        in.widget = QStringLiteral("readout");
        in.value = vectorText(value.toList());
        break;
    case SocketType::Color:
    case SocketType::Bool:
        in.value = value;
        break;
    default:
        break;
    }
    return in;
}

NodePortView optionView(const SceneNode &node, const OptionDef &option)
{
    NodePortView row;
    row.id = QStringLiteral("option:") + option.id;
    row.label = translated(option.label);
    row.type = QStringLiteral("option");
    row.hidePort = true;
    row.value = optionValue(node, option.id);
    if (option.kind == OptionKind::Choice) {
        row.widget = QStringLiteral("choice");
        row.hasOptions = true;
        for (const OptionChoice &c : option.choices)
            row.options.append({c.value, translated(c.label)});
    } else {
        row.widget = QStringLiteral("toggle");
    }
    return row;
}

SceneOp makeOp(SceneOp::Kind kind)
{
    SceneOp op;
    op.kind = kind;
    return op;
}

} // namespace

PortRef parsePort(const QString &port)
{
    const qsizetype at = port.indexOf(QLatin1Char('#'));
    if (at < 0)
        return {port, -1};
    return {port.left(at), port.mid(at + 1).toInt()};
}

QString portType(SocketType type)
{
    return type == SocketType::Number ? QStringLiteral("float") : socketTypeName(type);
}

QString portTypeLabel(const QString &type)
{
    static const QHash<QString, const char *> labels{
        {QStringLiteral("geometry"), QT_TRANSLATE_NOOP("SceneGraph", "Geometry")},
        {QStringLiteral("points"), QT_TRANSLATE_NOOP("SceneGraph", "Points")},
        {QStringLiteral("clones"), QT_TRANSLATE_NOOP("SceneGraph", "Clones")},
        {QStringLiteral("field"), QT_TRANSLATE_NOOP("SceneGraph", "Field")},
        {QStringLiteral("material"), QT_TRANSLATE_NOOP("SceneGraph", "Material")},
        {QStringLiteral("light"), QT_TRANSLATE_NOOP("SceneGraph", "Light")},
        {QStringLiteral("environment"), QT_TRANSLATE_NOOP("SceneGraph", "Environment")},
        {QStringLiteral("camera"), QT_TRANSLATE_NOOP("SceneGraph", "Camera")},
        {QStringLiteral("float"), QT_TRANSLATE_NOOP("SceneGraph", "Number")},
        {QStringLiteral("vec3"), QT_TRANSLATE_NOOP("SceneGraph", "Vector")},
        {QStringLiteral("color"), QT_TRANSLATE_NOOP("SceneGraph", "Color")},
        {QStringLiteral("bool"), QT_TRANSLATE_NOOP("SceneGraph", "On or off")},
    };
    const char *label = labels.value(type, nullptr);
    return label ? QCoreApplication::translate("SceneGraph", label) : type;
}

bool portsCompatible(const QString &outputType, const QString &inputType)
{
    const auto read = [](const QString &type) {
        return type == QLatin1String("float") ? std::optional(SocketType::Number) : socketTypeFromName(type);
    };
    const std::optional<SocketType> from = read(outputType);
    const std::optional<SocketType> to = read(inputType);
    return from && to && socketsConnect(*from, *to);
}

QString translated(const QString &english)
{
    if (english.isEmpty())
        return english;
    return QCoreApplication::translate("SceneGraph", english.toUtf8().constData());
}

QSet<QString> unreachableNodes(const SceneDoc &doc)
{
    QHash<QString, QStringList> sources;
    for (const SceneLink &l : doc.links)
        sources[l.toNode].append(l.fromNode);
    QStringList open;
    for (const SceneNode &n : doc.nodes) {
        if (n.type == QLatin1String("output"))
            open.append(n.id);
    }
    QSet<QString> reached(open.cbegin(), open.cend());
    while (!open.isEmpty()) {
        for (const QString &from : sources.value(open.takeLast())) {
            if (!reached.contains(from)) {
                reached.insert(from);
                open.append(from);
            }
        }
    }
    QSet<QString> out;
    for (const SceneNode &n : doc.nodes) {
        if (!reached.contains(n.id))
            out.insert(n.id);
    }
    return out;
}

QList<NodeItem> nodeItems(const SceneDoc &doc, const QList<NodeError> &errors)
{
    const QSet<QString> unreachable = unreachableNodes(doc);
    QList<NodeItem> items;
    for (const SceneNode &node : doc.nodes) {
        const NodeDef *def = nodeDef(node.type);
        NodeItem item;
        item.nodeId = node.id;
        item.type = node.type;
        item.x = node.x;
        item.y = node.y;
        item.width = kNodeWidth;
        item.dimmed = unreachable.contains(node.id);
        item.deletable = node.type != QLatin1String("output");
        if (const NodeError *error = errorOf(errors, node.id))
            item.error = error->message;
        if (!def) {
            item.title = node.title.isEmpty() ? node.type : node.title;
            item.accent = QStringLiteral("neutral");
            if (item.error.isEmpty())
                item.error = QCoreApplication::translate("SceneGraph", "This Drift does not know this node");
            // Its wires stay visible, on ports named after them.
            QStringList seen;
            for (const SceneLink &l : doc.links) {
                if (l.toNode == node.id && !seen.contains(l.toSocket)) {
                    seen << l.toSocket;
                    NodePortView port;
                    port.id = port.label = l.toSocket;
                    port.connected = true;
                    item.inputs.append(port);
                }
                if (l.fromNode == node.id && !seen.contains(QLatin1Char('>') + l.fromSocket)) {
                    seen << QLatin1Char('>') + l.fromSocket;
                    NodePortView port;
                    port.id = port.label = l.fromSocket;
                    port.connected = true;
                    item.outputs.append(port);
                }
            }
            items.append(item);
            continue;
        }
        item.title = node.title.isEmpty() ? translated(def->label) : node.title;
        item.category = def->category;
        item.accent = def->accent;
        for (const SocketDef &o : nodeOutputs(node))
            item.outputs.append(outputView(doc, node, o));
        for (const SocketDef &socket : nodeInputs(node)) {
            if (!inputUsed(node, socket.id))
                continue;
            if (!socket.list) {
                NodePortView in = inputView(doc, node, socket);
                in.connected = std::any_of(doc.links.cbegin(), doc.links.cend(), [&](const SceneLink &l) {
                    return l.toNode == node.id && l.toSocket == socket.id;
                });
                item.inputs.append(in);
                continue;
            }
            const int wires = int(std::count_if(doc.links.cbegin(), doc.links.cend(), [&](const SceneLink &l) {
                return l.toNode == node.id && l.toSocket == socket.id;
            }));
            for (int i = 0; i <= wires; ++i) {
                NodePortView in;
                in.id = socket.id + QLatin1Char('#') + QString::number(i);
                in.label = i == 0 ? translated(socket.label) : QString();
                in.type = portType(socket.type);
                in.typeLabel = portTypeLabel(in.type);
                in.connected = i < wires;
                item.inputs.append(in);
            }
        }
        for (const OptionDef &option : def->options) {
            if (option.kind == OptionKind::Choice || option.kind == OptionKind::Toggle)
                item.inputs.append(optionView(node, option));
        }
        items.append(item);
    }
    return items;
}

QList<EdgeItem> edgeItems(const SceneDoc &doc)
{
    QList<EdgeItem> items;
    QHash<QString, int> counts;
    for (const SceneLink &l : doc.links) {
        const SceneNode *from = doc.node(l.fromNode);
        const SceneNode *to = doc.node(l.toNode);
        if (!from || !to)
            continue;
        const std::optional<SocketDef> output = nodeOutput(*from, l.fromSocket);
        const std::optional<SocketDef> input = nodeInput(*to, l.toSocket);
        QString port = l.toSocket;
        if (input && input->list)
            port += QLatin1Char('#') + QString::number(counts[l.to()]++);
        items.append({l.from() + QLatin1Char('>') + l.toNode + QLatin1Char('.') + port, l.fromNode, l.fromSocket,
                      l.toNode, port, output ? portType(output->type) : QString()});
    }
    return items;
}

QList<NodeGraphController::CatalogEntry> catalogEntries()
{
    static const QHash<QString, const char *> categories{
        {QStringLiteral("values"), QT_TRANSLATE_NOOP("SceneGraph", "Values")},
        {QStringLiteral("geometry"), QT_TRANSLATE_NOOP("SceneGraph", "Geometry")},
        {QStringLiteral("clones"), QT_TRANSLATE_NOOP("SceneGraph", "Clones")},
        {QStringLiteral("materials"), QT_TRANSLATE_NOOP("SceneGraph", "Materials")},
        {QStringLiteral("scene"), QT_TRANSLATE_NOOP("SceneGraph", "Scene")},
        {QStringLiteral("script"), QT_TRANSLATE_NOOP("SceneGraph", "Script")},
    };
    QList<NodeGraphController::CatalogEntry> out;
    for (const NodeDef &def : allNodeDefs()) {
        if (def.type == QLatin1String("output"))
            continue;
        NodeGraphController::CatalogEntry entry;
        entry.type = def.type;
        entry.label = translated(def.label);
        entry.category = QCoreApplication::translate("SceneGraph", categories.value(def.category, ""));
        entry.description = translated(def.description);
        entry.accent = def.accent;
        for (const SocketDef &s : def.inputs)
            entry.inputs.append({s.id, portType(s.type)});
        for (const SocketDef &s : def.outputs)
            entry.outputs.append({s.id, portType(s.type)});
        entry.keywords = def.keywords;
        out.append(entry);
    }
    return out;
}

QString freeNodeId(const SceneDoc &doc, const QString &type, const QSet<QString> &taken)
{
    QString id = type;
    for (int i = 2; doc.node(id) || taken.contains(id); ++i)
        id = type + QString::number(i);
    return id;
}

bool canWire(const SceneDoc &doc, const QString &fromNode, const QString &fromPort, const QString &toNode,
             const QString &toPort)
{
    const SceneNode *from = doc.node(fromNode);
    const SceneNode *to = doc.node(toNode);
    if (!from || !to || from == to)
        return false;
    const std::optional<SocketDef> output = nodeOutput(*from, fromPort);
    const std::optional<SocketDef> input = nodeInput(*to, parsePort(toPort).socket);
    if (!output || !input || !socketsConnect(output->type, input->type))
        return false;
    QStringList open{toNode};
    QSet<QString> seen{toNode};
    while (!open.isEmpty()) {
        const QString at = open.takeLast();
        if (at == fromNode)
            return false;
        for (const SceneLink &l : doc.links) {
            if (l.fromNode == at && !seen.contains(l.toNode)) {
                seen.insert(l.toNode);
                open.append(l.toNode);
            }
        }
    }
    return true;
}

SceneOp connectOp(const QString &fromNode, const QString &fromPort, const QString &toNode, const QString &toPort)
{
    const PortRef to = parsePort(toPort);
    SceneOp op = makeOp(SceneOp::Kind::Connect);
    op.from = fromNode + QLatin1Char('.') + fromPort;
    op.to = toNode + QLatin1Char('.') + to.socket;
    if (to.index >= 0)
        op.index = to.index;
    return op;
}

QList<SceneOp> disconnectOps(const SceneDoc &doc, const QString &node, const QString &port)
{
    const PortRef ref = parsePort(port);
    int index = 0;
    for (const SceneLink &l : doc.links) {
        if (l.toNode != node || l.toSocket != ref.socket)
            continue;
        if (ref.index >= 0 && index++ != ref.index)
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Disconnect);
        op.to = l.to();
        op.from = l.from();
        return {op};
    }
    return {};
}

QList<SceneOp> removeOps(const SceneDoc &doc, const QStringList &nodes, bool force)
{
    QList<SceneOp> ops;
    for (const QString &id : nodes) {
        const SceneNode *n = doc.node(id);
        if (!n || n->type == QLatin1String("output"))
            continue;
        SceneOp op = makeOp(SceneOp::Kind::Remove);
        op.node = id;
        op.force = force;
        ops.append(op);
    }
    return ops;
}

Copied copyNodes(const SceneDoc &doc, const QStringList &nodes)
{
    Copied out;
    QSet<QString> ids;
    for (const SceneNode &n : doc.nodes) {
        if (nodes.contains(n.id) && n.type != QLatin1String("output")) {
            out.nodes.append(n);
            ids.insert(n.id);
        }
    }
    for (const SceneLink &l : doc.links) {
        if (ids.contains(l.fromNode) && ids.contains(l.toNode))
            out.links.append(l);
    }
    return out;
}

QList<SceneOp> pasteOps(const SceneDoc &doc, const Copied &copied, double dx, double dy, QStringList *created)
{
    QList<SceneOp> ops;
    QHash<QString, QString> renamed;
    QSet<QString> taken;
    for (const SceneNode &n : copied.nodes) {
        SceneOp op = makeOp(SceneOp::Kind::Add);
        op.type = n.type;
        op.node = freeNodeId(doc, n.type, taken);
        taken.insert(op.node);
        renamed.insert(n.id, op.node);
        if (!n.title.isEmpty())
            op.title = n.title;
        op.inputs = n.inputs;
        op.options = n.options;
        op.x = n.x + dx;
        op.y = n.y + dy;
        ops.append(op);
        created->append(op.node);
    }
    for (const SceneLink &l : copied.links) {
        SceneOp op = makeOp(SceneOp::Kind::Connect);
        op.from = renamed.value(l.fromNode) + QLatin1Char('.') + l.fromSocket;
        op.to = renamed.value(l.toNode) + QLatin1Char('.') + l.toSocket;
        ops.append(op);
    }
    return ops;
}

QList<SceneOp> reorderExposedOps(const SceneDoc &doc, const QString &key, int offset)
{
    QList<ExposedInput> order = doc.exposed;
    const auto it = std::find_if(order.cbegin(), order.cend(), [&](const ExposedInput &e) { return e.key == key; });
    if (it == order.cend())
        return {};
    const qsizetype from = it - order.cbegin();
    const qsizetype to = std::clamp<qsizetype>(from + offset, 0, order.size() - 1);
    if (from == to)
        return {};
    order.move(from, to);
    QList<SceneOp> ops;
    for (const ExposedInput &e : std::as_const(doc.exposed)) {
        SceneOp op = makeOp(SceneOp::Kind::Unexpose);
        op.key = e.key;
        op.force = true;
        ops.append(op);
    }
    for (const ExposedInput &e : std::as_const(order)) {
        SceneOp op = makeOp(SceneOp::Kind::Expose);
        op.input = e.node + QLatin1Char('.') + e.input;
        if (!e.component.isEmpty())
            op.input += QLatin1Char('.') + e.component;
        op.key = e.key;
        op.label = e.label;
        op.group = e.group;
        op.min = e.min;
        op.max = e.max;
        op.step = e.step;
        ops.append(op);
    }
    return ops;
}

const ExposedInput *exposedEntry(const SceneDoc &doc, const QString &node, const QString &input,
                                 const QString &component)
{
    for (const ExposedInput &e : doc.exposed) {
        if (e.node == node && e.input == input && e.component == component)
            return &e;
    }
    return nullptr;
}

} // namespace drift::scenegraph
