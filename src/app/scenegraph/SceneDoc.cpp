#include "app/scenegraph/SceneDoc.h"

#include "app/scenegraph/SceneRegistry.h"
#include "core/base/Json.h"
#include "engine/gpu/effects/GpuEffectDefinition.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHash>
#include <QLocale>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace drift::scenegraph {

namespace {

struct Failure
{
    QString code;
    QString message;
};

[[noreturn]] void fail(const QString &message, const char *code = "invalid")
{
    throw Failure{QLatin1String(code), message};
}

QString tooLong(const QString &what)
{
    return QCoreApplication::translate("SceneGraph", "%1 is longer than %2 characters").arg(what).arg(kMaxTextLength);
}

bool isNumber(const QVariant &v)
{
    return v.typeId() == QMetaType::Double || v.typeId() == QMetaType::LongLong;
}

// JSON has no infinity, but 1e999 parses as one.
bool allFinite(const QVariant &v)
{
    if (v.typeId() == QMetaType::Double)
        return std::isfinite(v.toDouble());
    if (v.typeId() == QMetaType::QVariantList) {
        const QVariantList list = v.toList();
        return std::all_of(list.begin(), list.end(), allFinite);
    }
    if (v.typeId() == QMetaType::QVariantMap) {
        const QVariantMap map = v.toMap();
        return std::all_of(map.begin(), map.end(), allFinite);
    }
    return true;
}

// Removes the keys it reads, so that what is left over is what this version does not know.
class Fields
{
public:
    Fields(const QVariant &value, const QString &where)
        : m_where(where)
    {
        if (value.typeId() != QMetaType::QVariantMap)
            fail(QCoreApplication::translate("SceneGraph", "%1 is not an object").arg(where));
        m_map = value.toMap();
    }

    QString text(const char *key, bool required = false)
    {
        const QVariant v = take(key, required);
        if (v.isValid() && v.typeId() != QMetaType::QString)
            wrong(key);
        return v.toString();
    }
    std::optional<double> number(const char *key)
    {
        const QVariant v = take(key, false);
        if (!v.isValid())
            return std::nullopt;
        if (!isNumber(v))
            wrong(key);
        return v.toDouble();
    }
    QVariantList list(const char *key)
    {
        const QVariant v = take(key, false);
        if (v.isValid() && v.typeId() != QMetaType::QVariantList)
            wrong(key);
        return v.toList();
    }
    QVariantMap object(const char *key)
    {
        const QVariant v = take(key, false);
        if (v.isValid() && v.typeId() != QMetaType::QVariantMap)
            wrong(key);
        return v.toMap();
    }
    QString label(const char *key)
    {
        const QString clean = cleanText(text(key));
        if (textLength(clean) > kMaxTextLength)
            fail(tooLong(m_where + QLatin1Char('.') + QLatin1String(key)), "limit");
        return clean;
    }
    const QVariantMap &rest() const { return m_map; }

private:
    QVariant take(const char *key, bool required)
    {
        const QVariant v = m_map.take(QLatin1String(key));
        if (required && !v.isValid())
            wrong(key);
        return v;
    }
    [[noreturn]] void wrong(const char *key) const
    {
        fail(QCoreApplication::translate("SceneGraph", "%1: \"%2\" is missing or has the wrong type")
                 .arg(m_where, QLatin1String(key)));
    }

