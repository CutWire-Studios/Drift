#pragma once

#include "core/base/Expected.h"
#include "core/base/Json.h"
#include "engine/gpu/effects/GpuEffectDefinition.h"
#include "core/effects/EffectPreset.h"

#include <QByteArrayView>
#include <QList>
#include <QMap>
#include <QString>
#include <QVariant>

#include <optional>
#include <variant>
#include <vector>

// Shared JSON grammar for GPU packages. Effects (effect.json) and transitions
// (transition.json) declare parameters and pipelines identically; only the
// surrounding metadata differs.
namespace GpuPackageParse {

struct ParamUiDoc
{
    std::optional<double> step;
};

// A parameter as written in a manifest. min/max/default stay QVariant: a point carries [x, y], a
// region [x, y, w, h], a gradient or curve a list of objects, and the scalar types a number or string.
// Both spellings of each key (identifier/key, displayName/label, minValue/min, ...) are accepted.
struct ParamDoc
{
    QString identifier;
    QString key;
    QString displayName;
    QString label;
    QString type = QStringLiteral("float");
    QVariant minValue;
    QVariant min;
    QVariant maxValue;
    QVariant max;
    QVariant defaultValue;
    QVariant defaultAlias;
    std::optional<double> step;
    std::optional<ParamUiDoc> ui;
    QString shape = QStringLiteral("rect");
    std::vector<QString> options;
    bool desktopGlOnly = false;
    QString group;
    bool groupCollapsed = false;
    QString curveMode;
    QString curveChannel;
    QString widget;
    QString track;
    bool alpha = false;
    std::vector<QString> swatches;
    QString enables;
    std::vector<QString> fileFilters;
};

struct BufferDoc
{
    QString id;
    double scale = 1.0;
    QString format = QStringLiteral("rgba8");
};

struct TextureDoc
{
    QString id;
    QString file;
};

struct PassIoDoc
{
    QString type;
    QString id;
    int index = 0;
};

struct PassDoc
{
    std::optional<int> passIndex;
    QString fragmentShader;
    std::vector<PassIoDoc> inputs;
    std::optional<PassIoDoc> output;
    QString geometry = QStringLiteral("quad");
    std::vector<double> templateBounds;
};

struct PipelineDoc
{
    std::vector<BufferDoc> intermediateBuffers;
    std::vector<TextureDoc> textures;
    std::vector<PassDoc> passes;
};

// The union of the keys effect.json, transition.json, animation.json and procedural.json use.
// Each loader reads what it needs and ignores the rest.
struct PackageDoc
{
    QString id;
    QString displayName;
    QString category;
    QString description;
    QString thumbnail;
    QString backend;
    QString previewStrip;
    QString audioCurve;
    QString historyUnits = QStringLiteral("project");
    QString filterName;
    QString graphTemplate;
    int order = 0;
    int defaultDurationMs = 500;
    int previewFrames = 0;
    std::vector<QString> keywords;
    std::vector<QString> nextFeatures;
    std::optional<std::vector<QString>> directions;
    std::optional<std::variant<std::vector<QString>, QString>> requirements;
    std::vector<ParamDoc> parameters;
    QMap<QString, QVariant> fixedParams;
    PipelineDoc pipeline;
    std::optional<double> history;
    std::optional<double> historyExact;
    std::optional<double> future;
    bool previousOutput = false;
    std::optional<double> padding;
    QVariant maxVertices;
    QVariant maxInstances;
    QVariant texts; // procedural.json only
};

// Tolerant: a newer package may carry keys this Drift does not know.
[[nodiscard]] Expected<PackageDoc> parseManifest(QByteArrayView json);

// The "requires" value as a list; it is written as one name or an array of names.
[[nodiscard]] QStringList requirementList(const PackageDoc &doc);

[[nodiscard]] Expected<QString> readTextFile(const QString &path);

QString slugifyCategory(const QString &raw);

// Parse "parameters": [...]. Rejects identifiers colliding with reserved uniforms when gpuBackend.
// packageDir is used to resolve FilePath defaults via resolvePackageAsset; may be empty.
[[nodiscard]] Expected<> parseParameters(const std::vector<ParamDoc> &params, QList<drift::EffectParamSpec> *out,
                                         bool gpuBackend, const QString &packageDir = {});

// Refuse a package whose "nextFeatures" names something this Drift doesn't implement.
[[nodiscard]] Expected<> checkNextFeatures(const PackageDoc &doc);

void parseFixedParams(const QMap<QString, QVariant> &fixed, QMap<QString, QVariant> *out);

// Parse "pipeline": { intermediateBuffers, textures, passes }. Sets out->valid on success.
// maxSourceIndex bounds "source_texture" indices: 0 for effects, 1 for transitions.
[[nodiscard]] Expected<> loadGpuPipeline(const PipelineDoc &pipeline, const QString &packageDir,
                                         int maxSourceIndex, drift::GpuEffectDefinition *out);

// Copy the sampler and region params out of a parsed parameter list onto a pipeline, for the runtime.
void collectRuntimeParams(const QList<drift::EffectParamSpec> &params, drift::GpuEffectDefinition *out);

// Resolve an optional relative/absolute asset path inside a package; empty when missing.
QString resolvePackageAsset(const QString &packageDir, const QString &relOrAbs);

} // namespace GpuPackageParse

template <>
struct glz::meta<GpuPackageParse::ParamDoc>
{
    using T = GpuPackageParse::ParamDoc;
    static constexpr auto modify = glz::object("default", &T::defaultAlias);
};

template <>
struct glz::meta<GpuPackageParse::PackageDoc>
{
    using T = GpuPackageParse::PackageDoc;
    static constexpr auto modify = glz::object("requires", &T::requirements);
};
