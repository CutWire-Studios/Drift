#include "core/text/TextPresetStore.h"

#include "core/text/TextJson.h"

#include "core/base/Json.h"
#include "core/storage/StorageManager.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <vector>

namespace drift {

namespace {

const QString kIdPrefix = QStringLiteral("user:");
constexpr int kFormatVersion = 3;

} // namespace

// Not in the anonymous namespace: Glaze's member-name reflection needs types with linkage.
struct TextPresetRecord
{
    QString id;
    QString label;
    QString sampleText;
    json::Generic style;
    std::optional<std::vector<TextPresetEffect>> effects;
    std::optional<std::vector<QString>> earlierStyleFingerprints;
};

struct TextPresetFile
{
    int version = kFormatVersion;
    std::vector<TextPresetRecord> presets;
};

namespace {

TextPresetRecord presetToRecord(const TextPreset &preset)
{
    TextPresetRecord record{preset.id, preset.label, preset.sampleText, json::toGeneric(preset.style),
                            std::nullopt, std::nullopt};
    if (!preset.earlierStyleFingerprints.isEmpty())
        record.earlierStyleFingerprints = std::vector<QString>(preset.earlierStyleFingerprints.begin(),
                                                              preset.earlierStyleFingerprints.end());
    if (!preset.effects.isEmpty())
        record.effects = std::vector<TextPresetEffect>(preset.effects.begin(), preset.effects.end());
    return record;
}

// `id` is taken from the record only when the caller trusts it (the library file); imports pass
// false so a shared file can never overwrite an existing preset by claiming its id.
TextPreset presetFromRecord(const TextPresetRecord &record, bool keepId)
{
    TextPreset preset;
    preset.builtIn = false;
    if (keepId)
        preset.id = record.id;
    preset.label = record.label;
    preset.sampleText = record.sampleText;
    json::Generic style = record.style;
    migrateTextStyleJson(style);
    const auto *fields = style.get_if<json::Generic::object_t>();
    if (fields && !fields->empty()) {
        Expected<TextStyle> parsed = json::readTextGeneric<TextStyle>(style, "text preset style");
        if (!parsed)
            return {};
        preset.style = std::move(*parsed);
    }
    if (record.effects) {
        for (const TextPresetEffect &effect : *record.effects) {
            if (!effect.id.isEmpty())
                preset.effects.append(effect);
        }
    }
    // A saved pack is the style itself; a stale packId pointing at whatever clip it came from
    // would make the picker claim the wrong parent pack.
    preset.style = savedTextPresetStyle(std::move(preset.style));
    if (keepId && record.earlierStyleFingerprints) {
        for (const QString &fingerprint : *record.earlierStyleFingerprints)
            preset.earlierStyleFingerprints.append(fingerprint);
    }
    return preset;
}

QString mintId()
{
    return kIdPrefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Drops every field still at its default, recursing into objects, so a field added by a later
// version leaves the fingerprints of existing looks unchanged. Array elements are kept whole.
void pruneDefaults(json::Generic &value, const json::Generic &defaults)
{
    auto *fields = value.get_if<json::Generic::object_t>();
    const auto *base = defaults.get_if<json::Generic::object_t>();
    if (!fields || !base)
        return;
    for (auto it = fields->begin(); it != fields->end();) {
        const auto match = base->find(it->first);
        if (match != base->end()) {
            if (json::writeGeneric(it->second) == json::writeGeneric(match->second)) {
                it = fields->erase(it);
                continue;
            }
            pruneDefaults(it->second, match->second);
        }
        ++it;
    }
}

} // namespace

bool isUserTextPresetId(const QString &id)
{
    return id.startsWith(kIdPrefix);
}

TextStyle savedTextPresetStyle(TextStyle style)
{
    style.packId.clear();
    style.presetStyleFingerprint.clear();
    style.keyframes.clear();
    return style;
}

QString textPresetStyleFingerprint(const TextStyle &style)
{
    TextStyle look = savedTextPresetStyle(style);
    look.scroll = TextScroll::None;
    look.scrollEnterOffscreen = false;
    look.scrollExitOffscreen = false;
    static const json::Generic defaults = json::toGeneric(TextStyle{});
    json::Generic encoded = json::toGeneric(look);
    pruneDefaults(encoded, defaults);
    // Keys keep the glz::meta field order, so equal looks always encode to the same bytes.
    return QString::fromLatin1(QCryptographicHash::hash(json::writeGeneric(encoded), QCryptographicHash::Sha256).toHex());
}

TextPresetReferenceState textPresetReferenceState(const TextStyle &style, const TextPreset &preset,
                                                  const QString &latestFingerprint)
{
    const QString fingerprint = textPresetStyleFingerprint(style);
    if (fingerprint == latestFingerprint)
        return TextPresetReferenceState::Current;
    const bool followsSavedLook = style.presetStyleFingerprint.isEmpty()
        ? preset.earlierStyleFingerprints.contains(fingerprint)
        : style.presetStyleFingerprint == fingerprint;
    return followsSavedLook ? TextPresetReferenceState::Outdated : TextPresetReferenceState::Modified;
}

TextPresetStore &TextPresetStore::instance()
{
    static TextPresetStore store;
    return store;
}

QString TextPresetStore::storePath()
{
    const QString base = storage::dir(storage::Location::AppDataRoot);
    if (base.isEmpty())
        return {};
    return QDir(base).filePath(QStringLiteral("text-presets.json"));
}

void TextPresetStore::ensureLoaded() const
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