    QString m_where;
    QVariantMap m_map;
};

void checkCount(qsizetype count, int limit, const QString &what)
{
    if (count > limit)
        fail(QCoreApplication::translate("SceneGraph", "%1: %2, and the limit is %3").arg(what).arg(count).arg(limit), "limit");
}

SceneNode readNode(const QVariant &value, qsizetype index)
{
    Fields f(value, QStringLiteral("nodes[%1]").arg(index));
    SceneNode node;
    node.id = f.text("id", true);
    if (!isValidNodeId(node.id))
        fail(QCoreApplication::translate("SceneGraph", "nodes[%1] has an invalid id").arg(index));
    node.type = f.text("type", true);
    node.title = f.label("title");
    node.x = f.number("x").value_or(0.0);
    node.y = f.number("y").value_or(0.0);
    if (std::abs(node.x) > kMaxPosition || std::abs(node.y) > kMaxPosition)
        fail(QCoreApplication::translate("SceneGraph", "The position of \"%1\" is out of range").arg(node.id), "limit");
    node.inputs = f.object("inputs");
    node.options = f.object("options");
    node.extra = f.rest();

    if (node.type == QLatin1String("script")) {
        checkCount(node.options.value(QStringLiteral("code")).toString().toUtf8().size(), kMaxScriptBytes,
                   QCoreApplication::translate("SceneGraph", "Bytes of code in \"%1\"").arg(node.id));
        checkCount(node.options.value(QStringLiteral("inputs")).toList().size(), kMaxScriptInputs,
                   QCoreApplication::translate("SceneGraph", "Inputs of \"%1\"").arg(node.id));
        checkCount(node.options.value(QStringLiteral("outputs")).toList().size(), kMaxScriptOutputs,
                   QCoreApplication::translate("SceneGraph", "Outputs of \"%1\"").arg(node.id));
    }
    // A value that does not fit stays as it is, for the compiler to mark.
    const QList<SocketDef> sockets = nodeInputs(node);
    for (const SocketDef &socket : sockets) {
        const auto it = node.inputs.find(socket.id);
        if (it == node.inputs.end())
            continue;
        if (const std::optional<QVariant> read = readSocketValue(socket, *it)) {
            if (*read == socket.def)
                node.inputs.erase(it);
            else
                *it = *read;
        }
    }
    return node;
}

// "node.socket", both of them safe names, and the node there.
std::pair<QString, QString> readEnd(const SceneDoc &doc, const QString &end, const QString &where)
{
    const qsizetype dot = end.indexOf(QLatin1Char('.'));
    std::pair<QString, QString> out{end.left(dot), end.mid(dot + 1)};
    if (dot < 0 || !isValidNodeId(out.first) || !isValidSocketId(out.second))
        fail(QCoreApplication::translate("SceneGraph", "%1 does not name a socket").arg(where));
    if (!doc.node(out.first))
        fail(QCoreApplication::translate("SceneGraph", "%1 names the node \"%2\", which does not exist").arg(where, out.first));
    return out;
}

void readLinks(SceneDoc &doc, const QVariantList &links)
{
    checkCount(links.size(), kMaxLinks, QCoreApplication::translate("SceneGraph", "Links"));
    QSet<QString> seen;
    QHash<QString, int> perInput;
    for (qsizetype i = 0; i < links.size(); ++i) {
        const QString where = QStringLiteral("links[%1]").arg(i);
        Fields f(links.at(i), where);
        SceneLink link;
        std::tie(link.fromNode, link.fromSocket) = readEnd(doc, f.text("from", true), where + QStringLiteral(".from"));
        std::tie(link.toNode, link.toSocket) = readEnd(doc, f.text("to", true), where + QStringLiteral(".to"));
        const QString pair = link.from() + QLatin1Char('>') + link.to();
        if (seen.contains(pair))
            fail(QCoreApplication::translate("SceneGraph", "%1 is there twice").arg(where));
        seen.insert(pair);
        const std::optional<SocketDef> socket = nodeInput(*doc.node(link.toNode), link.toSocket);
        const bool lights = socket && socket->type == SocketType::Light;
        checkCount(++perInput[link.to()], lights ? kMaxLightLinks : kMaxListLinks,
                   QCoreApplication::translate("SceneGraph", "Links into \"%1\"").arg(link.to()));
        doc.links.append(link);
    }
}

void readExposed(SceneDoc &doc, const QVariantList &exposed)
{
    checkCount(exposed.size(), kMaxExposed, QCoreApplication::translate("SceneGraph", "Exposed inputs"));
    QSet<QString> keys;
    QSet<QString> inputs;
    for (qsizetype i = 0; i < exposed.size(); ++i) {
        const QString where = QStringLiteral("exposed[%1]").arg(i);
        Fields f(exposed.at(i), where);
        ExposedInput e;
        e.key = f.text("key", true);
        QString input = f.text("input", true);
        for (const QLatin1String component : {QLatin1String("x"), QLatin1String("y"), QLatin1String("z")}) {
            if (input.count(QLatin1Char('.')) == 2 && input.endsWith(QLatin1Char('.') + component)) {
                e.component = component;
                input.chop(2);
            }
        }
        std::tie(e.node, e.input) = readEnd(doc, input, where + QStringLiteral(".input"));
        e.label = f.label("label");
        e.group = f.label("group");
        e.min = f.number("min");
        e.max = f.number("max");
        e.step = f.number("step");
        if (e.min && e.max && *e.min > *e.max)
            fail(QCoreApplication::translate("SceneGraph", "%1: \"min\" is above \"max\"").arg(where));
        e.extra = f.rest();

        if (inputs.contains(input + QLatin1Char('.') + e.component) || inputs.contains(input + QLatin1Char('.'))
            || (e.component.isEmpty() && inputs.contains(input)))
            fail(QCoreApplication::translate("SceneGraph", "%1: \"%2\" is exposed twice").arg(where, input));
        inputs.insert(input);
        inputs.insert(input + QLatin1Char('.') + e.component);

        const QStringList made = parameterKeys(doc, e);
        for (const QString &key : made) {
            if (!isValidParameterKey(e.key) || isReservedGpuUniform(key))
                fail(QCoreApplication::translate("SceneGraph", "%1: the key is invalid or reserved").arg(where));
            if (keys.contains(key))
                fail(QCoreApplication::translate("SceneGraph", "%1: the key \"%2\" is there twice").arg(where, key));
            keys.insert(key);
        }
        doc.exposed.append(e);
    }
}

SceneDoc readScene(const QByteArray &json)
{
    if (json.size() > kMaxSceneBytes)
        fail(QCoreApplication::translate("SceneGraph", "scene.json exceeds the %1 KiB limit").arg(kMaxSceneBytes / 1024), "limit");
    // Not json::read: it reads without a terminating zero, and Glaze then takes a file that stops
    // between two values for a complete one.
    static constexpr json::detail::ReadOpts kOpts{};
    const std::string text = json.toStdString();
    glz::generic_i64 parsed;
    if (const auto error = glz::read<kOpts>(parsed, text))
        fail(QCoreApplication::translate("SceneGraph", "scene.json is not valid JSON: %1").arg(QString::fromStdString(glz::format_error(error, text))));
    const QVariant root = json::detail::variantFromJson(parsed);
    Fields f(root, QStringLiteral("scene.json"));
    const std::optional<double> format = f.number("format");
    if (!format || *format < 1 || *format != std::floor(*format))
        fail(QCoreApplication::translate("SceneGraph", "scene.json has no valid \"format\""));
    if (*format > kSceneFormat)
        fail(QCoreApplication::translate("SceneGraph", "Made with a newer Drift"), "newer_format");
    if (!allFinite(root))
        fail(QCoreApplication::translate("SceneGraph", "scene.json has a number that is out of range"));

    SceneDoc doc;
    Fields lua(f.object("lua"), QStringLiteral("lua"));
    doc.luaSha256 = lua.text("sha256");
    doc.generator = int(std::clamp(lua.number("generator").value_or(kSceneGenerator), 0.0, 1e9));

    const QVariantList nodes = f.list("nodes");
    checkCount(nodes.size(), kMaxNodes, QCoreApplication::translate("SceneGraph", "Nodes"));
    QSet<QString> ids;
    int outputs = 0;
    for (qsizetype i = 0; i < nodes.size(); ++i) {
        const SceneNode node = readNode(nodes.at(i), i);
        if (ids.contains(node.id))
            fail(QCoreApplication::translate("SceneGraph", "The node id \"%1\" is there twice").arg(node.id));
        ids.insert(node.id);
        outputs += node.type == QLatin1String("output");
        doc.nodes.append(node);
    }
    if (outputs != 1)
        fail(QCoreApplication::translate("SceneGraph", "A scene has exactly one Output, and this one has %1").arg(outputs));
    readLinks(doc, f.list("links"));
    readExposed(doc, f.list("exposed"));
    doc.extra = f.rest();
    sortScene(doc);
    return doc;
}

// One node, link or exposed input per line, so that a diff shows what changed. The Glaze writer
// indents every value onto its own line and passes some control characters through.
class Writer
{
public:
    void raw(const char *text) { m_out += text; }
    void key(const char *name)
    {
        string(QLatin1String(name));
        m_out += ": ";
    }
    void string(const QString &text)
    {
        m_out += '"';
        const QByteArray utf8 = text.toUtf8();
        for (const char c : utf8) {
            if (c == '"' || c == '\\') {
                m_out += '\\';
                m_out += c;
            } else if (c == '\n') {
                m_out += "\\n";
            } else if (c == '\t') {
                m_out += "\\t";
            } else if (static_cast<unsigned char>(c) < 32 || c == 127) {
                static const char digits[] = "0123456789abcdef";
                m_out += "\\u00";
                m_out += digits[(c >> 4) & 15];
                m_out += digits[c & 15];
            } else {
                m_out += c;
            }
        }
        m_out += '"';
    }
    void value(const QVariant &v)
    {
        switch (v.typeId()) {
        case QMetaType::Bool: m_out += v.toBool() ? "true" : "false"; break;
        case QMetaType::QString: string(v.toString()); break;
        case QMetaType::Int:
        case QMetaType::LongLong: m_out += QByteArray::number(v.toLongLong()); break;
        case QMetaType::Double: m_out += formatNumber(v.toDouble()).toLatin1(); break;
        case QMetaType::QStringList:
        case QMetaType::QVariantList: {
            const QVariantList list = v.toList();
            const char *separator = "[";
            for (const QVariant &item : list) {
                m_out += separator;
                value(item);
                separator = ", ";
            }
            m_out += list.isEmpty() ? "[]" : "]";
            break;
        }
        case QMetaType::QVariantMap:
            object({}, v.toMap());
            break;
        default: m_out += "null"; break;
        }
    }
    // The known keys in their order, then the others by name.
    void object(const QList<std::pair<const char *, QVariant>> &known, const QVariantMap &others)
    {
        const char *separator = "{";
        const auto next = [&](const QString &name, const QVariant &v) {
            m_out += separator;
            string(name);
            m_out += ": ";
            value(v);
            separator = ", ";
        };
        for (const auto &[name, v] : known)
            if (v.isValid())
                next(QLatin1String(name), v);
        for (auto it = others.begin(); it != others.end(); ++it)
            next(it.key(), it.value());
        m_out += *separator == '{' ? "{}" : "}";
    }
    QByteArray take() { return std::move(m_out); }

private:
    QByteArray m_out;
};

QVariant unlessEmpty(const QVariantMap &map)
{
    return map.isEmpty() ? QVariant() : QVariant(map);
}

QVariant fromOptional(const std::optional<double> &v)
{
    return v ? QVariant(*v) : QVariant();
}

} // namespace

