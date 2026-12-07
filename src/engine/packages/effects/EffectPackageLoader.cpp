#include "engine/packages/effects/EffectPackageLoader.h"

#include "engine/addons/PackageSearchPaths.h"
#include "engine/gpu/effects/GpuEffectDefinition.h"
#include "engine/packages/GpuPackageParse.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace {

void setError(QString *errorOut, EffectPresetEntry *entry, const QString &message)
{
    entry->gpu.errorMessage = message;
    if (errorOut)
        *errorOut = message;
}

} // namespace

EffectPresetEntry EffectPackageLoader::loadPackage(const QString &packageDir, QString *errorOut)
{
    EffectPresetEntry entry;
    entry.gpu.packageDir = packageDir;
    if (errorOut)
        errorOut->clear();

    const QString jsonPath = QDir(packageDir).filePath(QStringLiteral("effect.json"));
    const auto jsonRead = GpuPackageParse::readTextFile(jsonPath);
    const QString jsonText = jsonRead.value_or(QString());
    if (jsonText.isEmpty()) {
        setError(errorOut, &entry, jsonRead ? QStringLiteral("empty effect.json") : jsonRead.error());
        return entry;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonText.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        setError(errorOut, &entry, QStringLiteral("invalid JSON: %1").arg(parseError.errorString()));
        return entry;
    }

    const QJsonObject root = doc.object();
    const QString backend = root.value(QStringLiteral("backend")).toString();
    if (backend != QLatin1String("gpu") && backend != QLatin1String("libav")
        && backend != QLatin1String("compositor") && backend != QLatin1String("model3d")
        && backend != QLatin1String("faceswap")) {
        setError(errorOut, &entry,
                 backend.isEmpty() ? QStringLiteral("effect.json missing backend")
                                   : QStringLiteral("unsupported backend '%1'").arg(backend));
        return entry;
    }

    entry.meta.id = root.value(QStringLiteral("id")).toString();
    entry.meta.displayName = root.value(QStringLiteral("displayName")).toString();
    if (entry.meta.displayName.isEmpty())
        entry.meta.displayName = entry.meta.id;
    const QString categoryRaw = root.value(QStringLiteral("category")).toString();
    entry.meta.category =
        GpuPackageParse::slugifyCategory(categoryRaw.isEmpty() ? QStringLiteral("dreamy") : categoryRaw);
    entry.catalogOrder = root.value(QStringLiteral("order")).toInt(0);
    entry.meta.description = root.value(QStringLiteral("description")).toString();
    for (const QJsonValue &keyword : root.value(QStringLiteral("keywords")).toArray())
        entry.meta.keywords.append(keyword.toString());

    // A single name, or a list when a package needs more than one kind of per-frame data.
    const QJsonValue requiresValue = root.value(QStringLiteral("requires"));
    QStringList requirements;
    if (requiresValue.isArray()) {
        for (const QJsonValue &v : requiresValue.toArray())
            requirements.append(v.toString());
    } else if (!requiresValue.toString().isEmpty()) {
        requirements.append(requiresValue.toString());
    }
    for (const QString &requirement : std::as_const(requirements)) {
        if (requirement == QLatin1String("face")) {
            entry.needsFace = true;
        } else if (requirement == QLatin1String("depth") && backend == QLatin1String("gpu")) {
            entry.needsDepth = true;
        } else if (requirement == QLatin1String("mask") && backend == QLatin1String("gpu")) {
            entry.needsMask = true;
        } else if (requirement == QLatin1String("glyphIndex") && backend == QLatin1String("gpu")) {
            entry.needsGlyphIndex = true;
        } else {
            setError(errorOut, &entry, QStringLiteral("unsupported requires '%1'").arg(requirement));
            return entry;
        }
    }

    if (entry.meta.id.isEmpty()) {
        setError(errorOut, &entry, QStringLiteral("effect.json missing id"));
        return entry;
    }

    // Optional thumbnail: explicit relative/absolute path, else thumbnail.webp, then thumbnail.png, in the package.
    QString thumbRel = root.value(QStringLiteral("thumbnail")).toString();
    if (!thumbRel.isEmpty()) {
        entry.thumbnailPath = GpuPackageParse::resolvePackageAsset(packageDir, thumbRel);
    } else {
        entry.thumbnailPath =
            GpuPackageParse::resolvePackageAsset(packageDir, QStringLiteral("thumbnail.webp"));
        if (entry.thumbnailPath.isEmpty()) {
            entry.thumbnailPath =
                GpuPackageParse::resolvePackageAsset(packageDir, QStringLiteral("thumbnail.png"));
        }
    }

    if (const auto features = GpuPackageParse::checkNextFeatures(root); !features) {
        setError(errorOut, &entry, features.error());
        return entry;
    }
    // model3d is not a GPU fragment pipeline, but its parameters still use the same schema
    // (and may include file defaults resolved against the package dir).
    const bool reservedUniforms = backend == QLatin1String("gpu");
    const auto params = GpuPackageParse::parseParameters(root.value(QStringLiteral("parameters")).toArray(),
                                                          &entry.meta.parameters, reservedUniforms, packageDir);
    if (!params) {
        setError(errorOut, &entry, params.error());
        return entry;
    }

    if (root.contains(QStringLiteral("fixedParams")))
        GpuPackageParse::parseFixedParams(root.value(QStringLiteral("fixedParams")).toObject(),
                                          &entry.fixedParams);

    if (backend == QLatin1String("model3d")) {
        entry.isModel3d = true;
        entry.meta.compositorOnly = true;
        entry.gpu.packageDir = packageDir;
        return entry;
    }

    // Like model3d: not a fragment pipeline, but the same parameter schema, and the renderer
    // needs packageDir to find the package's own mesh topology.
    if (backend == QLatin1String("faceswap")) {
        entry.isFaceSwap = true;
        entry.meta.compositorOnly = true;
        entry.gpu.packageDir = packageDir;
        return entry;
    }

    if (backend == QLatin1String("gpu")) {
        entry.isGpu = true;
        entry.filterName = QStringLiteral("gpu");
        // Effects have a single source frame.
        const auto pipeline = GpuPackageParse::loadGpuPipeline(root, packageDir, /*maxSourceIndex=*/0, &entry.gpu);
        if (!pipeline) {
            setError(errorOut, &entry, pipeline.error());
            return entry;
        }
        GpuPackageParse::collectRuntimeParams(entry.meta.parameters, &entry.gpu);
        // The mesh comes from the face track, which only "requires": "face" clips get.
        for (const drift::GpuEffectPass &pass : std::as_const(entry.gpu.passes)) {
            if (pass.geometry == drift::GpuEffectPass::Geometry::Face111 && !entry.needsFace) {
                entry.gpu.valid = false;
                setError(errorOut, &entry,
                         QStringLiteral("face111 geometry needs \"requires\": \"face\""));
                return entry;
            }
        }
        entry.gpu.needsDepth = entry.needsDepth;
        entry.gpu.needsMask = entry.needsMask;
        entry.gpu.needsGlyphIndex = entry.needsGlyphIndex;
        const QString units = root.value(QStringLiteral("historyUnits")).toString(QStringLiteral("project"));
        if (units != QLatin1String("project") && units != QLatin1String("source")) {
            entry.gpu.valid = false;
            setError(errorOut, &entry, QStringLiteral("historyUnits must be \"project\" or \"source\""));
            return entry;
        }
        entry.gpu.sourceUnits = units == QLatin1String("source");
        if (root.contains(QStringLiteral("history"))) {
            const int frames = root.value(QStringLiteral("history")).toInt(0);
            if (frames < 1 || frames > drift::kMaxHistoryFrames) {
                entry.gpu.valid = false;
                setError(errorOut, &entry,
                         QStringLiteral("history must be a whole number from 1 to %1")
                             .arg(drift::kMaxHistoryFrames));
                return entry;
            }
            entry.gpu.historyFrames = frames;
        }
        const int maxExact = entry.gpu.sourceUnits ? drift::kMaxSourceNeighbourFrames : drift::kMaxHistoryExactFrames;
        if (root.contains(QStringLiteral("historyExact"))) {
            const int exact = root.value(QStringLiteral("historyExact")).toInt(0);
            if (exact < 1 || exact > maxExact || (!entry.gpu.sourceUnits && exact > entry.gpu.historyFrames)) {
                entry.gpu.valid = false;
                setError(errorOut, &entry,
                         entry.gpu.sourceUnits
                             ? QStringLiteral("historyExact must be a whole number from 1 to %1").arg(maxExact)
                             : QStringLiteral("historyExact must be a whole number from 1 to %1, "
                                              "and no more than history")
                                   .arg(maxExact));
                return entry;
            }
            entry.gpu.historyExactFrames = exact;
        }
        if (root.contains(QStringLiteral("future"))) {
            const int future = root.value(QStringLiteral("future")).toInt(0);
            const int maxFuture = entry.gpu.sourceUnits ? drift::kMaxSourceNeighbourFrames : drift::kMaxFutureFrames;
            if (future < 1 || future > maxFuture) {
                entry.gpu.valid = false;
                setError(errorOut, &entry,
                         QStringLiteral("future must be a whole number from 1 to %1").arg(maxFuture));
                return entry;
            }
            entry.gpu.futureFrames = future;
        }
        if (entry.gpu.sourceUnits) {
            // The ring is not used, so "history" means nothing here: the prelude switch follows what is asked.
            entry.gpu.historyFrames = qMax(entry.gpu.historyExactFrames, entry.gpu.futureFrames > 0 ? 1 : 0);
        }
        entry.gpu.needsPrevOutput = root.value(QStringLiteral("previousOutput")).toBool(false);
        if (root.contains(QStringLiteral("padding"))) {
            const double padding = root.value(QStringLiteral("padding")).toDouble(-1.0);
            if (!(padding > 0.0 && padding <= 1.0)) {
                entry.gpu.valid = false;
                setError(errorOut, &entry, QStringLiteral("padding must be greater than 0 and at most 1"));
                return entry;
            }
            entry.gpu.padding = float(padding);
        }
        return entry;
    }

    if (backend == QLatin1String("compositor")) {
        entry.meta.compositorOnly = true;
        entry.filterName.clear();
        // No pipeline, but tools that write into the package (thumbnails) still need to find it.
        entry.gpu.packageDir = packageDir;
        return entry;
    }

    // libav
    entry.filterName = root.value(QStringLiteral("filterName")).toString();
    entry.graphTemplate = root.value(QStringLiteral("graphTemplate")).toString();
    if (entry.filterName.isEmpty() && entry.graphTemplate.isEmpty()) {
        setError(errorOut, &entry, QStringLiteral("libav effect needs filterName or graphTemplate"));
        return entry;
    }
    return entry;
}

