#include "app/mcp/args/McpOpRegistry.h"
#include "app/mcp/protocol/McpJson.h"
#include "app/mcp/tools/McpCatalog.h"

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

// Glaze's bool reader consumes four bytes before it rejects a token, so a type error's offset
// can land inside the next key. An empty struct's unknown_key stops on the bad key's opening
// quote, which a scan that ends before `at` never reads. The key that owns the error is the
// value in progress, unless `at` is that key's opening quote (unknown_key) or just past its
// closing quote (a populated struct's unknown_key).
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
    const qsizetype n = qsizetype(json.size());
    const qsizetype mark = qBound(qsizetype(0), at, n);
    for (qsizetype i = 0; i < n; ++i) {
        if (i > mark)
            break;
        const char c = json[size_t(i)];
        if (c == '"') {
            qsizetype j = i + 1;
            while (j < n && json[size_t(j)] != '"')
                j += json[size_t(j)] == '\\' ? 2 : 1;
            if (expectKey && !stack.isEmpty()) {
                // unknown_key stops on the key's opening quote or its first character. A bool
                // type error can land further inside the next key; that still belongs to the
                // value being parsed.
                if (mark > i + 1 && mark <= j)
                    break;
                stack.last().key = QString::fromUtf8(json.data() + i + 1, j - i - 1);
                expectKey = false;
            }
            i = j;
            continue;
        }
        if (i >= mark)
            break;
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

QString boundText(double v)
{
    if (std::isfinite(v) && v == std::trunc(v) && std::fabs(v) < 1e15)
        return QString::number(static_cast<qlonglong>(v));
    return QString::number(v, 'g', 12);
}

bool schemaAccepts(const QJsonObject &schema, const QJsonValue &value)
{
    if (schema.contains(QStringLiteral("anyOf"))) {
        for (const auto &branch : schema.value(QStringLiteral("anyOf")).toArray())
            if (schemaAccepts(branch.toObject(), value))
                return true;
        return false;
    }
    const auto acceptsType = [&](const QString &type) {
        if (type == QLatin1String("number") || type == QLatin1String("integer"))
            return value.isDouble();
        if (type == QLatin1String("string"))
            return value.isString();
        if (type == QLatin1String("boolean"))
            return value.isBool();
        if (type == QLatin1String("object"))
            return value.isObject();
        if (type == QLatin1String("array"))
            return value.isArray();
        if (type == QLatin1String("null"))
            return value.isNull();
        return false;
    };
    const QJsonValue type = schema.value(QStringLiteral("type"));
    if (type.isString())
        return acceptsType(type.toString());
    if (type.isArray()) {
        for (const auto &one : type.toArray())
            if (acceptsType(one.toString()))
                return true;
        return false;
    }
    if (schema.contains(QStringLiteral("enum")))
        return value.isString();
    if (schema.contains(QStringLiteral("properties")))
        return value.isObject();
    if (schema.contains(QStringLiteral("items")) || schema.contains(QStringLiteral("prefixItems")))
        return value.isArray();
    return true;
}

// minimum/maximum left in the compacted schema are the op's own bounds (type limits are
// stripped in compactSchema). Handlers don't repeat them, and a dry run never calls the handler.
QString rangeViolation(const QJsonObject &schema, const QJsonValue &value, const QString &path)
{
    const QString unionKey = schema.contains(QStringLiteral("oneOf")) ? QStringLiteral("oneOf")
                             : schema.contains(QStringLiteral("anyOf")) ? QStringLiteral("anyOf")
                                                                        : QString();
    if (!unionKey.isEmpty()) {
        for (const auto &branch : schema.value(unionKey).toArray()) {
            const QJsonObject one = branch.toObject();
            if (schemaAccepts(one, value))
                return rangeViolation(one, value, path);
        }
        return {};
    }
    if (value.isDouble()) {
        const double v = value.toDouble();
        const bool hasMin = schema.contains(QStringLiteral("minimum"));
        const bool hasMax = schema.contains(QStringLiteral("maximum"));
        const bool hasExMin = schema.contains(QStringLiteral("exclusiveMinimum"));
        const bool hasExMax = schema.contains(QStringLiteral("exclusiveMaximum"));
        const double min = schema.value(QStringLiteral("minimum")).toDouble();
        const double max = schema.value(QStringLiteral("maximum")).toDouble();
        const bool below = (hasMin && v < min)
                           || (hasExMin && v <= schema.value(QStringLiteral("exclusiveMinimum")).toDouble());
        const bool above = (hasMax && v > max)
                           || (hasExMax && v >= schema.value(QStringLiteral("exclusiveMaximum")).toDouble());
        if (!below && !above)
            return {};
        if (hasMin && hasMax && !hasExMin && !hasExMax)
            return QStringLiteral("%1 must be %2..%3").arg(path, boundText(min), boundText(max));
        if (below && hasMin)
            return QStringLiteral("%1 must be %2 or more").arg(path, boundText(min));
        if (above && hasMax)
            return QStringLiteral("%1 must be %2 or less").arg(path, boundText(max));
        if (below)
            return QStringLiteral("%1 must be greater than %2")
                .arg(path, boundText(schema.value(QStringLiteral("exclusiveMinimum")).toDouble()));
        return QStringLiteral("%1 must be less than %2")
            .arg(path, boundText(schema.value(QStringLiteral("exclusiveMaximum")).toDouble()));
    }
    if (value.isObject()) {
        const QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
        const QJsonValue extras = schema.value(QStringLiteral("additionalProperties"));
        const QJsonObject extraSchema = extras.isObject() ? extras.toObject() : QJsonObject();
        const QJsonObject obj = value.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            const QJsonObject childSchema = props.contains(it.key()) ? props.value(it.key()).toObject() : extraSchema;
            if (childSchema.isEmpty())
                continue;
            const QString child = path.isEmpty() ? it.key() : path + QLatin1Char('.') + it.key();
            if (const QString bad = rangeViolation(childSchema, it.value(), child); !bad.isEmpty())
                return bad;
        }
        return {};
    }
    if (value.isArray()) {
        const QJsonArray items = value.toArray();
        const QJsonValue itemsValue = schema.value(QStringLiteral("items"));
        const QJsonArray prefix = schema.value(QStringLiteral("prefixItems")).toArray();
        // std::array is a tuple: prefixItems of a fixed length and items:false. A short array
        // still parses (the rest stays 0), so the length is checked here.
        const bool tuple = itemsValue.isBool() && !itemsValue.toBool() && !prefix.isEmpty();
        const QString where = path.isEmpty() ? QStringLiteral("array") : path;
        if (tuple && items.size() != prefix.size())
            return QStringLiteral("%1 must have %2 items").arg(where).arg(prefix.size());
        if (schema.contains(QStringLiteral("minItems")) && items.size() < schema.value(QStringLiteral("minItems")).toInt())
            return QStringLiteral("%1 must have at least %2 items").arg(where).arg(schema.value(QStringLiteral("minItems")).toInt());
        if (schema.contains(QStringLiteral("maxItems")) && items.size() > schema.value(QStringLiteral("maxItems")).toInt())
            return QStringLiteral("%1 must have at most %2 items").arg(where).arg(schema.value(QStringLiteral("maxItems")).toInt());
        const QJsonObject itemSchema = itemsValue.toObject();
        for (int i = 0; i < items.size(); ++i) {
            const QJsonObject one = i < prefix.size() ? prefix.at(i).toObject() : itemSchema;
            if (one.isEmpty())
                continue;
            if (const QString bad = rangeViolation(one, items.at(i), path + QStringLiteral("[%1]").arg(i));
                !bad.isEmpty())
                return bad;
        }
    }
    return {};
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
        const QString takes = props.isEmpty() ? QStringLiteral("no arguments")
                                               : props.keys().join(QStringLiteral(", "));
        return QStringLiteral("unknown key \"%1\"; %2 takes %3")
            .arg(place.key, QString::fromUtf8(op.spec.name), takes);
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
    const qsizetype i = index.value(canonicalOp(name), -1);
    return i < 0 ? nullptr : &registeredOps().at(i);
}

