#include "engine/packages/GpuPackageParse.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace GpuPackageParse {

// Reflected, so these need linkage: Clang rejects an aggregate in an anonymous namespace.
// Member order is the key order the defaults are stored in.
struct GradientStopOut
{
    QString color;
    double position = 0.0;
};

struct CurveKeyOut
{
    QString ease;
    double x = 0.0;
    double y = 0.0;
};

namespace {

[[nodiscard]] Expected<> parsePassInput(const PassIoDoc &doc, int maxSourceIndex,
                                        drift::GpuEffectPassInput *out)
{
    if (doc.type == QLatin1String("source_texture")) {
        out->type = drift::GpuEffectPassInput::Type::SourceTexture;
        out->sourceIndex = doc.index;
        if (out->sourceIndex < 0 || out->sourceIndex > maxSourceIndex) {
            return std::unexpected(QStringLiteral("source_texture index %1 out of range (0..%2)")
                               .arg(out->sourceIndex)
                               .arg(maxSourceIndex));
        }
        return {};
    }
    if (doc.type == QLatin1String("buffer")) {
        out->type = drift::GpuEffectPassInput::Type::Buffer;
        out->bufferId = doc.id;
        if (out->bufferId.isEmpty()) {
            return std::unexpected(QStringLiteral("buffer input missing id"));
        }
        return {};
    }
    if (doc.type == QLatin1String("texture")) {
        out->type = drift::GpuEffectPassInput::Type::Texture;
        out->textureId = doc.id;
        if (out->textureId.isEmpty()) {
            return std::unexpected(QStringLiteral("texture input missing id"));
        }
        return {};
    }
    return std::unexpected(QStringLiteral("unknown pass input type '%1'").arg(doc.type));
}

[[nodiscard]] Expected<> parsePassOutput(const PassIoDoc &doc, drift::GpuEffectPassOutput *out)
{
    if (doc.type == QLatin1String("canvas")) {
        out->type = drift::GpuEffectPassOutput::Type::Canvas;
        return {};
    }
    if (doc.type == QLatin1String("buffer")) {
        out->type = drift::GpuEffectPassOutput::Type::Buffer;
        out->bufferId = doc.id;
        if (out->bufferId.isEmpty()) {
            return std::unexpected(QStringLiteral("buffer output missing id"));
        }
        return {};
    }
    return std::unexpected(QStringLiteral("unknown pass output type '%1'").arg(doc.type));
}

// The value when it is a JSON number (not a bool or a string), else the fallback.
double numberOr(const QVariant &v, double fallback)
{
    switch (v.typeId()) {
    case QMetaType::Double:
    case QMetaType::LongLong:
        return v.toDouble();
    default:
        return fallback;
    }
}

QString stringOf(const QVariant &v)
{
    return v.typeId() == QMetaType::QString ? v.toString() : QString();
}

QVariantList listOf(const QVariant &v)
{
    return v.typeId() == QMetaType::QVariantList ? v.toList() : QVariantList();
}

QVariantMap mapOf(const QVariant &v)
{
    return v.typeId() == QMetaType::QVariantMap ? v.toMap() : QVariantMap();
}

// "#rrggbb" or CSS "#rrggbbaa" to the "#rrggbbaa" a gradient stop is stored as.
bool normalizeRgbaHex(const QString &hex, QString *out)
{
    if (!hex.startsWith(QLatin1Char('#')) || (hex.size() != 7 && hex.size() != 9))
        return false;
    const QColor color(hex.left(7));
    if (!color.isValid())
        return false;
    int alpha = 255;
    if (hex.size() == 9) {
        bool ok = false;
        alpha = hex.right(2).toInt(&ok, 16);
        if (!ok)
            return false;
    }
    *out = color.name(QColor::HexRgb) + QStringLiteral("%1").arg(alpha, 2, 16, QLatin1Char('0'));
    return true;
}

} // namespace

