#include "app/scenegraph/SceneOps.h"

#include "app/scenegraph/SceneRegistry.h"
#include "engine/gpu/effects/GpuEffectDefinition.h"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>

namespace drift::scenegraph {

namespace {

constexpr double kColumnWidth = 260.0;
constexpr double kRowHeight = 220.0;

struct Failure
{
    QString code;
    QString message;
};

[[noreturn]] void fail(const char *code, const QString &message)
{
    throw Failure{QLatin1String(code), message};
}

bool isValued(SocketType type)
{
    return type == SocketType::Number || type == SocketType::Vec3 || type == SocketType::Color || type == SocketType::Bool;
}

struct End
{
    QString node;
    QString socket;
    QString component;
};

End splitEnd(const QString &text, bool component = false)
{
    const QStringList parts = text.split(QLatin1Char('.'));
    const bool one = component && parts.size() == 3
                     && (parts.at(2) == QLatin1String("x") || parts.at(2) == QLatin1String("y") || parts.at(2) == QLatin1String("z"));
    if (parts.size() != 2 && !one)
        fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" does not name a socket; write \"node.socket\"").arg(text.left(kMaxTextLength)));
    return {parts.at(0), parts.at(1), one ? parts.at(2) : QString()};
}

class Editor
{
public:
    Editor(const SceneDoc &doc, const EditContext &context)
        : m_doc(doc)
        , m_context(context)
    {
    }

    void apply(const SceneOp &op)
    {
        switch (op.kind) {
        case SceneOp::Kind::Add: add(op); break;
        case SceneOp::Kind::Set: set(op); break;
        case SceneOp::Kind::Remove: remove(op); break;
        case SceneOp::Kind::Connect: connect(op); break;
        case SceneOp::Kind::Disconnect: disconnect(op); break;
        case SceneOp::Kind::Expose: expose(op); break;
        case SceneOp::Kind::Unexpose: unexpose(op); break;
        case SceneOp::Kind::Move: move(op); break;
        }
    }

    EditResult finish()
    {
        layOut();
        sortScene(m_doc);
        // A node or key that a later op of the batch took away again is not a result.
        erase(m_created, [&](const QString &id) { return !m_doc.node(id); });
        erase(m_exposed, [&](const QString &key) {
            return std::none_of(m_doc.exposed.begin(), m_doc.exposed.end(), [&](const ExposedInput &e) { return e.key == key; });
        });
        return {m_doc, {}, {}, -1, m_created, m_exposed};
    }

private:
    template<typename List, typename Predicate>
    static void erase(List &list, Predicate predicate)
    {
        list.erase(std::remove_if(list.begin(), list.end(), predicate), list.end());
    }

    SceneNode &node(const QString &id)
    {
        SceneNode *n = m_doc.node(id);
        if (!n)
            fail("not_found", QCoreApplication::translate("SceneGraph", "There is no node \"%1\"").arg(id.left(kMaxTextLength)));
        return *n;
    }

    SocketDef inputOf(const SceneNode &n, const QString &id)
    {
        const std::optional<SocketDef> s = nodeInput(n, id);
        if (!s)
            fail("not_found", QCoreApplication::translate("SceneGraph", "\"%1\" has no input \"%2\"").arg(n.id, id.left(kMaxTextLength)));
        return *s;
    }

    static QString shortText(const QString &raw)
    {
        const QString clean = cleanText(raw);
        if (textLength(clean) > kMaxTextLength)
            fail("limit", QCoreApplication::translate("SceneGraph", "The text is longer than %1 characters").arg(kMaxTextLength));
        return clean;
    }

    static double coordinate(double value)
    {
        if (!std::isfinite(value) || std::abs(value) > kMaxPosition)
            fail("bad_args", QCoreApplication::translate("SceneGraph", "The position is out of range"));
        return value;
    }

    // --- nodes ---

