#include "engine/packages/audio/AudioEffectCatalog.h"

#include "core/base/Json.h"
#include "engine/packages/GpuPackageParse.h"
#include "engine/addons/PackageSearchPaths.h"
#include "engine/audio/dsp/AudioEffectFactory.h"
#include "engine/audio/dsp/ParametricEq.h"
#include "engine/audio/dsp/WavReader.h"

#include <QMutex>
#include <QMutexLocker>
#include <deque>
#include <memory>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <map>
#include <optional>
#include <variant>

struct AudioEffectManifestJson
{
    std::optional<QString> backend;
    std::optional<QString> id;
    std::optional<QString> displayName;
    std::optional<QString> category;
    std::optional<int> order;
    std::optional<int> prerollMs;
    std::optional<QString> processor;
    std::vector<GpuPackageParse::ParamDoc> parameters;
    std::optional<glz::raw_json> graph;
    std::optional<QString> icon;
    std::optional<QString> thumbnail;
};

// The audio-only manifest keys, read in a second pass so the shared parameter parser stays as it is.
// "ui" is the Forge's spelling of a parameter's unit.
struct AudioParamUiDoc
{
    QString unit;
};

struct AudioParamExtraDoc
{
    QString identifier;
    QString key;
    bool advanced = false;
    QString unit;
    QString scale;
    bool tempoSync = false;
    std::optional<AudioParamUiDoc> ui;
};

struct AudioPresetDoc
{
    QString id;
    QString displayName;
    QString name; // the Forge writes "name"
    // A switch is written as true or false.
    std::map<std::string, std::variant<double, bool>> values;
};

struct AudioManifestExtrasJson
{
    QString editor;
    std::vector<AudioParamExtraDoc> parameters;
    std::vector<AudioPresetDoc> presets;
};

namespace {

std::shared_ptr<AudioEffectEntry> g_draft;
std::deque<std::shared_ptr<AudioEffectEntry>> g_retiredDrafts;
QMutex g_draftMutex;
constexpr size_t kDraftRetireDepth = 8;

QList<AudioEffectEntry> g_catalog;
bool g_loaded = false;

// User-facing labels for the known category slugs; unknown slugs are title-cased as a fallback.
QString labelForCategory(const QString &slug)
{
    if (slug == QLatin1String("voice"))
        return QCoreApplication::translate("AudioEffectCatalog", "Voice");
    if (slug == QLatin1String("transmission"))
        return QCoreApplication::translate("AudioEffectCatalog", "Transmission");
    if (slug == QLatin1String("texture"))
        return QCoreApplication::translate("AudioEffectCatalog", "Texture");
    if (slug == QLatin1String("space"))
        return QCoreApplication::translate("AudioEffectCatalog", "Space");
    if (slug.isEmpty())
        return QCoreApplication::translate("AudioEffectCatalog", "Other");
    QString label = slug;
    label[0] = label[0].toUpper();
    return label;
}

// Impulse responses are capped so a package cannot stall the mixer: the convolution is set up on
// the mixing thread whenever a clip's chain is rebuilt.
constexpr qint64 kMaxIrBytes = 10 * 1024 * 1024;
constexpr double kMaxIrSeconds = 10.0;

// Reads an "ir" path from a graph manifest. Only files inside the package are allowed, so an
// installed addon cannot read arbitrary files off the disk.
std::shared_ptr<const drift::audiofx::IrData> loadPackageIr(const QString &packageDir, const std::string &path,
                                                             std::string *error)
{
    const QString rel = QString::fromStdString(path);
    const QString root = QFileInfo(packageDir).canonicalFilePath();
    const QString file = QFileInfo(QDir(packageDir).filePath(rel)).canonicalFilePath();
    if (QFileInfo(rel).isAbsolute() || file.isEmpty() || !file.startsWith(root + QLatin1Char('/'))) {
        *error = "impulse response '" + path + "' is not a file inside the package";
        return nullptr;
    }
    QFile in(file);
    if (in.size() > kMaxIrBytes) {
        *error = "impulse response '" + path + "' is larger than 10 MB";
        return nullptr;
    }
    if (!in.open(QIODevice::ReadOnly)) {
        *error = "cannot read impulse response '" + path + "'";
        return nullptr;
    }
    const QByteArray bytes = in.readAll();
    auto ir = std::make_shared<drift::audiofx::IrData>();
    std::string wavError;
    if (!drift::audiofx::readWav(reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size()),
                                 ir.get(), &wavError)) {
        *error = "impulse response '" + path + "': " + wavError;
        return nullptr;
    }
    if (ir->frames > ir->sampleRate * kMaxIrSeconds) {
        *error = "impulse response '" + path + "' is longer than 10 seconds";
        return nullptr;
    }
    return ir;
}