Expected<PackageDoc> parseManifest(QByteArrayView json)
{
    auto doc = drift::json::readTolerant<PackageDoc>(json);
    if (!doc)
        return std::unexpected(QStringLiteral("invalid JSON: %1").arg(doc.error()));
    return doc;
}

QStringList requirementList(const PackageDoc &doc)
{
    QStringList out;
    if (!doc.requirements)
        return out;
    if (const auto *names = std::get_if<std::vector<QString>>(&*doc.requirements)) {
        for (const QString &name : *names)
            out.append(name);
    } else if (const QString &name = std::get<QString>(*doc.requirements); !name.isEmpty()) {
        out.append(name);
    }
    return out;
}

[[nodiscard]] Expected<QString> readTextFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return std::unexpected(QStringLiteral("cannot open %1").arg(path));
    }
    return QString::fromUtf8(file.readAll());
}

QString slugifyCategory(const QString &raw)
{
    QString slug = raw.trimmed().toLower();
    slug.replace(QLatin1Char('&'), QLatin1Char(' '));
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("_"));
    while (slug.startsWith(QLatin1Char('_')))
        slug.remove(0, 1);
    while (slug.endsWith(QLatin1Char('_')))
        slug.chop(1);
    return slug.isEmpty() ? QStringLiteral("misc") : slug;
}

