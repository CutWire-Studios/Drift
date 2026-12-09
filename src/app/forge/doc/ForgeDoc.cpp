#include "app/forge/doc/ForgeDoc.h"

#include "app/forge/audio/Rack.h"
#include "app/forge/doc/WireJson.h"

namespace drift::forge::wire {

struct Param
{
    QString identifier;
    QString displayName;
    QString type;
    double min = 0;
    double max = 0;
    std::optional<QString> group;
    std::optional<std::vector<QString>> options;
    std::optional<bool> alpha;
    std::optional<QString> shape;
    std::optional<Map> ui;
    std::optional<ShowWhen> showWhen;
    std::optional<QVariant> defaultValue;
    Map extra;
};

struct Node
{
    QString id;
    QString type;
    double x = 0;
    double y = 0;
    Map inputs;
    Map data;
    Map extra;
};

struct Edge
{
    QString id;
    QString from;
    QString fromSocket;
    QString to;
    QString toSocket;
    Map extra;
};

struct Asset
{
    QString id;
    QString name;
    QString mime;
    QString data;
    double width = 0;
    double height = 0;
    Map extra;
};

struct PresetValues
{
    QString name;
    Map values;
    Map extra;
};

struct Meta
{
    QString id;
    QString displayName;
    QString category;
    QString description;
    QString author;
    QString version;
    std::optional<std::vector<QString>> directions;
    std::optional<double> defaultDurationMs;
    Map extra;
};

struct Preview
{
    double thumbTime = 0.5;
    std::optional<QString> customThumb;
    std::optional<QString> clip;
    std::optional<Map> input;
    Map extra;
};

// Everything but `forge` is optional here so a missing or malformed part gets the message the
// loader has always given, not a parse error.
struct HeaderMeta
{
    std::optional<QString> displayName;
};

struct Header
{
    std::optional<QString> kind;
    std::optional<HeaderMeta> meta;
};

struct File
{
    std::optional<int> forge;
    std::optional<QString> kind;
    std::optional<Meta> meta;
    std::optional<std::vector<Param>> params;
    std::optional<std::vector<Node>> nodes;
    std::optional<std::vector<Edge>> edges;
    std::optional<std::vector<Asset>> assets;
    std::optional<std::vector<PresetValues>> presets;
    std::optional<Map> audio;
    std::optional<Preview> preview;
    Map extra;
};

}

template <>
struct glz::meta<drift::forge::ShowWhen>
{
    using T = drift::forge::ShowWhen;
    static constexpr auto value = glz::object("param", &T::param, "equals", &T::equals);
};

template <>
struct glz::meta<drift::forge::wire::HeaderMeta>
{
    using T = drift::forge::wire::HeaderMeta;
    static constexpr auto value = glz::object("displayName", &T::displayName);
};

template <>
struct glz::meta<drift::forge::wire::Header>
{
    using T = drift::forge::wire::Header;
    static constexpr auto value = glz::object("kind", &T::kind, "meta", &T::meta);
};