QString presetIdFor(const QString &text)
{
    QString id;
    for (const QChar c : text.toLower())
        id += c.isLetterOrNumber() ? c : QLatin1Char('_');
    return id;
}

// Presentation keys are optional and never fatal: a manifest with a malformed one loads without
// them rather than disappearing from the browser.
void parseAudioExtras(const QString &jsonText, AudioEffectEntry *entry)
{
    const auto extras = drift::json::readTolerant<AudioManifestExtrasJson>(jsonText.toUtf8());
    if (!extras) {
        qWarning("AudioEffectCatalog: %s: ignoring presets and parameter hints: %s", qPrintable(entry->id),
                 qPrintable(extras.error()));
        return;
    }
    QMap<QString, const drift::EffectParamSpec *> specs;
    for (const drift::EffectParamSpec &spec : std::as_const(entry->parameters))
        specs.insert(spec.key, &spec);

    for (const AudioParamExtraDoc &doc : extras->parameters) {
        const QString key = doc.identifier.isEmpty() ? doc.key : doc.identifier;
        const auto spec = specs.constFind(key);
        if (spec == specs.constEnd())
            continue;
        AudioParamMeta meta;
        meta.advanced = doc.advanced;
        meta.unit = !doc.unit.isEmpty() ? doc.unit : (doc.ui ? doc.ui->unit : QString());
        meta.tempoSync = doc.tempoSync;
        if (doc.scale == QLatin1String("log")) {
            if ((*spec)->min > 0.0 && !(*spec)->isEnum() && !(*spec)->isBoolean())
                meta.logScale = true;
            else
                qWarning("AudioEffectCatalog: %s: '%s' needs a positive minimum for \"scale\": \"log\"",
                         qPrintable(entry->id), qPrintable(key));
        } else if (!doc.scale.isEmpty() && doc.scale != QLatin1String("linear")) {
            qWarning("AudioEffectCatalog: %s: '%s' has unknown scale '%s'", qPrintable(entry->id),
                     qPrintable(key), qPrintable(doc.scale));
        }
        if (meta.advanced || !meta.unit.isEmpty() || meta.logScale || meta.tempoSync)
            entry->paramMeta.insert(key, meta);
    }

    if (extras->editor == QLatin1String("equalizer")) {
        bool complete = true;
        for (const drift::EqBandSpec &band : drift::kEqBands) {
            for (const char *key : {band.freqKey, band.gainKey, band.qKey})
                complete = complete && (!key || specs.contains(QLatin1String(key)));
        }
        if (complete && specs.contains(QLatin1String(drift::kEqOutputKey)))
            entry->editor = extras->editor;
        else
            qWarning("AudioEffectCatalog: %s: the equalizer editor needs a parameter for every knob of the eq pedal",
                     qPrintable(entry->id));
    }

    QSet<QString> seen;
    for (const AudioPresetDoc &doc : extras->presets) {
        AudioEffectPreset preset;
        preset.displayName = !doc.displayName.isEmpty() ? doc.displayName : doc.name;
        preset.id = !doc.id.isEmpty() ? doc.id : presetIdFor(preset.displayName);
        if (preset.displayName.isEmpty())
            preset.displayName = preset.id;
        if (preset.id.isEmpty() || seen.contains(preset.id)) {
            qWarning("AudioEffectCatalog: %s: skipping preset without a unique id", qPrintable(entry->id));
            continue;
        }
        for (const auto &[name, raw] : doc.values) {
            const double value = std::holds_alternative<bool>(raw) ? (std::get<bool>(raw) ? 1.0 : 0.0)
                                                                   : std::get<double>(raw);
            const QString key = QString::fromStdString(name);
            const auto spec = specs.constFind(key);
            if (spec == specs.constEnd()) {
                qWarning("AudioEffectCatalog: %s: preset '%s' sets unknown parameter '%s'; ignored",
                         qPrintable(entry->id), qPrintable(preset.id), qPrintable(key));
                continue;
            }
            preset.values.insert(key, std::clamp(value, (*spec)->min, (*spec)->max));
        }
        if (preset.values.isEmpty())
            continue;
        seen.insert(preset.id);
        entry->presets.append(preset);
    }
}