Expected<> parseParameters(const std::vector<ParamDoc> &params, QList<drift::EffectParamSpec> *out, bool gpuBackend,
                           const QString &packageDir)
{
    for (const ParamDoc &p : params) {
        drift::EffectParamSpec spec;
        spec.key = p.identifier.isEmpty() ? p.key : p.identifier;
        spec.label = p.displayName.isEmpty() ? p.label : p.displayName;
        if (spec.label.isEmpty())
            spec.label = spec.key;
        const QString &type = p.type;
        const QVariant &defV = p.defaultValue.isValid() ? p.defaultValue : p.defaultAlias;
        const QString defText = stringOf(p.defaultValue).isEmpty() ? stringOf(p.defaultAlias) : stringOf(p.defaultValue);
        if (type == QLatin1String("bool") || type == QLatin1String("boolean"))
            spec.type = drift::EffectParamType::Bool;
        else if (type == QLatin1String("color") || type == QLatin1String("colour"))
            spec.type = drift::EffectParamType::Color;
        else if (type == QLatin1String("file"))
            spec.type = drift::EffectParamType::FilePath;
        else if (type == QLatin1String("clip"))
            spec.type = drift::EffectParamType::Clip;
        else if (type == QLatin1String("point") || type == QLatin1String("vec2"))
            spec.type = drift::EffectParamType::Vec2;
        else if (type == QLatin1String("choice") || type == QLatin1String("enum"))
            spec.type = drift::EffectParamType::Enum;
        else if (type == QLatin1String("int") || type == QLatin1String("integer"))
            spec.type = drift::EffectParamType::Int;
        else if (type == QLatin1String("float") || type == QLatin1String("number"))
            spec.type = drift::EffectParamType::Float;
        else if (type == QLatin1String("seed"))
            spec.type = drift::EffectParamType::Seed;
        else if (type == QLatin1String("region"))
            spec.type = drift::EffectParamType::Region;
        else if (type == QLatin1String("image"))
            spec.type = drift::EffectParamType::Image;
        else if (type == QLatin1String("gradient"))
            spec.type = drift::EffectParamType::Gradient;
        else if (type == QLatin1String("curve"))
            spec.type = drift::EffectParamType::Curve;
        else if (type == QLatin1String("lut"))
            spec.type = drift::EffectParamType::Lut;
        else if (type == QLatin1String("track"))
            spec.type = drift::EffectParamType::Track;
        else if (type == QLatin1String("trackMask"))
            spec.type = drift::EffectParamType::TrackMask;
        else if (type == QLatin1String("audio"))
            spec.type = drift::EffectParamType::Audio;
        else {
            // An unknown type must not quietly become a float: that is how a colour param ends up
            // binding 0.0 to a vec3 uniform and rendering the frame black. But refusing the package
            // outright would take an already-installed effect away from someone who has it working
            // — effects.trending shipped duotone with type "string" and hex defaults. So infer the
            // colour when the default says plainly that it is one, and only refuse what cannot be
            // read at all.
            const QString &declared = defText;
            if (declared.startsWith(QLatin1Char('#')) && QColor(declared).isValid()) {
                qWarning("GpuPackageParse: parameter '%s' has unknown type '%s'; reading it as a "
                         "colour from its default. Declare it as \"color\".",
                         qUtf8Printable(spec.key), qUtf8Printable(type));
                spec.type = drift::EffectParamType::Color;
            } else {
                return std::unexpected(
                    QStringLiteral("parameter '%1' has unknown type '%2'").arg(spec.key, type));
            }
        }
        // A point carries its range as [min, min] / [max, max]; the axes share one range here.
        const auto scalarOrFirst = [](const QVariant &v, double fallback) {
            if (v.typeId() == QMetaType::QVariantList) {
                const QVariantList list = v.toList();
                return list.isEmpty() ? fallback : numberOr(list.first(), fallback);
            }
            return numberOr(v, fallback);
        };
        spec.min = scalarOrFirst(p.minValue.isValid() ? p.minValue : p.min, 0.0);
        spec.max = scalarOrFirst(p.maxValue.isValid() ? p.maxValue : p.max, 1.0);
        if (spec.type == drift::EffectParamType::Vec2) {
            const QVariantList xy = listOf(defV);
            spec.defaultX = xy.size() > 0 ? numberOr(xy.at(0), 0.0) : 0.0;
            spec.defaultY = xy.size() > 1 ? numberOr(xy.at(1), 0.0) : 0.0;
        } else if (spec.type == drift::EffectParamType::Region) {
            const QVariantList xywh = listOf(defV);
            spec.defaultX = xywh.size() > 0 ? numberOr(xywh.at(0), 0.0) : 0.0;
            spec.defaultY = xywh.size() > 1 ? numberOr(xywh.at(1), 0.0) : 0.0;
            spec.defaultW = xywh.size() > 2 ? numberOr(xywh.at(2), 1.0) : 1.0;
            spec.defaultH = xywh.size() > 3 ? numberOr(xywh.at(3), 1.0) : 1.0;
            spec.regionShape = p.shape;
            if (spec.regionShape != QLatin1String("rect") && spec.regionShape != QLatin1String("ellipse")) {
                return std::unexpected(QStringLiteral("parameter '%1' has an unknown region shape '%2'")
                                   .arg(spec.key, spec.regionShape));
            }
        } else if (spec.type == drift::EffectParamType::Lut) {
            spec.defaultString = stringOf(defV);
        } else if (spec.type == drift::EffectParamType::Bool && defV.typeId() == QMetaType::Bool) {
            spec.defaultValue = defV.toBool() ? 1.0 : 0.0;
        } else {
            spec.defaultValue = numberOr(defV, 0.0);
        }
        spec.step = p.step.value_or(p.ui ? p.ui->step.value_or(0.0) : 0.0);
        if (spec.type == drift::EffectParamType::Int)
            spec.step = 1.0;
        if (spec.type == drift::EffectParamType::Enum) {
            for (const QString &o : p.options)
                spec.options.append(o);
            if (spec.options.size() < 2) {
                return std::unexpected(QStringLiteral("parameter '%1' needs at least two options").arg(spec.key));
            }
            spec.min = 0.0;
            spec.max = static_cast<double>(spec.options.size() - 1);
        }
        spec.desktopGlOnly = p.desktopGlOnly;
        spec.group = p.group;
        spec.groupCollapsed = p.groupCollapsed;
        if (spec.type == drift::EffectParamType::Curve) {
            spec.curveMode = p.curveMode;
            spec.curveChannel = p.curveChannel;
        }
        spec.widget = p.widget;
        spec.track = p.track;

        if (spec.key.isEmpty()) {
            return std::unexpected(QStringLiteral("parameter missing identifier"));
        }
        if (spec.type == drift::EffectParamType::Color) {
            const QString &hex = defText;
            spec.alpha = p.alpha;
            // Package hex is CSS-style #rrggbbaa; Qt reads 8 digits as #aarrggbb, so split it.
            int alpha = 255;
            QString rgbHex = hex;
            if (spec.alpha && hex.size() == 9 && hex.startsWith(QLatin1Char('#'))) {
                bool ok = false;
                alpha = hex.right(2).toInt(&ok, 16);
                if (!ok)
                    alpha = 255;
                rgbHex = hex.left(7);
            }
            const QColor color(rgbHex);
            if (!rgbHex.startsWith(QLatin1Char('#')) || !color.isValid()) {
                return std::unexpected(QStringLiteral("parameter '%1' has an invalid colour default '%2'")
                                   .arg(spec.key, hex));
            }
            // Normalized here so the project file, the swatch and the uniform all agree on one
            // spelling. Alpha survives only when the param declares "alpha": true, as
            // #rrggbbaa, which binds as a vec4; otherwise it is dropped and the colour is a vec3.
            spec.defaultColorHex = color.name(QColor::HexRgb);
            if (spec.alpha)
                spec.defaultColorHex += QStringLiteral("%1").arg(alpha, 2, 16, QLatin1Char('0'));
            for (const QString &swatch : p.swatches) {
                const QColor c(swatch);
                if (!swatch.startsWith(QLatin1Char('#')) || !c.isValid()) {
                    return std::unexpected(QStringLiteral("parameter '%1' has an invalid swatch '%2'")
                                       .arg(spec.key, swatch));
                }
                spec.swatches.append(c.name(QColor::HexRgb));
            }
            spec.enables = p.enables;
        } else if (spec.type == drift::EffectParamType::FilePath) {
            const QString &def = defText;
            if (!def.isEmpty() && !packageDir.isEmpty())
                spec.defaultString = resolvePackageAsset(packageDir, def);
            else
                spec.defaultString = def;
            for (const QString &filter : p.fileFilters) {
                if (!filter.isEmpty())
                    spec.fileFilters.append(filter);
            }
            if (spec.fileFilters.isEmpty())
                spec.fileFilters.append(QStringLiteral("All files (*)"));
        } else if (spec.type == drift::EffectParamType::Image) {
            const QString file = stringOf(p.defaultValue);
            if (!file.isEmpty()) {
                spec.defaultString = resolvePackageAsset(packageDir, file);
                if (spec.defaultString.isEmpty()) {
                    return std::unexpected(QStringLiteral("parameter '%1' default image '%2' is missing")
                                       .arg(spec.key, file));
                }
            }
        } else if (spec.type == drift::EffectParamType::Gradient) {
            std::vector<GradientStopOut> stops;
            for (const QVariant &sv : listOf(defV)) {
                const QVariantMap stop = mapOf(sv);
                const QString color = stringOf(stop.value(QStringLiteral("color")));
                GradientStopOut stopOut;
                if (!normalizeRgbaHex(color, &stopOut.color)) {
                    return std::unexpected(QStringLiteral("parameter '%1' has an invalid gradient colour '%2'")
                                       .arg(spec.key, color));
                }
                stopOut.position = qBound(0.0, numberOr(stop.value(QStringLiteral("position")), 0.0), 1.0);
                stops.push_back(stopOut);
            }
            if (stops.empty()) {
                return std::unexpected(QStringLiteral("parameter '%1' needs at least one gradient stop").arg(spec.key));
            }
            spec.defaultString = QString::fromUtf8(drift::json::write(stops));
        } else if (spec.type == drift::EffectParamType::Curve) {
            static const QStringList kEases{QStringLiteral("linear"), QStringLiteral("smooth"),
                                            QStringLiteral("in"), QStringLiteral("out"),
                                            QStringLiteral("hold"), QStringLiteral("spline")};
            std::vector<CurveKeyOut> keys;
            for (const QVariant &kv : listOf(defV)) {
                const QVariantMap point = mapOf(kv);
                const QVariant easeValue = point.value(QStringLiteral("ease"));
                const QString ease = easeValue.typeId() == QMetaType::QString ? easeValue.toString()
                                                                              : QStringLiteral("linear");
                if (!kEases.contains(ease)) {
                    return std::unexpected(QStringLiteral("parameter '%1' has an unknown curve ease '%2'")
                                       .arg(spec.key, ease));
                }
                keys.push_back({ease, qBound(0.0, numberOr(point.value(QStringLiteral("x")), 0.0), 1.0),
                                qBound(0.0, numberOr(point.value(QStringLiteral("y")), 0.0), 1.0)});
            }
            if (keys.empty()) {
                return std::unexpected(QStringLiteral("parameter '%1' needs at least one curve key").arg(spec.key));
            }
            spec.defaultString = QString::fromUtf8(drift::json::write(keys));
        }
        // File params are never GPU uniforms — skip the reserved-name check for them so a
        // package can still call a file param something that would collide as a uniform.
        if (gpuBackend && !spec.isFilePath() && !spec.isClip()
            && drift::isReservedGpuUniform(spec.key)) {
            return std::unexpected(QStringLiteral("parameter '%1' collides with reserved uniform").arg(spec.key));
        }
        out->append(spec);
    }
    for (const drift::EffectParamSpec &spec : std::as_const(*out)) {
        if (spec.enables.isEmpty())
            continue;
        const bool found = std::any_of(out->cbegin(), out->cend(), [&](const drift::EffectParamSpec &o) {
            return o.key == spec.enables && o.isBoolean();
        });
        if (!found) {
            return std::unexpected(QStringLiteral("parameter '%1' enables '%2', which is not a bool parameter")
                               .arg(spec.key, spec.enables));
        }
    }
    // An audio param's scalars are named after it, so they must not shadow another parameter or
    // a uniform the engine already binds.
    for (const drift::EffectParamSpec &spec : std::as_const(*out)) {
        if (spec.type != drift::EffectParamType::Audio)
            continue;
        for (const char *suffix : {"_level", "_bass", "_beat"}) {
            const QString scalar = spec.key + QLatin1String(suffix);
            const bool taken = std::any_of(out->cbegin(), out->cend(), [&](const drift::EffectParamSpec &o) {
                return o.key == scalar;
            });
            if (taken || (gpuBackend && drift::isReservedGpuUniform(scalar))) {
                return std::unexpected(QStringLiteral("audio parameter '%1' collides with '%2'")
                                   .arg(spec.key, scalar));
            }
        }
    }
    return {};
}

