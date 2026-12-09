#include "app/forge/compiler/Manifest.h"

#include "app/forge/audio/AudioManifest.h"
#include "app/forge/doc/ParamTypes.h"
#include "app/forge/doc/WireJson.h"
#include "app/forge/nodes/Registry.h"

#include <QRegularExpression>
#include <QSet>

#include <variant>

namespace drift::forge::wire::manifest {

struct Buffer
{
    QString id;
    double scale = 1.0;
};

struct Pass
{
    int passIndex = 0;
    QString fragmentShader;
    QVariantList inputs;
    Map output;
};

struct Texture
{
    QString id;
    QString file;
};

struct Pipeline
{
    std::vector<Buffer> intermediateBuffers;
    std::vector<Pass> passes;
    std::optional<std::vector<Texture>> textures;
};

struct Package
{
    QString id;
    QString displayName;
    QString category;
    int order = 1000;
    std::optional<QString> description;
    std::optional<QString> backend;
    std::optional<QString> audioCurve;
    std::optional<std::vector<QString>> directions;
    std::optional<double> defaultDurationMs;
    // One name, or a list when the effect reads several inputs.
    std::optional<std::variant<QString, std::vector<QString>>> requires_;
    std::vector<Map> parameters;
    Pipeline pipeline;
    std::optional<std::vector<Map>> presets;
    std::optional<std::vector<QString>> nextFeatures;
};

}

template <>
struct glz::meta<drift::forge::wire::manifest::Buffer>
{
    using T = drift::forge::wire::manifest::Buffer;
    static constexpr auto value = glz::object("id", &T::id, "scale", &T::scale);
};

template <>
struct glz::meta<drift::forge::wire::manifest::Pass>
{
    using T = drift::forge::wire::manifest::Pass;
    static constexpr auto value = glz::object("passIndex", &T::passIndex, "fragmentShader", &T::fragmentShader,
                                              "inputs", &T::inputs, "output", &T::output);
};

template <>
struct glz::meta<drift::forge::wire::manifest::Texture>
{
    using T = drift::forge::wire::manifest::Texture;
    static constexpr auto value = glz::object("id", &T::id, "file", &T::file);
};

template <>
struct glz::meta<drift::forge::wire::manifest::Pipeline>
{
    using T = drift::forge::wire::manifest::Pipeline;
    static constexpr auto value = glz::object("intermediateBuffers", &T::intermediateBuffers, "passes", &T::passes,
                                              "textures", &T::textures);
};

template <>
struct glz::meta<drift::forge::wire::manifest::Package>
{
    using T = drift::forge::wire::manifest::Package;
    static constexpr auto value = glz::object(
        "id", &T::id, "displayName", &T::displayName, "category", &T::category, "order", &T::order, "description",
        &T::description, "backend", &T::backend, "audioCurve", &T::audioCurve, "directions", &T::directions,
        "defaultDurationMs", &T::defaultDurationMs, "requires", &T::requires_, "parameters", &T::parameters,
        "pipeline", &T::pipeline, "presets", &T::presets, "nextFeatures", &T::nextFeatures);
};

