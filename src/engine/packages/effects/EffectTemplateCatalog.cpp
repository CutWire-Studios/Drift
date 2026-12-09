#include "engine/packages/effects/EffectTemplateCatalog.h"

#include "core/base/Json.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/GpuPackageParse.h"
#include "engine/addons/PackageSearchPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <optional>
#include <vector>

struct TemplatePulseJson
{
    std::optional<QString> param;
    std::optional<double> rest;
    std::optional<double> peak;
    std::optional<int> decayMs;
};

struct TemplateSpeedPulseJson
{
    std::optional<double> rest;
    std::optional<double> peak;
    std::optional<int> decayMs;
};

struct TemplateLayerJson
{
    std::optional<QString> effectId;
    std::optional<QMap<QString, QVariant>> params;
    std::optional<TemplatePulseJson> pulse;
};

struct TemplateTrackJson
{
    std::optional<QString> role;
    std::optional<double> opacity;
    std::optional<std::vector<TemplateLayerJson>> layers;
    std::optional<TemplateSpeedPulseJson> speedPulse;
};

struct TemplateClonesJson
{
    std::optional<int> count;
    std::optional<std::vector<double>> opacity;
    std::optional<std::vector<double>> scale;
};

struct TemplateIdJson
{
    std::optional<QString> id;
};

struct TemplateJson
{
    std::optional<QString> id;
    std::optional<QString> displayName;
    std::optional<QString> category;
    std::optional<int> order;
    std::optional<QString> sync;
    std::optional<bool> requiresSegmentation;
    std::optional<TemplateClonesJson> clones;
    std::optional<TemplateSpeedPulseJson> speedPulse;
    std::optional<std::vector<TemplateTrackJson>> tracks;
    std::optional<std::vector<TemplateLayerJson>> layers;
};