void collectRuntimeParams(const QList<drift::EffectParamSpec> &params, drift::GpuEffectDefinition *out)
{
    out->samplerParams.clear();
    out->regionParams.clear();
    for (const drift::EffectParamSpec &spec : params) {
        if (spec.isSampler())
            out->samplerParams.append({spec.key, spec.type, spec.curveMode == QLatin1String("hue")});
        else if (spec.isRegion())
            out->regionParams.append(spec.key);
    }
}

Expected<> checkNextFeatures(const PackageDoc &doc)
{
    static const QSet<QString> kSupported{
        QStringLiteral("param:int"),        QStringLiteral("param:point"),
        QStringLiteral("param:choice"),     QStringLiteral("param:seed"),
        QStringLiteral("param:region"),     QStringLiteral("param:image"),
        QStringLiteral("param:gradient"),   QStringLiteral("param:curve"),
        QStringLiteral("param:lut"),        QStringLiteral("curve:spline"),
        QStringLiteral("param:track"),      QStringLiteral("param:trackMask"),
        QStringLiteral("param:audio"),      QStringLiteral("param:color-alpha"),
        QStringLiteral("uniform:audio"),    QStringLiteral("requires:mask"),
        QStringLiteral("requires:depth"),   QStringLiteral("requires:face"),    QStringLiteral("requires:glyphIndex"),
        QStringLiteral("history:source"),   QStringLiteral("history:previous-output"),
        QStringLiteral("history:exact"),     QStringLiteral("history:future"),    QStringLiteral("history:source-units"),
        QStringLiteral("buffer:float"),     QStringLiteral("layout:padding"),
    };
    QStringList unsupported;
    for (const QString &feature : doc.nextFeatures) {
        // Forge's graph nodes are internal to it, so every node entry is accepted.
        if (feature.startsWith(QLatin1String("node:")) || kSupported.contains(feature))
            continue;
        unsupported.append(feature);
    }
    if (unsupported.isEmpty())
        return {};
    return std::unexpected(QStringLiteral("needs a newer Drift (unsupported: %1)")
                       .arg(unsupported.join(QLatin1String(", "))));
}