const SceneNode *SceneDoc::node(const QString &id) const
{
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const SceneNode &n) { return n.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}

SceneNode *SceneDoc::node(const QString &id)
{
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const SceneNode &n) { return n.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}

ParseResult parseScene(const QByteArray &json)
{
    try {
        return {readScene(json), {}, {}};
    } catch (const Failure &failure) {
        return {{}, failure.code, failure.message};
    }
}

QByteArray writeScene(const SceneDoc &scene)
{
    SceneDoc doc = scene;
    sortScene(doc);
    Writer w;
    w.raw("{\n  ");
    w.key("format");
    w.value(kSceneFormat);
    w.raw(",\n  ");
    w.key("lua");
    w.object({{"sha256", doc.luaSha256}, {"generator", doc.generator}}, {});

    const auto array = [&w](const char *name, qsizetype count, const auto &item) {
        w.raw(",\n  ");
        w.key(name);
        w.raw("[");
        for (qsizetype i = 0; i < count; ++i) {
            w.raw(i ? ",\n    " : "\n    ");
            item(i);
        }
        w.raw(count ? "\n  ]" : "]");
    };
    array("nodes", doc.nodes.size(), [&](qsizetype i) {
        const SceneNode &n = doc.nodes.at(i);
        w.object({{"id", n.id},
                  {"type", n.type},
                  {"x", n.x},
                  {"y", n.y},
                  {"title", n.title.isEmpty() ? QVariant() : QVariant(n.title)},
                  {"inputs", unlessEmpty(n.inputs)},
                  {"options", unlessEmpty(n.options)}},
                 n.extra);
    });
    array("links", doc.links.size(), [&](qsizetype i) {
        w.object({{"from", doc.links.at(i).from()}, {"to", doc.links.at(i).to()}}, {});
    });
    array("exposed", doc.exposed.size(), [&](qsizetype i) {
        const ExposedInput &e = doc.exposed.at(i);
        QString input = e.node + QLatin1Char('.') + e.input;
        if (!e.component.isEmpty())
            input += QLatin1Char('.') + e.component;
        w.object({{"key", e.key},
                  {"input", input},
                  {"label", e.label},
                  {"min", fromOptional(e.min)},
                  {"max", fromOptional(e.max)},
                  {"step", fromOptional(e.step)},
                  {"group", e.group}},
                 e.extra);
    });
    for (auto it = doc.extra.begin(); it != doc.extra.end(); ++it) {
        w.raw(",\n  ");
        w.string(it.key());
        w.raw(": ");
        w.value(it.value());
    }
    w.raw("\n}\n");
    return w.take();
}