QList<EffectPresetEntry> EffectPackageLoader::scanDirectories(const QStringList &rootDirs)
{
    QList<EffectPresetEntry> loaded;
    QSet<QString> seenIds;

    for (const QString &root : rootDirs) {
        if (root.isEmpty())
            continue;
        QDir dir(root);
        if (!dir.exists())
            continue;

        const QFileInfoList subdirs =
            dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : subdirs) {
            const QString packageDir = info.absoluteFilePath();
            if (!QFileInfo::exists(QDir(packageDir).filePath(QStringLiteral("effect.json"))))
                continue;

            QString error;
            EffectPresetEntry entry = loadPackage(packageDir, &error);
            if (!error.isEmpty() || entry.meta.id.isEmpty()) {
                qWarning("EffectPackageLoader: skip %s: %s", qPrintable(packageDir),
                         qPrintable(error.isEmpty() ? QStringLiteral("invalid package") : error));
                continue;
            }
            // Installed addons supersede the bundled <appDir> copy — expected, so silent.
            if (seenIds.contains(entry.meta.id))
                continue;
            seenIds.insert(entry.meta.id);
            loaded.append(entry);
        }
    }

    std::sort(loaded.begin(), loaded.end(), [](const EffectPresetEntry &a, const EffectPresetEntry &b) {
        if (a.catalogOrder != b.catalogOrder)
            return a.catalogOrder < b.catalogOrder;
        return a.meta.id < b.meta.id;
    });
    return loaded;
}

QStringList EffectPackageLoader::defaultSearchPaths()
{
    return PackageSearchPaths::defaultSearchPaths(QStringLiteral("DRIFT_EFFECTS_DIR"),
                                                  QStringLiteral("effects"),
                                                  QStringLiteral("effects"));
}