namespace {

QList<EffectTemplateEntry> g_catalog;
bool g_loaded = false;

QString labelForCategory(const QString &slug)
{
    if (slug == QLatin1String("rhythm") || slug == QLatin1String("hype"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Hype");
    if (slug == QLatin1String("look") || slug == QLatin1String("dreamy"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Dreamy");
    if (slug == QLatin1String("cinematic"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Cinematic");
    if (slug == QLatin1String("clone"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Clone");
    if (slug == QLatin1String("anime"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Anime");
    if (slug == QLatin1String("retro"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Retro");
    if (slug == QLatin1String("chaos"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Chaos");
    if (slug == QLatin1String("drama"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Drama");
    if (slug == QLatin1String("transition"))
        return QCoreApplication::translate("EffectTemplateCatalog", "Transition");
    if (slug.isEmpty())
        return QCoreApplication::translate("EffectTemplateCatalog", "Other");
    QString label = slug;
    label[0] = label[0].toUpper();
    return label;
}

std::optional<EffectTemplatePulse> parsePulse(const TemplatePulseJson &obj)
{
    EffectTemplatePulse pulse;
    pulse.param = obj.param.value_or(QString());
    if (pulse.param.isEmpty())
        return std::nullopt;
    pulse.rest = obj.rest.value_or(0.0);
    pulse.peak = obj.peak.value_or(1.0);
    pulse.decayMs = obj.decayMs.value_or(100);
    pulse.valid = true;
    return pulse;
}

std::optional<EffectTemplateSpeedPulse> parseSpeedPulse(const TemplateSpeedPulseJson &obj)
{
    if (!obj.rest && !obj.peak && !obj.decayMs)
        return std::nullopt;

    EffectTemplateSpeedPulse pulse;
    pulse.rest = obj.rest.value_or(1.0);
    pulse.peak = obj.peak.value_or(0.4);
    pulse.decayMs = obj.decayMs.value_or(600);
    pulse.valid = true;
    return pulse;
}

bool parseLayerObject(const TemplateLayerJson &layerObj, EffectTemplateLayer *layerOut)
{
    const QString effectId = layerObj.effectId.value_or(QString());
    if (effectId.isEmpty() || !effectDefForId(effectId))
        return false;

    layerOut->effectId = effectId;
    if (layerObj.params) {
        for (auto it = layerObj.params->constBegin(); it != layerObj.params->constEnd(); ++it) {
            // Numbers have always reached the effect as doubles, whether or not the file wrote a decimal point.
            layerOut->params.insert(it.key(), it.value().typeId() == QMetaType::LongLong
                                                  ? QVariant(it.value().toDouble())
                                                  : it.value());
        }
    }

    if (layerObj.pulse) {
        if (const std::optional<EffectTemplatePulse> pulse = parsePulse(*layerObj.pulse))
            layerOut->pulse = *pulse;
    }
    return true;
}

std::optional<EffectTemplateTrack> parseTrack(const TemplateTrackJson &trackObj, const QString &packageDir)
{
    const QString role = trackObj.role.value_or(QString());
    if (role.isEmpty())
        return std::nullopt;

    EffectTemplateTrack track;
    track.role = role;
    track.opacity = trackObj.opacity.value_or(1.0);

    for (const TemplateLayerJson &layerJson : trackObj.layers.value_or(std::vector<TemplateLayerJson>())) {
        EffectTemplateLayer layer;
        if (!parseLayerObject(layerJson, &layer))
            qWarning("EffectTemplateCatalog: skip layer in %s track '%s' (unknown effect)",
                     qPrintable(packageDir), qPrintable(role));
        else
            track.layers.append(layer);
    }

    if (trackObj.speedPulse) {
        if (const std::optional<EffectTemplateSpeedPulse> speedPulse = parseSpeedPulse(*trackObj.speedPulse))
            track.speedPulse = *speedPulse;
    }

    return track;
}

Expected<EffectTemplateEntry> loadManifest(const QString &packageDir)
{
    const QString jsonPath = QDir(packageDir).filePath(QStringLiteral("template.json"));
    const auto jsonRead = GpuPackageParse::readTextFile(jsonPath);
    const QString jsonText = jsonRead.value_or(QString());
    if (jsonText.isEmpty())
        return std::unexpected(jsonRead ? QStringLiteral("empty template.json") : jsonRead.error());

    const auto parsed = drift::json::readTolerant<TemplateJson>(jsonText.toUtf8());
    if (!parsed)
        return std::unexpected(QStringLiteral("invalid JSON: %1").arg(parsed.error()));

    const TemplateJson &root = *parsed;
    EffectTemplateEntry entry;
    entry.id = root.id.value_or(QString());
    if (entry.id.isEmpty()) {
        return std::unexpected(QStringLiteral("template.json missing id"));
    }
    entry.displayName = root.displayName.value_or(QString());
    if (entry.displayName.isEmpty())
        entry.displayName = entry.id;
    const QString categoryRaw = root.category.value_or(QString());
    entry.category = GpuPackageParse::slugifyCategory(categoryRaw.isEmpty() ? QStringLiteral("rhythm")
                                                                              : categoryRaw);
    entry.order = root.order.value_or(0);
    entry.sync = root.sync.value_or(QStringLiteral("onset"));
    entry.requiresSegmentation = root.requiresSegmentation.value_or(false);

    if (root.clones) {
        entry.clones.count = root.clones->count.value_or(0);
        for (const double v : root.clones->opacity.value_or(std::vector<double>()))
            entry.clones.opacities.append(v);
        for (const double v : root.clones->scale.value_or(std::vector<double>()))
            entry.clones.scales.append(v);
    }

    if (root.speedPulse) {
        if (const std::optional<EffectTemplateSpeedPulse> speedPulse = parseSpeedPulse(*root.speedPulse))
            entry.speedPulse = *speedPulse;
    }

    const std::vector<TemplateTrackJson> tracks = root.tracks.value_or(std::vector<TemplateTrackJson>());
    if (!tracks.empty()) {
        for (const TemplateTrackJson &trackJson : tracks) {
            const std::optional<EffectTemplateTrack> track = parseTrack(trackJson, packageDir);
            if (!track) {
                qWarning("EffectTemplateCatalog: skip invalid track in %s",
                         qPrintable(packageDir));
                continue;
            }
            entry.tracks.append(*track);
        }
    } else {
        for (const TemplateLayerJson &layerJson : root.layers.value_or(std::vector<TemplateLayerJson>())) {
            EffectTemplateLayer layer;
            if (!parseLayerObject(layerJson, &layer)) {
                qWarning("EffectTemplateCatalog: skip layer in %s (unknown effect)",
                         qPrintable(packageDir));
                continue;
            }
            entry.layers.append(layer);
        }
    }

    const bool hasLayers = !entry.layers.isEmpty();
    const bool hasTracks = !entry.tracks.isEmpty();
    if (!hasLayers && !hasTracks) {
        return std::unexpected(QStringLiteral("no valid layers remain after validation"));
    }

    entry.packageDir = packageDir;
    entry.thumbnailPath =
        GpuPackageParse::resolvePackageAsset(packageDir, QStringLiteral("thumbnail.webp"));
    if (entry.thumbnailPath.isEmpty()) {
        entry.thumbnailPath =
            GpuPackageParse::resolvePackageAsset(packageDir, QStringLiteral("thumbnail.png"));
    }
    return entry;
}

QList<EffectTemplateEntry> scanDirectories(const QStringList &rootDirs)
{
    QList<EffectTemplateEntry> loaded;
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
            if (!QFileInfo::exists(QDir(packageDir).filePath(QStringLiteral("template.json"))))
                continue;

            const auto entry = loadManifest(packageDir);
            if (!entry) {
                qWarning("EffectTemplateCatalog: skip %s: %s", qPrintable(packageDir),
                         qPrintable(entry.error().isEmpty() ? QStringLiteral("invalid package") : entry.error()));
                continue;
            }
            // Installed addons supersede the bundled <appDir> copy — expected, so silent.
            if (seenIds.contains(entry->id))
                continue;
            seenIds.insert(entry->id);
            loaded.append(*entry);
        }
    }

    std::sort(loaded.begin(), loaded.end(),
              [](const EffectTemplateEntry &a, const EffectTemplateEntry &b) {
                  if (a.order != b.order)
                      return a.order < b.order;
                  return a.id < b.id;
              });
    return loaded;
}

void ensureLoaded()
{
    if (!g_loaded)
        reloadEffectTemplateCatalog();
}

} // namespace

QStringList defaultEffectTemplateSearchPaths()
{
    return PackageSearchPaths::defaultSearchPaths(QStringLiteral("DRIFT_TEMPLATES_DIR"),
                                                  QStringLiteral("effect-templates"),
                                                  QStringLiteral("effect-templates"));
}

void reloadEffectTemplateCatalog(const QStringList &packageRoots)
{
    const QStringList roots =
        packageRoots.isEmpty() ? defaultEffectTemplateSearchPaths() : packageRoots;
    g_catalog = scanDirectories(roots);
    g_loaded = true;
}

const QList<EffectTemplateEntry> &effectTemplateCatalog()
{
    ensureLoaded();
    return g_catalog;
}

const EffectTemplateEntry *effectTemplateForId(const QString &id)
{
    ensureLoaded();
    for (const EffectTemplateEntry &entry : g_catalog) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

QList<QPair<QString, QString>> effectTemplateCategories()
{
    ensureLoaded();
    QList<QPair<QString, QString>> categories;
    QSet<QString> seen;
    for (const EffectTemplateEntry &entry : g_catalog) {
        if (seen.contains(entry.category))
            continue;
        seen.insert(entry.category);
        categories.append({entry.category, labelForCategory(entry.category)});
    }
    return categories;
}

QString effectTemplateCategoryLabel(const QString &categoryId)
{
    return labelForCategory(categoryId);
}

QString installUserTemplate(const QString &templateJsonPath, QString *idOut)
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                         + QStringLiteral("/effect-templates");
    const auto textRead = GpuPackageParse::readTextFile(templateJsonPath);
    const QString text = textRead.value_or(QString());
    if (text.isEmpty())
        return textRead ? QStringLiteral("empty template") : textRead.error();
    const auto idOnly = drift::json::readTolerant<TemplateIdJson>(text.toUtf8());
    const QString id = idOnly ? idOnly->id.value_or(QString()) : QString();
    static const QRegularExpression safeId(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    if (!safeId.match(id).hasMatch())
        return QStringLiteral("template id is missing or not a safe folder name");

    const QString staging = QDir(root).filePath(QStringLiteral(".import-") + id);
    QDir(staging).removeRecursively();
    if (!QDir().mkpath(staging))
        return QStringLiteral("cannot write to the templates folder");
    QString error;
    if (!QFile::copy(templateJsonPath, QDir(staging).filePath(QStringLiteral("template.json"))))
        error = QStringLiteral("cannot copy the template");
    else if (const auto loaded = loadManifest(staging); !loaded)
        error = loaded.error().isEmpty() ? QStringLiteral("invalid template") : loaded.error();
    if (!error.isEmpty()) {
        QDir(staging).removeRecursively();
        return error;
    }
    const QString destination = QDir(root).filePath(id);
    QDir(destination).removeRecursively();
    if (!QDir().rename(staging, destination)) {
        QDir(staging).removeRecursively();
        return QStringLiteral("cannot move the template into place");
    }
    reloadEffectTemplateCatalog();
    if (idOut)
        *idOut = id;
    return {};
}