SceneDoc emptyScene()
{
    SceneDoc doc;
    SceneNode out;
    out.id = QStringLiteral("out");
    out.type = QStringLiteral("output");
    doc.nodes.append(out);
    return doc;
}

void sortScene(SceneDoc &doc)
{
    std::stable_sort(doc.nodes.begin(), doc.nodes.end(), [](const SceneNode &a, const SceneNode &b) { return a.id < b.id; });
    std::stable_sort(doc.links.begin(), doc.links.end(), [](const SceneLink &a, const SceneLink &b) {
        return std::tie(a.toNode, a.toSocket) < std::tie(b.toNode, b.toSocket);
    });
}

QString luaHash(const QByteArray &lua)
{
    QByteArray text = lua;
    text.replace("\r\n", "\n");
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex());
}

bool isLuaKeyword(const QString &name)
{
    static const QSet<QString> words{
        QStringLiteral("and"),    QStringLiteral("break"), QStringLiteral("do"),     QStringLiteral("else"),
        QStringLiteral("elseif"), QStringLiteral("end"),   QStringLiteral("false"),  QStringLiteral("for"),
        QStringLiteral("function"), QStringLiteral("goto"), QStringLiteral("if"),    QStringLiteral("in"),
        QStringLiteral("local"),  QStringLiteral("nil"),   QStringLiteral("not"),    QStringLiteral("or"),
        QStringLiteral("repeat"), QStringLiteral("return"), QStringLiteral("then"),  QStringLiteral("true"),
        QStringLiteral("until"),  QStringLiteral("while")};
    return words.contains(name);
}