Expected<AudioEffectEntry> loadManifest(const QString &packageDir)
{
    const QString jsonPath = QDir(packageDir).filePath(QStringLiteral("audio-effect.json"));
    const auto jsonRead = GpuPackageParse::readTextFile(jsonPath);
    const QString jsonText = jsonRead.value_or(QString());
    if (jsonText.isEmpty())
        return std::unexpected(jsonRead ? QStringLiteral("empty audio-effect.json") : jsonRead.error());

    const auto parsed = drift::json::readTolerant<AudioEffectManifestJson>(jsonText.toUtf8());
    if (!parsed)
        return std::unexpected(QStringLiteral("invalid JSON: %1").arg(parsed.error()));

    const AudioEffectManifestJson &root = *parsed;
    const QString backend = root.backend.value_or(QString());
    if (backend != QLatin1String("juce")) {
        if (backend.isEmpty())
            return std::unexpected(QStringLiteral("audio-effect.json missing backend"));
        if (backend == QLatin1String("avfilter")) {
            return std::unexpected(QStringLiteral(
                "backend 'avfilter' is no longer supported; audio effects are JUCE processors"));
        }
        return std::unexpected(QStringLiteral("unsupported backend '%1'").arg(backend));
    }

    AudioEffectEntry entry;
    entry.id = root.id.value_or(QString());
    if (entry.id.isEmpty()) {
        return std::unexpected(QStringLiteral("audio-effect.json missing id"));
    }
    entry.displayName = root.displayName.value_or(QString());
    if (entry.displayName.isEmpty())
        entry.displayName = entry.id;
    const QString categoryRaw = root.category.value_or(QString());
    entry.category = GpuPackageParse::slugifyCategory(categoryRaw.isEmpty() ? QStringLiteral("space")
                                                                            : categoryRaw);
    entry.order = root.order.value_or(0);
    entry.prerollMs = root.prerollMs.value_or(0);

    entry.processorId = root.processor.value_or(QString());
    if (entry.processorId.isEmpty()) {
        return std::unexpected(QStringLiteral("audio-effect.json missing processor"));
    }

    // Parameters share the GPU effect param schema (identifier/displayName/min/max/default); reuse
    // the same parser so both catalogs accept identical JSON. GPU-specific rules are off here.
    if (const auto params = GpuPackageParse::parseParameters(root.parameters,
                                                             &entry.parameters, /*gpu=*/false);
        !params) {
        return std::unexpected(params.error());
    }

    parseAudioExtras(jsonText, &entry);

    std::vector<std::string> paramIds;
    std::vector<float> paramDefaults;
    for (const drift::EffectParamSpec &spec : entry.parameters) {
        paramIds.push_back(spec.key.toStdString());
        paramDefaults.push_back(static_cast<float>(spec.defaultValue));
    }

    // Reject at load rather than at playback: a manifest naming a processor nobody implements, or a
    // graph that does not validate, would otherwise show up in the browser and then do nothing.
    if (entry.processorId == QLatin1String("graph")) {
        if (!root.graph || root.graph->str.empty() || root.graph->str.front() != '{') {
            return std::unexpected(QStringLiteral("processor 'graph' needs a \"graph\" object"));
        }
        const std::string &json = root.graph->str;
        std::string graphError;
        entry.graph = drift::audiofx::parseAudioGraph(
            json, std::move(paramIds), std::move(paramDefaults),
            [&packageDir](const std::string &path, std::string *error) { return loadPackageIr(packageDir, path, error); },
            &graphError);
        if (!entry.graph) {
            return std::unexpected(QStringLiteral("graph: %1").arg(QString::fromStdString(graphError)));
        }
        // The manifest's prerollMs is a floor; the graph knows its own tails.
        entry.prerollMs = std::max(entry.prerollMs, entry.graph->prerollMs);
    } else {
        entry.graph = drift::audiofx::classicGraph(entry.processorId.toStdString(), std::move(paramIds),
                                                   std::move(paramDefaults));
        if (!entry.graph) {
            return std::unexpected(QStringLiteral("unknown processor '%1'").arg(entry.processorId));
        }
    }

    entry.icon = root.icon.value_or(QString());
    // Optional thumbnail: explicit relative/absolute path, else thumbnail.webp, then thumbnail.png, in the package.
    QString thumbRel = root.thumbnail.value_or(QString());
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

    entry.packageDir = packageDir;
    return entry;
}