namespace drift::forge {

namespace {

std::vector<wire::Map> objectsOf(const QJsonArray &a)
{
    std::vector<wire::Map> out;
    for (const QJsonValue &v : a)
        out.push_back(wire::fromObject(v.toObject()));
    return out;
}

std::vector<QString> vectorOf(const QStringList &l)
{
    return {l.begin(), l.end()};
}

}

QJsonObject paramManifestEntry(const ForgeDoc &doc, const ParamDef &p)
{
    const ParamTypeSpec &spec = paramSpec(p);
    QJsonObject e = paramManifestFields(p);
    e["identifier"] = p.identifier;
    e["displayName"] = p.displayName;
    e["type"] = paramTypeName(p.type);
    if (spec.exportsDefault)
        e["defaultValue"] = paramDriftValue(doc, p, p.defaultValue);
    if (p.group && !p.group->isEmpty())
        e["group"] = *p.group;
    if (!p.ui.isEmpty())
        e["ui"] = p.ui;
    if (p.showWhen)
        e["showWhen"] = QJsonObject{{"param", p.showWhen->param}, {"equals", p.showWhen->equals}};
    return e;
}

QJsonArray presetsManifest(const ForgeDoc &doc)
{
    QJsonArray presets;
    if (!doc.presets)
        return presets;
    for (const Preset &pr : *doc.presets) {
        QJsonObject values;
        for (auto it = pr.values.begin(); it != pr.values.end(); ++it)
            if (const ParamDef *p = doc.param(it.key()))
                values[it.key()] = paramDriftValue(doc, *p, it.value());
        presets.append(QJsonObject{{"name", pr.name}, {"values", values}});
    }
    return presets;
}


QStringList nextFeatures(const ForgeDoc &doc, const CompileResult &compiled)
{
    QSet<QString> f;
    for (const ParamDef &p : doc.params) {
        if (paramSpec(p).next)
            f.insert(QStringLiteral("param:") + paramTypeName(p.type));
        if (p.type == ParamType::Color && p.alpha.value_or(false))
            f.insert(QStringLiteral("param:color-alpha"));
    }
    for (const ForgeNode &n : doc.nodes) {
        const NodeDef *d = nodeDef(n.type);
        if (d && d->next)
            f.insert(QStringLiteral("node:") + n.type);
    }
    static const QRegularExpression audio(QStringLiteral("\\bu_audio(Level|Bass|Beat)\\b"));
    for (const CompiledPass &pass : compiled.passes)
        if (audio.match(pass.source).hasMatch())
            f.insert(QStringLiteral("uniform:audio"));
    if (doc.kind == Kind::Animation)
        f.insert(QStringLiteral("kind:animation"));
    if (compiled.usesMask)
        f.insert(QStringLiteral("requires:mask"));
    if (compiled.usesDepth)
        f.insert(QStringLiteral("requires:depth"));
    if (compiled.usesFace)
        f.insert(QStringLiteral("requires:face"));
    QStringList out(f.begin(), f.end());
    out.sort();
    return out;
}

QString minAppVersion(const ForgeDoc &doc, const CompileResult &compiled)
{
    if (doc.kind == Kind::Audio)
        return audioMinAppVersion(doc);
    if (doc.kind == Kind::Animation)
        return QString::fromLatin1(kAnimationAppVersion);
    static const QSet<QString> next2 = {QStringLiteral("param:track"), QStringLiteral("param:trackMask"),
                                        QStringLiteral("param:audio"), QStringLiteral("requires:depth"),
                                        QStringLiteral("requires:face")};
    const QStringList features = nextFeatures(doc, compiled);
    for (const QString &f : features)
        if (next2.contains(f))
            return QString::fromLatin1(kNext2AppVersion);
    return QString::fromLatin1(features.isEmpty() ? kMinAppVersion : kNextAppVersion);
}

QJsonObject packageManifest(const ForgeDoc &doc, const CompileResult &compiled)
{
    namespace mw = wire::manifest;
    if (doc.kind == Kind::Audio)
        return audioManifest(doc);
    mw::Package pkg;
    for (const QJsonValue &id : compiled.buffers)
        pkg.pipeline.intermediateBuffers.push_back({id.toString(), 1.0});
    for (int i = 0; i < compiled.passes.size(); ++i) {
        const CompiledPass &p = compiled.passes[i];
        pkg.pipeline.passes.push_back({i, p.file, p.inputs.toVariantList(), wire::fromObject(p.output)});
    }
    if (!compiled.textures.isEmpty()) {
        std::vector<mw::Texture> textures;
        for (const QJsonValue &t : compiled.textures)
            textures.push_back({t.toObject().value("id").toString(), t.toObject().value("file").toString()});
        pkg.pipeline.textures = std::move(textures);
    }

    pkg.id = doc.meta.id;
    pkg.displayName = doc.meta.displayName;
    pkg.category = doc.meta.category;
    if (!doc.meta.description.isEmpty())
        pkg.description = doc.meta.description;
    if (doc.kind == Kind::Effect) {
        pkg.backend = QStringLiteral("gpu");
    } else if (doc.kind == Kind::Transition) {
        pkg.audioCurve = QStringLiteral("crossfade");
    } else {
        if (doc.meta.directions && !doc.meta.directions->isEmpty())
            pkg.directions = vectorOf(*doc.meta.directions);
        else
            pkg.directions = std::vector<QString>{QStringLiteral("in"), QStringLiteral("out")};
        pkg.defaultDurationMs = doc.meta.defaultDurationMs.value_or(500);
    }
    std::vector<QString> requires_;
    if (compiled.usesMask)
        requires_.push_back(QStringLiteral("mask"));
    if (compiled.usesDepth)
        requires_.push_back(QStringLiteral("depth"));
    if (compiled.usesFace)
        requires_.push_back(QStringLiteral("face"));
    if (requires_.size() == 1)
        pkg.requires_ = requires_[0];
    else if (!requires_.empty())
        pkg.requires_ = std::move(requires_);
    for (const ParamDef &p : doc.params)
        pkg.parameters.push_back(wire::fromObject(paramManifestEntry(doc, p)));
    if (doc.presets && !doc.presets->isEmpty())
        pkg.presets = objectsOf(presetsManifest(doc));
    const QStringList features = nextFeatures(doc, compiled);
    if (!features.isEmpty())
        pkg.nextFeatures = vectorOf(features);
    return wire::parseObject(drift::json::write(pkg));
}

QString packageManifestName(const ForgeDoc &doc)
{
    return kindInfo(doc.kind).manifestFile;
}

}