namespace {

// Not a regular expression: "$" would accept a trailing line feed.
bool isName(const QString &text, qsizetype maxLength, bool upperCase = false)
{
    if (text.isEmpty() || text.size() > maxLength)
        return false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text.at(i).unicode();
        const bool letter = (c >= 'a' && c <= 'z') || (upperCase && c >= 'A' && c <= 'Z');
        if (!letter && (i == 0 || !((c >= '0' && c <= '9') || c == '_')))
            return false;
    }
    return true;
}

} // namespace

bool isValidNodeId(const QString &id)
{
    return isName(id, 32) && !isLuaKeyword(id);
}

bool isValidSocketId(const QString &id)
{
    return isName(id, 32, true);
}

bool isValidParameterKey(const QString &key)
{
    return isName(key, 48) && !isLuaKeyword(key) && !isReservedGpuUniform(key);
}

QString cleanText(const QString &text)
{
    QString out;
    for (const char32_t c : text.toUcs4()) {
        const QChar::Category category = QChar::category(c);
        const bool reorders = (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0x200E || c == 0x200F
                              || c == 0x061C;
        if (category != QChar::Other_Control && category != QChar::Separator_Line
            && category != QChar::Separator_Paragraph && category != QChar::Other_Surrogate && !reorders)
            out += QString::fromUcs4(&c, 1);
    }
    return out;
}

qsizetype textLength(const QString &text)
{
    return text.toUcs4().size();
}

QStringList parameterKeys(const SceneDoc &doc, const ExposedInput &exposed)
{
    const SceneNode *node = doc.node(exposed.node);
    const std::optional<SocketDef> socket = node ? nodeInput(*node, exposed.input) : std::nullopt;
    if (!socket || socket->type != SocketType::Vec3 || !exposed.component.isEmpty())
        return {exposed.key};
    return {exposed.key + QStringLiteral("_x"), exposed.key + QStringLiteral("_y"), exposed.key + QStringLiteral("_z")};
}

QString formatNumber(double value)
{
    // Not std::to_chars, which has no double overload before macOS 13.3. This one is as exact and as
    // independent of the locale.
    if (value == std::trunc(value) && std::abs(value) < 1e15)
        return QString::number(qlonglong(value));
    return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

} // namespace drift::scenegraph