    const auto library = json::readTolerant<TextPresetFile>(file.readAll());
    if (!library) {
        qWarning().noquote() << "Could not read" << path << ":" << library.error();
        return;
    }
    for (const TextPresetRecord &record : library->presets) {
        const TextPreset preset = presetFromRecord(record, true);
        if (preset.id.isEmpty() || preset.label.isEmpty())
            continue;
        m_presets.append(preset);
    }
}

bool TextPresetStore::save() const
{
    const QString path = storePath();
    if (path.isEmpty())
        return false;

    QDir().mkpath(QFileInfo(path).absolutePath());

    TextPresetFile library;
    for (const TextPreset &preset : m_presets)
        library.presets.push_back(presetToRecord(preset));

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(json::write(library, true));
    return file.commit();
}

QList<TextPreset> TextPresetStore::presets() const
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    return m_presets;
}

std::optional<TextPreset> TextPresetStore::presetForId(const QString &id) const
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (const TextPreset &preset : m_presets) {
        if (preset.id == id)
            return preset;
    }
    return std::nullopt;
}

QString TextPresetStore::add(const QString &label, const TextStyle &style,
                             const QString &sampleText, const QList<TextPresetEffect> &effects)
{
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty())
        return {};

    QMutexLocker locker(&m_mutex);
    ensureLoaded();

    TextPreset preset;
    preset.builtIn = false;
    preset.id = mintId();
    preset.label = trimmed;
    preset.style = savedTextPresetStyle(style);
    preset.effects = effects;
    preset.sampleText = sampleText.trimmed().isEmpty() ? trimmed : sampleText.trimmed();

    m_presets.prepend(preset);
    if (!save()) {
        m_presets.removeFirst();
        return {};
    }
    return preset.id;
}

bool TextPresetStore::update(const QString &id, const TextStyle &style)
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (TextPreset &preset : m_presets) {
        if (preset.id != id)
            continue;
        const TextStyle next = savedTextPresetStyle(style);
        const QString earlier = textPresetStyleFingerprint(preset.style);
        if (earlier == textPresetStyleFingerprint(next))
            return true;
        const TextPreset previous = preset;
        if (!preset.earlierStyleFingerprints.contains(earlier))
            preset.earlierStyleFingerprints.append(earlier);
        preset.style = next;
        if (!save()) {
            preset = previous;
            return false;
        }
        return true;
    }
    return false;
}

bool TextPresetStore::rename(const QString &id, const QString &label)
{
    const QString trimmed = label.trimmed();
    if (trimmed.isEmpty())
        return false;

    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (TextPreset &preset : m_presets) {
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

bool TextPresetStore::remove(const QString &id)
{
    QMutexLocker locker(&m_mutex);
    ensureLoaded();
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets.at(i).id != id)
            continue;
        const TextPreset removed = m_presets.takeAt(i);
        if (!save()) {
            m_presets.insert(i, removed);
            return false;
        }
        return true;
    }
    return false;
}

bool TextPresetStore::exportToFile(const QString &id, const QString &path) const
{
    const std::optional<TextPreset> preset = presetForId(id);
    if (!preset)
        return false;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(json::write(presetToRecord(*preset), true));
    return file.commit();
}

QString TextPresetStore::importFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    const auto record = json::readTolerant<TextPresetRecord>(file.readAll());
    const auto *fields = record ? record->style.get_if<json::Generic::object_t>() : nullptr;
    if (!fields || fields->empty())
        return {};

    const TextPreset incoming = presetFromRecord(*record, false);
    const QString label = incoming.label.isEmpty() ? QFileInfo(path).completeBaseName()
                                                   : incoming.label;
    return add(label, incoming.style, incoming.sampleText, incoming.effects);
}

void TextPresetStore::reload()
{
    QMutexLocker locker(&m_mutex);
    m_loaded = false;
    m_presets.clear();
}

} // namespace drift
