#include "core/effects/EffectStackStore.h"

#include "core/effects/EffectJson.h"
#include "core/storage/StorageManager.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <vector>

namespace drift {

namespace {

const QString kIdPrefix = QStringLiteral("user:");
const QString kMarkerValue = QStringLiteral("effectStack");
constexpr int kPayloadVersion = 1;
constexpr int kLibraryVersion = 1;

QString mintId()
{
    return kIdPrefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

// Not in the anonymous namespace: Glaze's member-name reflection needs types with linkage.
struct EffectStackRecord
{
    std::optional<QString> drift;
    std::optional<int> version;
    std::optional<QString> id;
    QString label;
    double sourceDurationUs = 0;
    QList<Effect> effects;
    QList<Effect> audioEffects;
};

struct EffectStackLibrary
{
    int version = kLibraryVersion;
    std::vector<EffectStackRecord> presets;
};

namespace {

EffectStackRecord stackToRecord(const EffectStackPreset &preset)
{
    EffectStackRecord record;
    record.drift = kMarkerValue;
    record.version = kPayloadVersion;
    if (!preset.id.isEmpty())
        record.id = preset.id;
    record.label = preset.label;
    record.sourceDurationUs = static_cast<double>(preset.sourceDurationUs);
    record.effects = preset.effects;
    record.audioEffects = preset.audioEffects;
    return record;
}

EffectStackPreset stackFromRecord(const EffectStackRecord &record)
{
    EffectStackPreset preset;
    if (record.drift.value_or(QString()) != kMarkerValue)
        return preset; // not ours: ordinary clipboard text, or an unrelated JSON file
    // A payload from a future version may carry fields this build would silently drop, and
    // pasting half a stack is worse than pasting none.
    if (record.version.value_or(kPayloadVersion) > kPayloadVersion)
        return preset;

    preset.id = record.id.value_or(QString());
    preset.label = record.label;
    preset.sourceDurationUs = static_cast<TimeUs>(record.sourceDurationUs);
    preset.effects = record.effects;
    preset.audioEffects = record.audioEffects;
    return preset;
}

// Presets saved before keyframes had tangents carry a track-wide interpolation, which the keyframe
// slice rewrites before the typed read.
template <class T>
Expected<T> readStoreFile(QByteArrayView bytes)
{
    std::optional<json::Generic> doc = json::parseGeneric(bytes);
    if (!doc)
        return json::readTolerant<T>(bytes);
    const auto migrateRecord = [](json::Generic &record) {
        auto *object = record.get_if<json::Generic::object_t>();
        if (!object)
            return;
        for (const char *key : {"effects", "audioEffects"}) {
            const auto it = object->find(std::string_view(key));
            auto *list = it != object->end() ? it->second.get_if<json::Generic::array_t>() : nullptr;
            if (!list)
                continue;
            for (json::Generic &effect : *list)
                migrateEffectJson(effect);
        }
    };
    migrateRecord(*doc);
    if (auto *object = doc->get_if<json::Generic::object_t>()) {
        const auto it = object->find(std::string_view("presets"));
        if (auto *presets = it != object->end() ? it->second.get_if<json::Generic::array_t>() : nullptr) {
            for (json::Generic &record : *presets)
                migrateRecord(record);
        }
    }
    return json::readTolerant<T>(json::writeGeneric(*doc));
}

} // namespace

QJsonObject effectStackToJson(const EffectStackPreset &preset)
{
    return QJsonDocument::fromJson(json::write(stackToRecord(preset))).object();
}

EffectStackPreset effectStackFromJson(const QJsonObject &object)
{
    const auto record = readStoreFile<EffectStackRecord>(QJsonDocument(object).toJson(QJsonDocument::Compact));
    return record ? stackFromRecord(*record) : EffectStackPreset();
}

bool isUserEffectPresetId(const QString &id)
{
    return id.startsWith(kIdPrefix);
}

EffectStackStore &EffectStackStore::instance()
{
    static EffectStackStore store;
    return store;
}

QString EffectStackStore::storePath()
{
    const QString base = storage::dir(storage::Location::AppDataRoot);
    if (base.isEmpty())
        return {};
    return QDir(base).filePath(QStringLiteral("effect-presets.json"));
}

void EffectStackStore::ensureLoaded() const
{
    if (m_loaded)
        return;
    m_loaded = true;
    m_presets.clear();

    const QString path = storePath();
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return; // no library yet

    const auto library = readStoreFile<EffectStackLibrary>(file.readAll());
    if (!library) {
        qWarning().noquote() << "Could not read" << path << ":" << library.error();
        return;
    }
    for (const EffectStackRecord &record : library->presets) {
        const EffectStackPreset preset = stackFromRecord(record);
        if (preset.id.isEmpty() || preset.label.isEmpty() || preset.isEmpty())
            continue;
        m_presets.append(preset);
    }
}

bool EffectStackStore::save() const
{
    const QString path = storePath();
    if (path.isEmpty())
        return false;

    QDir().mkpath(QFileInfo(path).absolutePath());

    EffectStackLibrary library;
    for (const EffectStackPreset &preset : m_presets)
        library.presets.push_back(stackToRecord(preset));

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(json::write(library, true));
    return file.commit();
}

QList<EffectStackPreset> EffectStackStore::presets() const
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    return m_presets;
}

std::optional<EffectStackPreset> EffectStackStore::presetForId(const QString &id) const
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (const EffectStackPreset &preset : m_presets) {
        if (preset.id == id)
            return preset;
    }
    return std::nullopt;
}

QString EffectStackStore::add(const QString &label, const EffectStackPreset &stack)
{
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty() || stack.isEmpty())
        return {};

    QMutexLocker locker(&m_mutex);
    ensureLoaded();

    EffectStackPreset preset = stack;
    preset.id = mintId();
    preset.label = trimmed;

    m_presets.prepend(preset);
    if (!save()) {
        m_presets.removeFirst();
        return {};
    }
    return preset.id;
}

bool EffectStackStore::rename(const QString &id, const QString &label)
{
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty())
        return false;

    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (EffectStackPreset &preset : m_presets) {
        if (preset.id != id)
            continue;
        const QString previous = preset.label;
        preset.label = trimmed;
        if (!save()) {
            preset.label = previous;
            return false;
        }
        return true;
    }
    return false;
}

bool EffectStackStore::remove(const QString &id)
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets.at(i).id != id)
            continue;
        const EffectStackPreset removed = m_presets.takeAt(i);
        if (!save()) {
            m_presets.insert(i, removed);
            return false;
        }
        return true;
    }
    return false;
}

bool EffectStackStore::exportToFile(const QString &id, const QString &path) const
{
    const std::optional<EffectStackPreset> preset = presetForId(id);
    if (!preset)
        return false;

    EffectStackPreset out = *preset;
    // An export is a payload like any other; carrying the library id would only invite an
    // importer to try to honour it.
    out.id.clear();

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(json::write(stackToRecord(out), true));
    return file.commit();
}

QString EffectStackStore::importFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    const auto record = readStoreFile<EffectStackRecord>(file.readAll());
    if (!record)
        return {};
    EffectStackPreset incoming = stackFromRecord(*record);
    if (incoming.isEmpty())
        return {};

    const QString label =
        incoming.label.isEmpty() ? QFileInfo(path).completeBaseName() : incoming.label;
    return add(label, incoming);
}

void EffectStackStore::reload()
{
    QMutexLocker locker(&m_mutex);
    m_loaded = false;
    m_presets.clear();
}

} // namespace drift