QList<AudioEffectEntry> scanDirectories(const QStringList &rootDirs)
{
    QList<AudioEffectEntry> loaded;
    QSet<QString> seenIds;

    for (const QString &root : rootDirs) {
        if (root.isEmpty())
            continue;
        QDir dir(root);
        if (!dir.exists())
            continue;

        const QFileInfoList subdirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : subdirs) {
            const QString packageDir = info.absoluteFilePath();
            if (!QFileInfo::exists(QDir(packageDir).filePath(QStringLiteral("audio-effect.json"))))
                continue;

            const auto entry = loadManifest(packageDir);
            if (!entry) {
                qWarning("AudioEffectCatalog: skip %s: %s", qPrintable(packageDir),
                         qPrintable(entry.error().isEmpty() ? QStringLiteral("invalid package") : entry.error()));
                continue;
            }
            // Higher-priority roots (installed addons, DRIFT_*_DIR) intentionally supersede the
            // bundled <appDir>/audio-effects copy — expected, so silent.
            if (seenIds.contains(entry->id))
                continue;
            seenIds.insert(entry->id);
            loaded.append(*entry);
        }
    }

    std::sort(loaded.begin(), loaded.end(), [](const AudioEffectEntry &a, const AudioEffectEntry &b) {
        if (a.order != b.order)
            return a.order < b.order;
        return a.id < b.id;
    });
    return loaded;
}

void ensureLoaded()
{
    if (!g_loaded)
        reloadAudioEffectCatalog();
}

} // namespace

QStringList defaultAudioEffectSearchPaths()
{
    return PackageSearchPaths::defaultSearchPaths(QStringLiteral("DRIFT_AUDIO_EFFECTS_DIR"),
                                                  QStringLiteral("audio-effects"),
                                                  QStringLiteral("audio-effects"));
}

Expected<AudioEffectEntry> loadAudioEffectPackage(const QString &packageDir)
{
    return loadManifest(packageDir);
}

void reloadAudioEffectCatalog(const QStringList &packageRoots)
{
    const QStringList roots = packageRoots.isEmpty() ? defaultAudioEffectSearchPaths() : packageRoots;
    g_catalog = scanDirectories(roots);
    g_loaded = true;
}

const QList<AudioEffectEntry> &audioEffectCatalog()
{
    ensureLoaded();
    return g_catalog;
}