    void add(const SceneOp &op)
    {
        const NodeDef *def = nodeDef(op.type);
        if (!def)
            fail("unknown_type", QCoreApplication::translate("SceneGraph", "There is no node type \"%1\"").arg(op.type.left(kMaxTextLength)));
        if (op.type == QLatin1String("output"))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "A scene has exactly one Output"));
        if (m_doc.nodes.size() >= kMaxNodes)
            fail("limit", QCoreApplication::translate("SceneGraph", "A scene has at most %1 nodes").arg(kMaxNodes));
        SceneNode n;
        n.type = op.type;
        n.id = op.node;
        if (n.id.isEmpty()) {
            n.id = n.type;
            for (int i = 2; m_doc.node(n.id); ++i)
                n.id = n.type + QString::number(i);
        } else if (!isValidNodeId(n.id)) {
            fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" is not a valid node id: use a-z, 0-9 and _").arg(n.id.left(kMaxTextLength)));
        } else if (m_doc.node(n.id)) {
            fail("bad_args", QCoreApplication::translate("SceneGraph", "There is already a node \"%1\"").arg(n.id));
        }
        n.title = shortText(op.title.value_or(QString()));
        setOptions(n, op.options);
        setInputs(n, op.inputs);
        if (op.x.has_value() != op.y.has_value())
            fail("bad_args", QCoreApplication::translate("SceneGraph", "Give both x and y, or neither"));
        if (op.x) {
            n.x = coordinate(*op.x);
            n.y = coordinate(*op.y);
        } else {
            m_unplaced.append(n.id);
        }
        m_created.append(n.id);
        m_doc.nodes.append(n);
    }

    void set(const SceneOp &op)
    {
        SceneNode n = node(op.node);
        if ((!op.inputs.isEmpty() || !op.options.isEmpty()) && !nodeDef(n.type))
            fail("unknown_type", QCoreApplication::translate("SceneGraph", "This Drift does not know the node type of \"%1\"").arg(n.id));
        if (op.title)
            n.title = shortText(*op.title);
        const SceneNode before = n;
        setOptions(n, op.options);
        setInputs(n, op.inputs);
        node(op.node) = n;
        if (n.type == QLatin1String("script") && !op.options.isEmpty())
            refitScript(before, op.force);
    }

    void setOptions(SceneNode &n, const QVariantMap &options)
    {
        const NodeDef *def = nodeDef(n.type);
        const QVariant preset = optionValue(n, QStringLiteral("preset"));
        for (auto it = options.begin(); it != options.end(); ++it) {
            const OptionDef *o = def->option(it.key());
            if (!o)
                fail("not_found", QCoreApplication::translate("SceneGraph", "\"%1\" has no option \"%2\"").arg(n.id, it.key().left(kMaxTextLength)));
            if (it->isNull()) {
                n.options.remove(it.key());
                continue;
            }
            QString why;
            if (!checkOption(*o, *it, &why))
                fail("bad_args", why);
            n.options.insert(it.key(), *it);
        }
        // Another preset is another material: its values start anew.
        if (optionValue(n, QStringLiteral("preset")) != preset)
            n.inputs.clear();
    }

    void setInputs(SceneNode &n, const QVariantMap &inputs)
    {
        const QList<SocketDef> sockets = nodeInputs(n);
        for (auto it = inputs.begin(); it != inputs.end(); ++it) {
            const auto s = std::find_if(sockets.begin(), sockets.end(), [&](const SocketDef &x) { return x.id == it.key(); });
            if (s == sockets.end())
                fail("not_found", QCoreApplication::translate("SceneGraph", "\"%1\" has no input \"%2\"").arg(n.id, it.key().left(kMaxTextLength)));
            if (it->isNull()) {
                n.inputs.remove(it.key());
                continue;
            }
            QString why;
            const std::optional<QVariant> value = readSocketValue(*s, *it, &why);
            if (!value)
                fail("bad_args", why);
            if (*value == s->def)
                n.inputs.remove(it.key());
            else
                n.inputs.insert(it.key(), *value);
        }
    }

    // After its sockets changed, drops the values, wires and parameters of a Script that no longer fit.
    void refitScript(const SceneNode &before, bool force)
    {
        const SceneNode now = node(before.id);
        SceneNode &n = node(before.id);
        for (auto it = now.inputs.begin(); it != now.inputs.end(); ++it) {
            const std::optional<SocketDef> s = nodeInput(now, it.key());
            const std::optional<QVariant> value = s ? readSocketValue(*s, *it) : std::nullopt;
            if (!value || *value == s->def)
                n.inputs.remove(it.key());
        }
        erase(m_doc.links, [&](const SceneLink &l) {
            if (l.toNode != now.id && l.fromNode != now.id)
                return false;
            const SceneNode *source = m_doc.node(l.fromNode);
            const SceneNode *target = m_doc.node(l.toNode);
            const std::optional<SocketDef> from = nodeOutput(*source, l.fromSocket);
            const std::optional<SocketDef> to = nodeInput(*target, l.toSocket);
            // A wire of a node this Drift does not know stays with it.
            if ((!from && !nodeDef(source->type)) || (!to && !nodeDef(target->type)))
                return false;
            return !from || !to || !socketsConnect(from->type, to->type);
        });
        const QList<ExposedInput> all = m_doc.exposed;
        for (const ExposedInput &e : all) {
            if (e.node != now.id)
                continue;
            const std::optional<SocketDef> old = nodeInput(before, e.input);
            const std::optional<SocketDef> s = nodeInput(now, e.input);
            if (!s || (old && old->type != s->type))
                dropExposed(e, before, force);
        }
    }

    void remove(const SceneOp &op)
    {
        const SceneNode n = node(op.node);
        if (n.type == QLatin1String("output"))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "The Output cannot be deleted"));
        const QList<ExposedInput> all = m_doc.exposed;
        for (const ExposedInput &e : all)
            if (e.node == n.id)
                dropExposed(e, n, op.force);
        erase(m_doc.links, [&](const SceneLink &l) { return l.fromNode == n.id || l.toNode == n.id; });
        erase(m_doc.nodes, [&](const SceneNode &x) { return x.id == n.id; });
        m_unplaced.removeAll(n.id);
    }

    void move(const SceneOp &op)
    {
        SceneNode &n = node(op.node);
        if (!op.x || !op.y)
            fail("bad_args", QCoreApplication::translate("SceneGraph", "Give x and y"));
        n.x = coordinate(*op.x);
        n.y = coordinate(*op.y);
        m_unplaced.removeAll(n.id);
    }

    // --- wires ---

    void connect(const SceneOp &op)
    {
        const End from = splitEnd(op.from);
        const End to = splitEnd(op.to);
        const std::optional<SocketDef> output = nodeOutput(node(from.node), from.socket);
        if (!output)
            fail("not_found", QCoreApplication::translate("SceneGraph", "\"%1\" has no output \"%2\"").arg(from.node, from.socket.left(kMaxTextLength)));
        const SocketDef input = inputOf(node(to.node), to.socket);
        if (!socketsConnect(output->type, input.type)) {
            fail("type_mismatch", QCoreApplication::translate("SceneGraph", "\"%1\" takes %2, not %3")
                                      .arg(op.to, socketTypeName(input.type), socketTypeName(output->type)));
        }
        if (op.index && (!input.list || *op.index < 0))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "Only a list input takes an index, from 0"));
        for (const ExposedInput &e : std::as_const(m_doc.exposed))
            if (e.node == to.node && e.input == to.socket)
                fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" is exposed. Unexpose it first").arg(op.to));
        if (leadsTo(to.node, from.node))
            fail("cycle", QCoreApplication::translate("SceneGraph", "This wire would make \"%1\" feed itself").arg(from.node));

        const SceneLink link{from.node, from.socket, to.node, to.socket};
        const auto intoInput = [&](const SceneLink &l) { return l.toNode == link.toNode && l.toSocket == link.toSocket; };
        if (m_doc.links.contains(link) && !op.index)
            return;
        QList<SceneLink> wires;
        for (const SceneLink &l : std::as_const(m_doc.links))
            if (input.list && intoInput(l) && l != link)
                wires.append(l);
        wires.insert(op.index ? std::min(qsizetype(*op.index), wires.size()) : wires.size(), link);
        if (wires.size() > (input.type == SocketType::Light ? kMaxLightLinks : kMaxListLinks))
            fail("limit", QCoreApplication::translate("SceneGraph", "Too many wires into \"%1\"").arg(op.to));
        erase(m_doc.links, intoInput);
        m_doc.links += wires;
        if (m_doc.links.size() > kMaxLinks)
            fail("limit", QCoreApplication::translate("SceneGraph", "A scene has at most %1 wires").arg(kMaxLinks));
    }

    void disconnect(const SceneOp &op)
    {
        const End to = splitEnd(op.to);
        node(to.node);
        QList<SceneLink> wires;
        for (const SceneLink &l : std::as_const(m_doc.links))
            if (l.toNode == to.node && l.toSocket == to.socket && (op.from.isEmpty() || l.from() == op.from))
                wires.append(l);
        if (wires.isEmpty())
            fail("not_found", QCoreApplication::translate("SceneGraph", "There is no such wire into \"%1\"").arg(op.to));
        if (wires.size() > 1)
            fail("bad_args", QCoreApplication::translate("SceneGraph", "Several wires go into \"%1\"; say with \"from\" which one").arg(op.to));
        m_doc.links.removeOne(wires.first());
    }

    bool leadsTo(const QString &start, const QString &goal) const
    {
        QStringList open{start};
        QSet<QString> seen{start};
        while (!open.isEmpty()) {
            const QString at = open.takeLast();
            if (at == goal)
                return true;
            for (const SceneLink &l : m_doc.links) {
                if (l.fromNode == at && !seen.contains(l.toNode)) {
                    seen.insert(l.toNode);
                    open.append(l.toNode);
                }
            }
        }
        return false;
    }

    // --- exposed inputs ---

    void expose(const SceneOp &op)
    {
        const End end = splitEnd(op.input, true);
        const SceneNode n = node(end.node);
        const SocketDef s = inputOf(n, end.socket);
        if (!isValued(s.type) || s.list || (!end.component.isEmpty() && s.type != SocketType::Vec3))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" cannot be exposed").arg(op.input));
        for (const SceneLink &l : std::as_const(m_doc.links))
            if (l.toNode == end.node && l.toSocket == end.socket)
                fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" is connected. Disconnect it first").arg(op.input));
        const bool numeric = s.type == SocketType::Number || s.type == SocketType::Vec3;
        if (!numeric && (op.min || op.max || op.step))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "Only a number has a range"));

        for (ExposedInput &e : m_doc.exposed) {
            if (e.node != end.node || e.input != end.socket)
                continue;
            if (e.component == end.component) {
                if (!op.key.isEmpty() && op.key != e.key)
                    fail("bad_args", QCoreApplication::translate("SceneGraph", "The key \"%1\" is fixed; change the label instead").arg(e.key));
                describe(e, op, s);
                return;
            }
            if (e.component.isEmpty() || end.component.isEmpty())
                fail("bad_args", QCoreApplication::translate("SceneGraph", "\"%1\" is already exposed as \"%2\"").arg(op.input, e.key));
        }
        if (m_doc.exposed.size() >= kMaxExposed)
            fail("limit", QCoreApplication::translate("SceneGraph", "A scene exposes at most %1 inputs").arg(kMaxExposed));

        ExposedInput e;
        e.node = end.node;
        e.input = end.socket;
        e.component = end.component;
        e.label = s.label;
        if (!end.component.isEmpty())
            e.label += QLatin1Char(' ') + end.component.toUpper();
        if (numeric) {
            const QVariant value = inputValue(n, s);
            const QVariantList numbers = s.type == SocketType::Vec3 ? value.toList() : QVariantList{value};
            e.min = s.softMin;
            e.max = s.softMax;
            for (qsizetype i = 0; i < numbers.size(); ++i) {
                if (!e.component.isEmpty() && e.component != QStringLiteral("xyz").sliced(i, 1))
                    continue;
                e.min = std::min(*e.min, numbers.at(i).toDouble());
                e.max = std::max(*e.max, numbers.at(i).toDouble());
            }
            e.step = s.step;
        }
        describe(e, op, s);
        // A key a clip still has values for may be asked for by name: that brings them back.
        e.key = op.key.isEmpty() ? newKey(e, op.label.value_or(QString())) : op.key;
        if (!isValidParameterKey(e.key) || !keyIsFree(e, false))
            fail("bad_args", QCoreApplication::translate("SceneGraph", "The key \"%1\" is invalid, reserved or in use").arg(e.key.left(kMaxTextLength)));
        m_doc.exposed.append(e);
        m_exposed.append(e.key);
    }

    static void describe(ExposedInput &e, const SceneOp &op, const SocketDef &s)
    {
        if (op.label)
            e.label = shortText(*op.label);
        if (op.group)
            e.group = shortText(*op.group);
        if (op.min)
            e.min = op.min;
        if (op.max)
            e.max = op.max;
        if (op.step)
            e.step = op.step;
        const bool bad = (e.min && (!std::isfinite(*e.min) || *e.min < s.min)) || (e.max && (!std::isfinite(*e.max) || *e.max > s.max))
                         || (e.min && e.max && *e.min >= *e.max) || (e.step && (!std::isfinite(*e.step) || *e.step <= 0));
        if (bad)
            fail("bad_args", QCoreApplication::translate("SceneGraph", "The range of \"%1\" is empty or goes beyond what the input takes").arg(e.input));
    }

    bool keyIsFree(const ExposedInput &candidate, bool avoidUsed) const
    {
        QSet<QString> taken;
        for (const ExposedInput &e : m_doc.exposed) {
            const QStringList keys = parameterKeys(m_doc, e);
            taken.insert(e.key);
            taken.unite(QSet<QString>(keys.begin(), keys.end()));
        }
        const QStringList wanted = parameterKeys(m_doc, candidate);
        return !taken.contains(candidate.key) && std::none_of(wanted.begin(), wanted.end(), [&](const QString &key) {
            return taken.contains(key) || isReservedGpuUniform(key) || (avoidUsed && m_context.keyUses.value(key) > 0);
        });
    }

    // From the label, else the input's name: "Cage Color" and "baseColor" give cage_color and base_color.
    QString newKey(ExposedInput e, const QString &label) const
    {
        const auto slug = [](const QString &text) {
            QString out;
            for (const QChar c : text) {
                const char16_t u = c.unicode();
                const bool upper = u >= 'A' && u <= 'Z';
                if (upper && !out.isEmpty() && !out.endsWith(QLatin1Char('_')) && !out.back().isDigit() && text != text.toUpper())
                    out += QLatin1Char('_');
                if (upper || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9' && !out.isEmpty()))
                    out += c.toLower();
                else if (!out.isEmpty() && !out.endsWith(QLatin1Char('_')))
                    out += QLatin1Char('_');
            }
            out.truncate(40); // leaves room for a number
            while (out.endsWith(QLatin1Char('_')))
                out.chop(1);
            return out;
        };
        QString base = slug(label);
        if (base.isEmpty())
            base = slug(e.component.isEmpty() ? e.input : e.input + QLatin1Char('_') + e.component);
        e.key = base;
        for (int i = 2; !isValidParameterKey(e.key) || !keyIsFree(e, true); ++i)
            e.key = base + QLatin1Char('_') + QString::number(i);
        return e.key;
    }

    void unexpose(const SceneOp &op)
    {
        const auto it = std::find_if(m_doc.exposed.begin(), m_doc.exposed.end(), [&](const ExposedInput &e) { return e.key == op.key; });
        if (it == m_doc.exposed.end())
            fail("not_found", QCoreApplication::translate("SceneGraph", "No input is exposed as \"%1\"").arg(op.key.left(kMaxTextLength)));
        const ExposedInput e = *it;
        dropExposed(e, node(e.node), op.force);
    }

    // `owner` is the node as it was while the entry fitted, for the keys of a whole vec3.
    void dropExposed(const ExposedInput &e, const SceneNode &owner, bool force)
    {
        SceneDoc doc;
        doc.nodes.append(owner);
        const QStringList keys = parameterKeys(doc, e);
        int uses = 0;
        for (const QString &key : keys)
            uses = std::max(uses, m_context.keyUses.value(key));
        if (uses > 0 && !force)
            fail("in_use", QCoreApplication::translate("SceneGraph", "%n clip(s) use the parameter \"%1\"", nullptr, uses).arg(e.key));
        m_doc.exposed.removeOne(e);
    }

    // --- layout ---

    // New nodes go into the column of their distance from the Output, below what is there.
    void layOut()
    {
        if (m_unplaced.isEmpty())
            return;
        QHash<QString, QStringList> next;
        for (const SceneLink &l : std::as_const(m_doc.links))
            next[l.fromNode].append(l.toNode);
        QHash<QString, int> depths;
        QSet<QString> open; // a file may hold a cycle
        const std::function<int(const QString &)> depth = [&](const QString &id) {
            if (const auto it = depths.find(id); it != depths.end())
                return *it;
            if (open.contains(id))
                return 0;
            open.insert(id);
            int out = 1;
            for (const QString &to : next.value(id))
                out = std::max(out, depth(to) + 1);
            open.remove(id);
            depths.insert(id, out);
            return out;
        };
        const auto isOutput = [](const SceneNode &n) { return n.type == QLatin1String("output"); };
        const SceneNode output = *std::find_if(m_doc.nodes.begin(), m_doc.nodes.end(), isOutput);
        depths.insert(output.id, 0);
        QSet<QString> waiting(m_unplaced.begin(), m_unplaced.end());
        for (const QString &id : std::as_const(m_unplaced)) {
            const double x = std::max(-kMaxPosition, output.x - depth(id) * kColumnWidth);
            double y = output.y;
            const auto taken = [&](const SceneNode &n) {
                return !waiting.contains(n.id) && std::abs(n.x - x) < kColumnWidth && std::abs(n.y - y) < kRowHeight;
            };
            while (y + kRowHeight <= kMaxPosition && std::any_of(m_doc.nodes.begin(), m_doc.nodes.end(), taken))
                y += kRowHeight;
            SceneNode &n = node(id);
            n.x = x;
            n.y = y;
            waiting.remove(id);
        }
    }

    SceneDoc m_doc;
    const EditContext &m_context;
    QStringList m_created;
    QStringList m_exposed;
    QStringList m_unplaced;
};

} // namespace