void parseFixedParams(const QMap<QString, QVariant> &fixed, QMap<QString, QVariant> *out)
{
    for (auto it = fixed.begin(); it != fixed.end(); ++it) {
        // Integers are stored as doubles, as the package value was always read as one.
        out->insert(it.key(), it.value().typeId() == QMetaType::LongLong ? QVariant(it.value().toDouble())
                                                                          : it.value());
    }
}

Expected<> loadGpuPipeline(const PipelineDoc &pipeline, const QString &packageDir, int maxSourceIndex,
                           drift::GpuEffectDefinition *out)
{
    for (const BufferDoc &b : pipeline.intermediateBuffers) {
        drift::GpuEffectBufferSpec buf;
        buf.id = b.id;
        buf.scale = b.scale;
        if (buf.id.isEmpty()) {
            return std::unexpected(QStringLiteral("intermediate buffer missing id"));
        }
        if (buf.scale <= 0.0) {
            return std::unexpected(QStringLiteral("intermediate buffer scale must be > 0"));
        }
        if (b.format == QLatin1String("rgba16f"))
            buf.format = drift::GpuBufferFormat::Rgba16F;
        else if (b.format == QLatin1String("rg16f"))
            buf.format = drift::GpuBufferFormat::Rg16F;
        else if (b.format != QLatin1String("rgba8")) {
            return std::unexpected(QStringLiteral("intermediate buffer \"%1\": format must be rgba8, rgba16f or rg16f")
                               .arg(buf.id));
        }
        out->intermediateBuffers.append(buf);
    }

    QSet<QString> bufferIds;
    for (const drift::GpuEffectBufferSpec &b : out->intermediateBuffers)
        bufferIds.insert(b.id);

    for (const TextureDoc &t : pipeline.textures) {
        drift::GpuEffectTextureSpec tex;
        tex.id = t.id;
        tex.file = t.file;
        if (tex.id.isEmpty() || tex.file.isEmpty()) {
            return std::unexpected(QStringLiteral("texture needs both id and file"));
        }
        tex.path = QDir(packageDir).filePath(tex.file);
        if (!QFileInfo::exists(tex.path)) {
            return std::unexpected(QStringLiteral("missing texture file '%1'").arg(tex.file));
        }
        out->textures.append(tex);
    }

    QSet<QString> textureIds;
    for (const drift::GpuEffectTextureSpec &t : out->textures)
        textureIds.insert(t.id);

    const std::vector<PassDoc> &passes = pipeline.passes;
    if (passes.empty()) {
        return std::unexpected(QStringLiteral("pipeline has no passes"));
    }

    int index = 0;
    for (const PassDoc &p : passes) {
        drift::GpuEffectPass pass;
        pass.passIndex = p.passIndex.value_or(index);
        pass.fragmentShaderFile = p.fragmentShader;
        if (pass.fragmentShaderFile.isEmpty()) {
            return std::unexpected(QStringLiteral("pass %1 missing fragmentShader").arg(index));
        }

        const QString shaderPath = QDir(packageDir).filePath(pass.fragmentShaderFile);
        if (!QFileInfo::exists(shaderPath)) {
            return std::unexpected(QStringLiteral("missing shader file '%1'").arg(pass.fragmentShaderFile));
        }
        const auto shader = readTextFile(shaderPath);
        if (!shader)
            return std::unexpected(shader.error());
        pass.fragmentShaderSource = *shader;
        if (pass.fragmentShaderSource.isEmpty())
            return std::unexpected(QStringLiteral("empty shader '%1'").arg(pass.fragmentShaderFile));

        if (p.inputs.empty()) {
            pass.inputs.append(drift::GpuEffectPassInput{});
        } else {
            for (const PassIoDoc &iv : p.inputs) {
                drift::GpuEffectPassInput input;
                if (auto parsed = parsePassInput(iv, maxSourceIndex, &input); !parsed)
                    return parsed;
                if (input.type == drift::GpuEffectPassInput::Type::Buffer
                    && !bufferIds.contains(input.bufferId)) {
                    return std::unexpected(QStringLiteral("pass references unknown buffer '%1'").arg(input.bufferId));
                }
                if (input.type == drift::GpuEffectPassInput::Type::Texture
                    && !textureIds.contains(input.textureId)) {
                    return std::unexpected(QStringLiteral("pass references unknown texture '%1'").arg(input.textureId));
                }
                pass.inputs.append(input);
            }
        }

        if (!p.output || (p.output->type.isEmpty() && p.output->id.isEmpty())) {
            if (index == int(passes.size()) - 1) {
                pass.output.type = drift::GpuEffectPassOutput::Type::Canvas;
            } else {
                return std::unexpected(QStringLiteral("pass %1 missing output").arg(index));
            }
        } else if (auto parsed = parsePassOutput(*p.output, &pass.output); !parsed) {
            return parsed;
        }

        if (pass.output.type == drift::GpuEffectPassOutput::Type::Buffer
            && !bufferIds.contains(pass.output.bufferId)) {
            return std::unexpected(QStringLiteral("pass output references unknown buffer '%1'")
                               .arg(pass.output.bufferId));
        }

        const QString &geometry = p.geometry;
        if (geometry == QLatin1String("face111")) {
            // The mesh only covers the face, so the pass has to start from a copy of a frame
            // rather than a static texture.
            if (pass.inputs.first().type == drift::GpuEffectPassInput::Type::Texture) {
                return std::unexpected(QStringLiteral("face111 pass %1 needs a source or buffer as input 0").arg(index));
            }
            if (maxSourceIndex > 0) {
                return std::unexpected(QStringLiteral("face111 passes are only supported in effects"));
            }
            const std::vector<double> &bounds = p.templateBounds;
            if (bounds.size() != 4) {
                return std::unexpected(QStringLiteral("face111 pass %1 needs templateBounds [x, y, w, h]").arg(index));
            }
            pass.templateBounds = QRectF(bounds[0], bounds[1], bounds[2], bounds[3]);
            if (!(pass.templateBounds.width() > 0.0) || !(pass.templateBounds.height() > 0.0)) {
                return std::unexpected(QStringLiteral("face111 pass %1 templateBounds needs a positive size").arg(index));
            }
            pass.geometry = drift::GpuEffectPass::Geometry::Face111;
        } else if (geometry != QLatin1String("quad")) {
            return std::unexpected(QStringLiteral("pass %1 has unknown geometry '%2'").arg(index).arg(geometry));
        }

        out->passes.append(pass);
        ++index;
    }

    static const QRegularExpression kGlobalAudioUniform(QStringLiteral("\\bu_audio(Level|Bass|Beat)\\b"));
    out->usesGlobalAudio = std::any_of(out->passes.cbegin(), out->passes.cend(),
                                       [](const drift::GpuEffectPass &pass) {
                                           return kGlobalAudioUniform.match(pass.fragmentShaderSource).hasMatch();
                                       });

    out->valid = true;
    return {};
}

QString resolvePackageAsset(const QString &packageDir, const QString &relOrAbs)
{
    if (relOrAbs.isEmpty())
        return {};
    const QString path = QFileInfo(relOrAbs).isAbsolute() ? QDir::cleanPath(relOrAbs)
                                                          : QDir(packageDir).filePath(relOrAbs);
    return QFileInfo::exists(path) ? path : QString();
}

} // namespace GpuPackageParse