void setDraftAudio(std::optional<AudioEffectEntry> entry)
{
    std::shared_ptr<AudioEffectEntry> next;
    if (entry) {
        next = std::make_shared<AudioEffectEntry>(std::move(*entry));
        next->id = kDraftAudioId;
    }
    QMutexLocker lock(&g_draftMutex);
    if (g_draft) {
        g_retiredDrafts.push_back(std::move(g_draft));
        while (g_retiredDrafts.size() > kDraftRetireDepth)
            g_retiredDrafts.pop_front();
    }
    g_draft = std::move(next);
}

const AudioEffectEntry *audioEffectDefForId(const QString &id)
{
    {
        QMutexLocker draftLock(&g_draftMutex);
        if (id == kDraftAudioId && g_draft)
            return g_draft.get();
    }
    ensureLoaded();
    for (const AudioEffectEntry &entry : g_catalog) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

QMap<QString, QVariant> resolvedAudioEffectParameters(const drift::Effect &effect,
                                                      const AudioEffectEntry &def)
{
    QMap<QString, QVariant> values;
    for (const drift::EffectParamSpec &spec : def.parameters) {
        const auto it = effect.parameters.constFind(spec.key);
        values.insert(spec.key, it != effect.parameters.constEnd() ? it.value()
                                                                    : QVariant(spec.defaultValue));
    }
    return values;
}

QVector<drift::AudioEffectSpec> audioEffectSpecsFor(const QList<drift::Effect> &effects,
                                                    drift::TimeUs ownerStartUs)
{
    QVector<drift::AudioEffectSpec> specs;
    specs.reserve(effects.size());

    for (const drift::Effect &effect : effects) {
        if (!effect.enabled)
            continue;
        const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId);
        if (!def)
            continue; // addon not installed — pass the audio through untouched

        drift::AudioEffectSpec spec;
        spec.key = def->id;
        spec.graph = def->graph;
        spec.prerollMs = def->prerollMs;

        const QMap<QString, QVariant> values = resolvedAudioEffectParameters(effect, *def);
        for (auto it = values.constBegin(); it != values.constEnd(); ++it)
            spec.parameters.insert(it.key(), static_cast<float>(it.value().toDouble()));
        for (auto it = effect.paramKeyframes.constBegin(); it != effect.paramKeyframes.constEnd(); ++it) {
            if (!it.value().isEmpty() && values.contains(it.key()))
                spec.keyframes.insert(it.key(), it.value());
        }
        spec.ownerStartUs = ownerStartUs;

        specs.append(spec);
    }

    return specs;
}

QStringList audioEffectPresetIds()
{
    ensureLoaded();
    QStringList ids;
    ids.reserve(g_catalog.size());
    for (const AudioEffectEntry &entry : g_catalog)
        ids.append(entry.id);
    return ids;
}

QList<QPair<QString, QString>> audioEffectCategories()
{
    ensureLoaded();
    QList<QPair<QString, QString>> categories;
    QSet<QString> seen;
    for (const AudioEffectEntry &entry : g_catalog) {
        if (seen.contains(entry.category))
            continue;
        seen.insert(entry.category);
        categories.append({entry.category, labelForCategory(entry.category)});
    }
    return categories;
}

QString audioEffectCategoryLabel(const QString &categoryId)
{
    return labelForCategory(categoryId);
}

double audioTempoSyncMs(double bpm, const QString &division, double maxMs)
{
    static const QRegularExpression pattern(QStringLiteral("^1/(\\d+)([dt]?)$"));
    const QRegularExpressionMatch match = pattern.match(division);
    if (bpm <= 0.0 || !match.hasMatch())
        return 0.0;
    const int denominator = match.captured(1).toInt();
    if (denominator <= 0)
        return 0.0;
    double ms = 60000.0 / bpm * 4.0 / denominator;
    if (match.captured(2) == QLatin1String("d"))
        ms *= 1.5;
    else if (match.captured(2) == QLatin1String("t"))
        ms *= 2.0 / 3.0;
    while (maxMs > 0.0 && ms > maxMs)
        ms /= 2.0;
    return ms;
}