SceneDoc defaultScene()
{
    const auto add = [](const char *type, const char *node, double x, double y, const QVariantMap &inputs = {}) {
        SceneOp op;
        op.kind = SceneOp::Kind::Add;
        op.type = QLatin1String(type);
        op.node = QLatin1String(node);
        op.x = x;
        op.y = y;
        op.inputs = inputs;
        return op;
    };
    const auto connect = [](const char *from, const char *to) {
        SceneOp op;
        op.kind = SceneOp::Kind::Connect;
        op.from = QLatin1String(from);
        op.to = QLatin1String(to);
        return op;
    };
    const auto expose = [](const char *input, const char *key, const QString &label) {
        SceneOp op;
        op.kind = SceneOp::Kind::Expose;
        op.input = QLatin1String(input);
        op.key = QLatin1String(key);
        op.label = label;
        return op;
    };
    SceneOp radius = expose("ball.radius", "radius", QCoreApplication::translate("SceneGraph", "Radius"));
    radius.min = 10;
    radius.max = 400;
    SceneOp speed = expose("clock.speed", "speed", QCoreApplication::translate("SceneGraph", "Speed"));
    speed.min = 0;
    speed.max = 360;
    const SceneOp tint = expose("paint.baseColor", "tint", QCoreApplication::translate("SceneGraph", "Tint"));

    const EditResult result = applyOps(emptyScene(), {
        add("sphere", "ball", -4 * kColumnWidth, -kRowHeight),
        add("pbr", "paint", -4 * kColumnWidth, 0.5 * kRowHeight, {{QStringLiteral("baseColor"), QStringLiteral("#4fa3ff")}}),
        add("set_material", "painted", -3 * kColumnWidth, -kRowHeight),
        add("time", "clock", -4 * kColumnWidth, 2.5 * kRowHeight, {{QStringLiteral("speed"), 60.0}}),
        add("vector", "turn", -3 * kColumnWidth, 2.5 * kRowHeight),
        add("transform", "spin", -2 * kColumnWidth, -kRowHeight),
        add("light_directional", "sun", -2 * kColumnWidth, 0.5 * kRowHeight),
        add("environment", "sky", -2 * kColumnWidth, 2.5 * kRowHeight),
        connect("clock.time", "turn.y"),
        connect("ball.geometry", "painted.geometry"),
        connect("paint.material", "painted.material"),
        connect("painted.geometry", "spin.geometry"),
        connect("turn.vector", "spin.rotate"),
        connect("spin.geometry", "out.geometry"),
        connect("sun.light", "out.light"),
        connect("sky.environment", "out.environment"),
        radius, speed, tint});
    Q_ASSERT(result.ok());
    return result.doc;
}

EditResult applyOps(const SceneDoc &doc, const QList<SceneOp> &ops, const EditContext &context)
{
    int index = -1;
    try {
        if (ops.isEmpty() || ops.size() > kMaxOps)
            fail("bad_args", QCoreApplication::translate("SceneGraph", "A batch has 1 to %1 operations").arg(kMaxOps));
        Editor editor(doc, context);
        for (const SceneOp &op : ops) {
            ++index;
            editor.apply(op);
        }
        EditResult result = editor.finish();
        // Reached with several large Scripts. Written to disk, it could not be opened again.
        if (writeScene(result.doc).size() > kMaxSceneBytes) {
            index = -1;
            fail("limit", QCoreApplication::translate("SceneGraph", "The scene exceeds the %1 KiB limit").arg(kMaxSceneBytes / 1024));
        }
        return result;
    } catch (const Failure &failure) {
        const QString where = index >= 0 ? QStringLiteral("ops[%1]: ").arg(index) : QString();
        return {doc, failure.code, where + failure.message, index, {}, {}};
    }
}

} // namespace drift::scenegraph