const RegisteredOp *homepageOp(const QString &name)
{
    for (const RegisteredOp &op : homepageOps())
        if (name == QLatin1String(op.spec.name))
            return &op;
    return nullptr;
}

QJsonObject runRegisteredOp(const RegisteredOp &op, void *self, const QJsonObject &args)
{
    // The transports hand over parsed QJsonObjects, so the args are serialised again here. A
    // transport could pass the request's own "arguments" bytes instead and skip this step.
    const QByteArray json = QJsonDocument(args).toJson(QJsonDocument::Compact);
    const std::string_view text(json.constData(), size_t(json.size()));
    ArgsParseError error;
    // Parse before the handler so a type error wins over a range, and so a dry run (null
    // dispatcher) still rejects out-of-range numbers. The handler parse repeats this; args are
    // small and this is not the frame path.
    QJsonObject reply = op.run(nullptr, json, &error);
    if (!error.code.empty())
        return err("bad_args", errorDetail(op, text, error));
    if (const QString detail = rangeViolation(op.schema, args, {}); !detail.isEmpty())
        return err("bad_args", detail);
    if (!self)
        return reply;
    reply = op.run(self, json, &error);
    if (!error.code.empty())
        return err("bad_args", errorDetail(op, text, error));
    return reply;
}

} // namespace drift::mcp