template <>
struct glz::meta<drift::forge::wire::Param>
{
    using T = drift::forge::wire::Param;
    static constexpr auto value = glz::object("identifier", &T::identifier, "displayName", &T::displayName, "type",
                                              &T::type, "min", &T::min, "max", &T::max, "group", &T::group,
                                              "options", &T::options, "alpha", &T::alpha, "shape", &T::shape, "ui",
                                              &T::ui, "showWhen", &T::showWhen, "default", &T::defaultValue);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::Node>
{
    using T = drift::forge::wire::Node;
    static constexpr auto value = glz::object("id", &T::id, "type", &T::type, "x", &T::x, "y", &T::y, "inputs",
                                              &T::inputs, "data", &T::data);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::Edge>
{
    using T = drift::forge::wire::Edge;
    static constexpr auto value = glz::object("id", &T::id, "from", &T::from, "fromSocket", &T::fromSocket, "to",
                                              &T::to, "toSocket", &T::toSocket);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::Asset>
{
    using T = drift::forge::wire::Asset;
    static constexpr auto value = glz::object("id", &T::id, "name", &T::name, "mime", &T::mime, "data", &T::data,
                                              "width", &T::width, "height", &T::height);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::PresetValues>
{
    using T = drift::forge::wire::PresetValues;
    static constexpr auto value = glz::object("name", &T::name, "values", &T::values);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::Meta>
{
    using T = drift::forge::wire::Meta;
    static constexpr auto value = glz::object("id", &T::id, "displayName", &T::displayName, "category", &T::category,
                                              "description", &T::description, "author", &T::author, "version",
                                              &T::version, "directions", &T::directions, "defaultDurationMs",
                                              &T::defaultDurationMs);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::Preview>
{
    using T = drift::forge::wire::Preview;
    static constexpr auto value = glz::object("thumbTime", &T::thumbTime, "customThumb", &T::customThumb, "clip",
                                              &T::clip, "input", &T::input);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::File>
{
    using T = drift::forge::wire::File;
    static constexpr auto value = glz::object("forge", &T::forge, "kind", &T::kind, "meta", &T::meta, "params",
                                              &T::params, "nodes", &T::nodes, "edges", &T::edges, "assets",
                                              &T::assets, "presets", &T::presets, "audio", &T::audio, "preview",
                                              &T::preview);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

namespace drift::forge {

namespace {

constexpr struct { ParamType type; const char *name; } kParamTypes[] = {
    {ParamType::Float, "float"}, {ParamType::Bool, "bool"}, {ParamType::Color, "color"},
    {ParamType::Int, "int"}, {ParamType::Point, "point"}, {ParamType::Choice, "choice"},
    {ParamType::Seed, "seed"}, {ParamType::Region, "region"}, {ParamType::Image, "image"},
    {ParamType::Track, "track"}, {ParamType::TrackMask, "trackMask"}, {ParamType::Audio, "audio"},
    {ParamType::Gradient, "gradient"}, {ParamType::Curve, "curve"},
};

QStringList toStringList(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &s : v.toArray())
        out << s.toString();
    return out;
}

std::vector<QString> toVector(const QStringList &l)
{
    return {l.begin(), l.end()};
}

QStringList fromVector(const std::vector<QString> &v)
{
    return {v.begin(), v.end()};
}

ParamDef paramOf(const wire::Param &w, bool upgradeClip)
{
    ParamDef p;
    p.identifier = w.identifier;
    p.displayName = w.displayName;
    QString type = w.type;
    if (upgradeClip && type == QLatin1String("clip"))
        type = QStringLiteral("track");
    paramTypeFromName(type, &p.type);
    p.min = w.min;
    p.max = w.max;
    p.group = w.group;
    if (w.options)
        p.options = fromVector(*w.options);
    p.alpha = w.alpha;
    p.shape = w.shape;
    if (w.ui)
        p.ui = wire::toObject(*w.ui);
    p.showWhen = w.showWhen;
    if (w.defaultValue)
        p.defaultValue = QJsonValue::fromVariant(*w.defaultValue);
    p.extra = wire::toObject(w.extra);
    return p;
}

wire::Param wireOf(const ParamDef &p)
{
    wire::Param w;
    w.identifier = p.identifier;
    w.displayName = p.displayName;
    w.type = paramTypeName(p.type);
    w.min = p.min;
    w.max = p.max;
    w.group = p.group;
    if (p.options)
        w.options = toVector(*p.options);
    w.alpha = p.alpha;
    w.shape = p.shape;
    if (!p.ui.isEmpty())
        w.ui = wire::fromObject(p.ui);
    w.showWhen = p.showWhen;
    if (!p.defaultValue.isUndefined())
        w.defaultValue = p.defaultValue.toVariant();
    w.extra = wire::fromObject(p.extra);
    return w;
}

}

Expected<ParamDef> paramFromJson(const QJsonObject &o)
{
    const auto w = json::readTolerant<wire::Param>(wire::compactBytes(o));
    if (!w)
        return std::unexpected(w.error());
    return paramOf(*w, false);
}

bool isParamRef(const QJsonValue &v)
{
    return v.isObject() && v.toObject().contains("param");
}

QStringList paramRefNames(const QJsonValue &v)
{
    if (!isParamRef(v))
        return {};
    const QJsonValue p = v.toObject().value("param");
    if (p.isArray())
        return toStringList(p);
    return {p.toString()};
}

QJsonObject makeParamRef(const QString &name)
{
    return QJsonObject{{"param", name}};
}

QString paramTypeName(ParamType t)
{
    for (const auto &e : kParamTypes)
        if (e.type == t)
            return QLatin1String(e.name);
    return {};
}

bool paramTypeFromName(const QString &name, ParamType *out)
{
    for (const auto &e : kParamTypes) {
        if (name == QLatin1String(e.name)) {
            if (out)
                *out = e.type;
            return true;
        }
    }
    return false;
}

const ForgeNode *ForgeDoc::node(const QString &id) const
{
    for (const ForgeNode &n : nodes)
        if (n.id == id)
            return &n;
    return nullptr;
}

ForgeNode *ForgeDoc::node(const QString &id)
{
    return const_cast<ForgeNode *>(std::as_const(*this).node(id));
}

const ParamDef *ForgeDoc::param(const QString &identifier) const
{
    for (const ParamDef &p : params)
        if (p.identifier == identifier)
            return &p;
    return nullptr;
}

ParamDef *ForgeDoc::param(const QString &identifier)
{
    return const_cast<ParamDef *>(std::as_const(*this).param(identifier));
}

Expected<ForgeDoc> ForgeDoc::fromJsonText(const QByteArray &text)
{
    const auto fail = [](const QString &msg) { return std::unexpected(msg); };
    const auto read = json::readTolerant<wire::File>(text);
    if (!read) {
        const QJsonDocument jd = QJsonDocument::fromJson(text);
        if (!jd.isObject())
            return fail(QStringLiteral("The file isn't valid JSON."));
        if (jd.object().value("forge").toInt() > kForgeSchema)
            return fail(QStringLiteral("This was made with a newer Drift Forge."));
        return fail(QStringLiteral("The document is malformed: %1").arg(read.error()));
    }
    const wire::File &f = *read;
    if (!f.forge)
        return fail(QStringLiteral("This isn't a Drift Forge document."));
    const int schema = *f.forge;
    if (schema > kForgeSchema)
        return fail(QStringLiteral("This was made with a newer Drift Forge."));
    ForgeDoc d;
    if (!f.kind || !kindFromName(*f.kind, &d.kind))
        return fail(QStringLiteral("Unknown document kind."));
    if (!f.nodes || !f.edges || !f.params || !f.meta)
        return fail(QStringLiteral("The document is incomplete."));

    const wire::Meta &m = *f.meta;
    d.meta.id = m.id;
    d.meta.displayName = m.displayName;
    d.meta.category = m.category;
    d.meta.description = m.description;
    d.meta.author = m.author;
    d.meta.version = m.version;
    if (m.directions)
        d.meta.directions = fromVector(*m.directions);
    d.meta.defaultDurationMs = m.defaultDurationMs;
    d.meta.extra = wire::toObject(m.extra);

    for (const wire::Param &p : *f.params)
        d.params.append(paramOf(p, schema < 3));
    for (const wire::Node &n : *f.nodes)
        d.nodes.append({n.id, n.type, n.x, n.y, wire::toObject(n.inputs), wire::toObject(n.data),
                        wire::toObject(n.extra)});
    for (const wire::Edge &e : *f.edges)
        d.edges.append({e.id, e.from, e.fromSocket, e.to, e.toSocket, wire::toObject(e.extra)});
    if (f.assets)
        for (const wire::Asset &a : *f.assets)
            d.assets.append({a.id, a.name, a.mime, a.data, a.width, a.height, wire::toObject(a.extra)});
    if (f.presets) {
        QList<Preset> presets;
        for (const wire::PresetValues &p : *f.presets)
            presets.append({p.name, wire::toObject(p.values), wire::toObject(p.extra)});
        d.presets = presets;
    }

    if (f.preview) {
        d.preview.thumbTime = f.preview->thumbTime;
        d.preview.customThumb = f.preview->customThumb;
        d.preview.clip = f.preview->clip;
        if (f.preview->input)
            d.preview.input = wire::toObject(*f.preview->input);
        d.preview.extra = wire::toObject(f.preview->extra);
    }

    if (f.audio)
        d.audio = wire::toObject(*f.audio);
    if (d.kind == Kind::Audio) {
        if (d.audio && !d.audio->contains("rack") && d.audio->contains("processor"))
            return fail(QStringLiteral("Schema-1 audio documents aren't supported; open and re-save it in Drift Forge on the web."));
        if (d.audio && d.audio->contains("rack"))
            if (const auto rack = Rack::fromJson(d.audio->value("rack").toObject()); !rack)
                return fail(QStringLiteral("The rack is malformed: %1").arg(rack.error()));
        if (!d.audio)
            d.audio = QJsonObject{{"rack", QJsonObject{{"chain", QJsonArray()}, {"modulators", QJsonArray()}, {"routes", QJsonArray()}}}};
    }

    d.extra = wire::toObject(f.extra);
    return d;
}

ForgeHeader readForgeHeader(const QByteArray &text)
{
    const auto read = json::readTolerant<wire::Header>(text);
    if (!read)
        return {};
    return {read->kind.value_or(QString()), read->meta ? read->meta->displayName.value_or(QString()) : QString()};
}

Expected<ForgeDoc> ForgeDoc::fromJson(const QJsonObject &o)
{
    return fromJsonText(wire::compactBytes(o));
}

QJsonObject paramToJson(const ParamDef &p)
{
    return wire::parseObject(json::write(wireOf(p)));
}

QByteArray ForgeDoc::toJsonText(bool pretty) const
{
    wire::File f;
    f.forge = kForgeSchema;
    f.kind = kindInfo(kind).name;

    wire::Meta m;
    m.id = meta.id;
    m.displayName = meta.displayName;
    m.category = meta.category;
    m.description = meta.description;
    m.author = meta.author;
    m.version = meta.version;
    if (meta.directions)
        m.directions = toVector(*meta.directions);
    m.defaultDurationMs = meta.defaultDurationMs;
    m.extra = wire::fromObject(meta.extra);
    f.meta = std::move(m);

    std::vector<wire::Param> ps;
    for (const ParamDef &p : params)
        ps.push_back(wireOf(p));
    f.params = std::move(ps);

    std::vector<wire::Node> ns;
    for (const ForgeNode &n : nodes)
        ns.push_back({n.id, n.type, n.x, n.y, wire::fromObject(n.inputs), wire::fromObject(n.data),
                      wire::fromObject(n.extra)});
    f.nodes = std::move(ns);

    std::vector<wire::Edge> es;
    for (const ForgeEdge &e : edges)
        es.push_back({e.id, e.from, e.fromSocket, e.to, e.toSocket, wire::fromObject(e.extra)});
    f.edges = std::move(es);

    std::vector<wire::Asset> as;
    for (const ForgeAsset &a : assets)
        as.push_back({a.id, a.name, a.mime, a.data, a.width, a.height, wire::fromObject(a.extra)});
    f.assets = std::move(as);

    if (presets) {
        std::vector<wire::PresetValues> pr;
        for (const Preset &p : *presets)
            pr.push_back({p.name, wire::fromObject(p.values), wire::fromObject(p.extra)});
        f.presets = std::move(pr);
    }
    if (audio)
        f.audio = wire::fromObject(*audio);

    wire::Preview pv;
    pv.thumbTime = preview.thumbTime;
    pv.customThumb = preview.customThumb;
    pv.clip = preview.clip;
    if (preview.input)
        pv.input = wire::fromObject(*preview.input);
    pv.extra = wire::fromObject(preview.extra);
    f.preview = std::move(pv);

    f.extra = wire::fromObject(extra);
    return json::write(f, pretty);
}

QJsonObject ForgeDoc::toJson() const
{
    return wire::parseObject(toJsonText());
}

}
