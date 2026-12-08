#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/protocol/McpJson.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>
#include <string>

namespace drift::mcp {

namespace {

bool isNullSchema(const QJsonValue &value)
{
    return value.toObject().value(QStringLiteral("type")).toString() == QLatin1String("null");
}

// Glaze writes every number's C++ type range as minimum / maximum. Those say nothing; a range
// set in glz::schema is kept unless it happens to equal one of them.
bool isTypeLimit(const QJsonValue &value)
{
    const double v = value.toDouble();
    return std::fabs(v) >= 3.4e38 || v == -2147483648.0 || v == 2147483647.0 || v == 4294967295.0
           || std::fabs(v) >= 9.2e18;
}

// Glaze's schema in the compact shape the hand-written ones had. Every $ref is replaced by its
// $defs entry, with the property's own keywords (description, a glz::schema range) on top, and
// $defs goes. An optional member's anyOf [T, null] becomes T: leaving it out of "required"
// already says it is optional. Type-range bounds and titles (C++ type names: "int32_t",
// "drift::mcp::SetDurationArgs") are dropped.
QJsonObject compactSchema(const QJsonObject &in, const QJsonObject &defs)
{
    const auto compactValue = [&](const QJsonValue &value) -> QJsonValue {
        if (value.isArray()) {
            QJsonArray out;
            for (const auto &item : value.toArray())
                out.append(item.isObject() ? QJsonValue(compactSchema(item.toObject(), defs)) : item);
            return out;
        }
        return value.isObject() ? QJsonValue(compactSchema(value.toObject(), defs)) : value;
    };
    QJsonObject out;
    const QString ref = in.value(QStringLiteral("$ref")).toString();
    if (ref.startsWith(QLatin1String("#/$defs/")))
        out = compactSchema(defs.value(ref.mid(8)).toObject(), defs);
    QJsonArray branches;
    for (const auto &branch : in.value(QStringLiteral("anyOf")).toArray())
        if (!isNullSchema(branch))
            branches.append(branch);
    if (branches.size() == 1) {
        const QJsonObject only = compactSchema(branches.first().toObject(), defs);
        for (auto it = only.begin(); it != only.end(); ++it)
            out.insert(it.key(), it.value());
    } else if (!branches.isEmpty()) {
        out.insert(QStringLiteral("anyOf"), compactValue(branches));
    }
    for (auto it = in.begin(); it != in.end(); ++it) {
        const QString key = it.key();
        if (key == QLatin1String("$ref") || key == QLatin1String("anyOf") || key == QLatin1String("$defs")
            || key == QLatin1String("title"))
            continue;
        if ((key == QLatin1String("minimum") || key == QLatin1String("maximum")) && isTypeLimit(it.value()))
            continue;
        if (key == QLatin1String("properties")) {
            QJsonObject props;
            const QJsonObject inProps = it.value().toObject();
            for (auto p = inProps.begin(); p != inProps.end(); ++p)
                props.insert(p.key(), compactSchema(p.value().toObject(), defs));
            out.insert(key, props);
        } else if (key == QLatin1String("items") || key == QLatin1String("prefixItems")
                   || key == QLatin1String("additionalProperties") || key == QLatin1String("oneOf")
                   || key == QLatin1String("allOf")) {
            out.insert(key, compactValue(it.value()));
        } else if (key == QLatin1String("type") && it.value().isArray()) {
            QJsonArray types;
            for (const auto &type : it.value().toArray())
                if (type.toString() != QLatin1String("null"))
                    types.append(type);
            out.insert(key, types.size() == 1 ? types.first() : QJsonValue(types));
        } else {
            out.insert(key, it.value());
        }
    }
    return out;
}

} // namespace

namespace detail {

QJsonObject schemaObject(const std::string &json)
{
    const QJsonObject raw = QJsonDocument::fromJson(QByteArray::fromStdString(json)).object();
    return compactSchema(raw, raw.value(QStringLiteral("$defs")).toObject());
}

} // namespace detail

namespace {

// Where in the args a parse error is. path names the value at the error offset as a.b[2].c;
// depth counts its steps. The args are compact JSON from QJsonDocument, so this only has to
// follow strings and brackets.
struct ErrorPlace
{
    QString path;
    QString parent;
    QString key;
    int depth = 0;
};

ErrorPlace placeOf(std::string_view json, qsizetype at)
{
    struct Frame
    {
        bool array = false;
        QString key;
        int index = 0;
    };
    QList<Frame> stack;
    bool expectKey = false;
    const qsizetype end = qMin(at, qsizetype(json.size()));
    for (qsizetype i = 0; i < end; ++i) {
        const char c = json[size_t(i)];
        if (c == '"') {
            qsizetype j = i + 1;
            while (j < qsizetype(json.size()) && json[size_t(j)] != '"')
                j += json[size_t(j)] == '\\' ? 2 : 1;
            if (expectKey && !stack.isEmpty()) {
                stack.last().key = QString::fromUtf8(json.data() + i + 1, j - i - 1);
                expectKey = false;
            }
            i = j;
            continue;
        }
        if (c == '{') {
            stack.append(Frame{});
            expectKey = true;
        } else if (c == '[') {
            stack.append(Frame{true, {}, 0});
        } else if ((c == '}' || c == ']') && !stack.isEmpty()) {
            stack.removeLast();
        } else if (c == ',' && !stack.isEmpty()) {
            if (stack.last().array)
                ++stack.last().index;
            else
                expectKey = true;
        }
    }
    ErrorPlace place;
    for (const Frame &frame : stack) {
        place.parent = place.path;
        if (frame.array)
            place.path += QStringLiteral("[%1]").arg(frame.index);
        else
            place.path += (place.path.isEmpty() ? QString() : QStringLiteral(".")) + frame.key;
        place.key = frame.key;
        ++place.depth;
    }
    return place;
}

// What a top-level property takes, from its schema: "number", "integer", "one of a, b". null, an
// optional key's other choice, is left out.
QString expectedOf(const QJsonObject &prop, const QJsonObject &defs)
{
    if (prop.contains(QStringLiteral("enum"))) {
        QStringList names;
        for (const auto &v : prop.value(QStringLiteral("enum")).toArray())
            names.append(v.toString());
        return QStringLiteral("one of ") + names.join(QStringLiteral(", "));
    }
    const QString ref = prop.value(QStringLiteral("$ref")).toString();
    if (ref.startsWith(QLatin1String("#/$defs/")))
        return expectedOf(defs.value(ref.mid(8)).toObject(), defs);
    QStringList kinds;
    for (const auto &v : prop.value(QStringLiteral("anyOf")).toArray()) {
        const QString kind = expectedOf(v.toObject(), defs);
        if (kind != QLatin1String("null"))
            kinds.append(kind);
    }
    const QJsonValue type = prop.value(QStringLiteral("type"));
    if (type.isString())
        kinds.append(type.toString());
    for (const auto &v : type.toArray())
        if (v.toString() != QLatin1String("null"))
            kinds.append(v.toString());
    return kinds.join(QStringLiteral(" or "));
}

QString errorDetail(const RegisteredOp &op, std::string_view json, const ArgsParseError &error)
{
    const ErrorPlace place = placeOf(json, error.at);
    const QJsonObject props = op.schema.value(QStringLiteral("properties")).toObject();
    const QString code = QString::fromUtf8(error.code.data(), qsizetype(error.code.size()));
    const QString custom = QString::fromUtf8(error.custom.data(), qsizetype(error.custom.size()));
    if (error.code == "unknown_key") {
        if (place.depth > 1)
            return QStringLiteral("unknown key \"%1\"").arg(place.path);
        return QStringLiteral("unknown key \"%1\"; %2 takes %3")
            .arg(place.key, QString::fromUtf8(op.spec.name), props.keys().join(QStringLiteral(", ")));
    }
    if (error.code == "missing_key") {
        if (place.depth > 1)
            return QStringLiteral("missing required key \"%1\" in %2").arg(custom, place.parent);
        return QStringLiteral("missing required key \"%1\"").arg(custom);
    }
    QString detail = place.path.isEmpty() ? QStringLiteral("bad args (%1)").arg(code)
                                          : QStringLiteral("bad value for \"%1\" (%2)").arg(place.path, code);
    if (!custom.isEmpty())
        detail += QStringLiteral(": ") + custom;
    if (place.depth == 1 && props.contains(place.key)) {
        const QString expected = expectedOf(props.value(place.key).toObject(),
                                            op.schema.value(QStringLiteral("$defs")).toObject());
        if (!expected.isEmpty())
            detail += QStringLiteral("; expected ") + expected;
    }
    return detail;
}

} // namespace

const QList<RegisteredOp> &registeredOps()
{
    static const QList<RegisteredOp> k = [] {
        QList<RegisteredOp> ops;
        addMediaOps(ops);
        addTimelineOps(ops);
        addCanvasOps(ops);
        addPlaybackOps(ops);
        addTextOps(ops);
        addEffectsOps(ops);
        addProjectOps(ops);
        addKeyframesOps(ops);
        addSpeedOps(ops);
        addUiOps(ops);
        addShapesOps(ops);
        addMotionOps(ops);
        addModel3dOps(ops);
        addSubtitlesOps(ops);
        addSegmentationOps(ops);
        addAiOps(ops);
        addAudioOps(ops);
        addSceneOps(ops);
        addMulticamOps(ops);
        addMarketOps(ops);
        addTranscriptOps(ops);
        addVoiceOps(ops);
        addProceduralOps(ops);
        addGeneratorsOps(ops);
        return ops;
    }();
    return k;
}

const RegisteredOp *registeredOp(const QString &name)
{
    static const QHash<QString, qsizetype> index = [] {
        QHash<QString, qsizetype> h;
        const QList<RegisteredOp> &all = registeredOps();
        for (qsizetype i = 0; i < all.size(); ++i)
            h.insert(QString::fromUtf8(all.at(i).spec.name), i);
        return h;
    }();
    const qsizetype i = index.value(name, -1);
    return i < 0 ? nullptr : &registeredOps().at(i);
}

QJsonObject runRegisteredOp(const RegisteredOp &op, McpDispatcher *dispatcher, const QJsonObject &args)
{
    // The transports hand over parsed QJsonObjects, so the args are serialised again here. A
    // transport could pass the request's own "arguments" bytes instead and skip this step.
    const QByteArray json = QJsonDocument(args).toJson(QJsonDocument::Compact);
    ArgsParseError error;
    QJsonObject reply = op.run(dispatcher, json, &error);
    if (!error.code.empty())
        return err("bad_args", errorDetail(op, std::string_view(json.constData(), size_t(json.size())), error));
    return reply;
}

} // namespace drift::mcp
