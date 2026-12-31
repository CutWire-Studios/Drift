#include "engine/audio/spatial/EarLibrary.h"

#include "core/storage/StorageManager.h"
#include "engine/audio/spatial/HrtfConvert.h"
#include "engine/audio/spatial/SofaFile.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <array>
#include <span>
#include <string>

namespace drift {

namespace {

constexpr qint64 kMaxFileBytes = 200 * 1024 * 1024;
constexpr qsizetype kMaxNameLength = 80;

struct BuiltIn
{
    const char *id;
    const char *file;
};
constexpr std::array<BuiltIn, 6> kBuiltIn{{
    {"standard", ":/hrtf/sadie2_ku100.hrtf"},
    {"ears1", ":/hrtf/sadie2_h6.hrtf"},
    {"ears2", ":/hrtf/sadie2_h7.hrtf"},
    {"ears3", ":/hrtf/sadie2_h11.hrtf"},
    {"ears4", ":/hrtf/sadie2_h18.hrtf"},
    {"ears5", ":/hrtf/sadie2_h19.hrtf"},
}};

const BuiltIn *builtIn(const QString &id)
{
    const auto it = std::find_if(kBuiltIn.begin(), kBuiltIn.end(), [&](const BuiltIn &b) { return id == QLatin1String(b.id); });
    return it == kBuiltIn.end() ? nullptr : &*it;
}

QString cannotSave()
{
    return QCoreApplication::translate("EarLibrary", "The ears could not be saved. Check the free space on the disk.");
}

QString messageFor(HrirProblem problem)
{
    switch (problem) {
    case HrirProblem::TooFewDirections:
        return QCoreApplication::translate("EarLibrary", "This SOFA file has too few directions to place sounds with.");
    case HrirProblem::Gaps:
        return QCoreApplication::translate("EarLibrary", "The directions in this SOFA file do not surround the head.");
    case HrirProblem::Silent:
        return QCoreApplication::translate("EarLibrary", "Some of the recordings in this SOFA file are silent.");
    case HrirProblem::Timing:
        return QCoreApplication::translate("EarLibrary", "The left and right ear in this SOFA file do not fit together.");
    }
    return {};
}

bool save(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

void sortByName(QList<EarSet> &sets)
{
    std::sort(sets.begin(), sets.end(), [](const EarSet &a, const EarSet &b) {
        const int order = a.name.localeAwareCompare(b.name);
        return order != 0 ? order < 0 : a.id < b.id;
    });
}

std::shared_ptr<const HrtfSet> readSet(const QString &path, int sampleRate)
{
    QFile file(path);
    std::string error = "cannot open it";
    std::shared_ptr<const HrtfSet> set;
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray bytes = file.readAll();
        set = HrtfSet::load(std::as_bytes(std::span(bytes.constData(), size_t(bytes.size()))), sampleRate, &error);
    }
    if (!set)
        qWarning("no head filters from %s: %s", qUtf8Printable(path), error.c_str());
    return set;
}

} // namespace

EarLibrary &EarLibrary::instance()
{
    static EarLibrary library(storage::dir(storage::Location::Ears));
    return library;
}

EarLibrary::EarLibrary(const QString &directory)
    : m_directory(directory)
{
}

QString EarLibrary::filePath(const QString &id, const char *suffix) const
{
    return QDir(m_directory).filePath(id + QLatin1String(suffix));
}

void EarLibrary::ensureListed() const
{
    if (m_listed)
        return;
    m_listed = true;
    if (m_directory.isEmpty())
        return;
    static const QRegularExpression pattern(QStringLiteral("^custom-[0-9a-f]{16}$"));
    const QFileInfoList files = QDir(m_directory).entryInfoList({QStringLiteral("custom-*.hrtf")}, QDir::Files);
    for (const QFileInfo &info : files) {
        const QString id = info.completeBaseName();
        if (!pattern.match(id).hasMatch())
            continue;
        QFile file(filePath(id, ".json"));
        QString name;
        if (file.open(QIODevice::ReadOnly))
            name = QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("name")).toString();
        m_custom.append({id, name.isEmpty() ? id : name, false});
    }
    sortByName(m_custom);
}

QList<EarSet> EarLibrary::list() const
{
    QList<EarSet> sets{{standardId(), QCoreApplication::translate("EarLibrary", "Standard"), true}};
    for (size_t i = 1; i < kBuiltIn.size(); ++i)
        sets.append({QLatin1String(kBuiltIn[i].id), QCoreApplication::translate("EarLibrary", "Ears %1").arg(i), true});
    const QMutexLocker lock(&m_mutex);
    ensureListed();
    return sets + m_custom;
}

bool EarLibrary::contains(const QString &id) const
{
    if (builtIn(id))
        return true;
    const QMutexLocker lock(&m_mutex);
    ensureListed();
    return std::any_of(m_custom.cbegin(), m_custom.cend(), [&](const EarSet &set) { return set.id == id; });
}

Expected<EarSet> EarLibrary::import(const QString &path, const QString &name)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The file could not be opened."));
    if (file.size() > kMaxFileBytes)
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The file is larger than 200 MB."));
    // Read no further than that either: the size of a stream is only a claim.
    const QByteArray bytes = file.read(kMaxFileBytes + 1);
    if (bytes.size() > kMaxFileBytes)
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The file is larger than 200 MB."));

    const Expected<HrirMeasurement> measurement = readSofa(bytes);
    if (!measurement)
        return std::unexpected(measurement.error());
    const auto data = convertHrirs(*measurement);
    if (!data)
        return std::unexpected(messageFor(data.error()));
    const std::vector<std::byte> asset = HrtfSet::write(*data);
    if (!HrtfSet::load(asset, HrtfSet::kSourceRate))
        return std::unexpected(messageFor(HrirProblem::Gaps));

    EarSet set;
    set.builtin = false;
    set.id = QStringLiteral("custom-")
             + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().first(16));
    set.name = name.simplified().left(kMaxNameLength);
    if (set.name.isEmpty())
        set.name = QFileInfo(path).completeBaseName().simplified().left(kMaxNameLength);
    if (set.name.isEmpty())
        set.name = set.id;

    const QMutexLocker lock(&m_mutex);
    ensureListed();
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory) || !writeName(set.id, set.name)
        || !save(filePath(set.id, ".hrtf"),
                 QByteArray(reinterpret_cast<const char *>(asset.data()), qsizetype(asset.size()))))
        return std::unexpected(cannotSave());
    m_custom.removeIf([&](const EarSet &other) { return other.id == set.id; });
    m_custom.append(set);
    sortByName(m_custom);
    m_sets.removeIf([&](const auto &entry) { return entry.key().first == set.id; });
    ++m_revision;
    return set;
}

Expected<> EarLibrary::writeName(const QString &id, const QString &name) const
{
    if (!save(filePath(id, ".json"), QJsonDocument(QJsonObject{{QStringLiteral("name"), name}}).toJson()))
        return std::unexpected(cannotSave());
    return {};
}

Expected<> EarLibrary::rename(const QString &id, const QString &name)
{
    const QString wanted = name.simplified().left(kMaxNameLength);
    if (wanted.isEmpty())
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The ears need a name."));
    const QMutexLocker lock(&m_mutex);
    ensureListed();
    const auto it = std::find_if(m_custom.begin(), m_custom.end(), [&](const EarSet &set) { return set.id == id; });
    if (it == m_custom.end())
        return std::unexpected(QCoreApplication::translate("EarLibrary", "Only imported ears can be renamed."));
    if (const Expected<> written = writeName(id, wanted); !written)
        return written;
    it->name = wanted;
    sortByName(m_custom);
    return {};
}

Expected<> EarLibrary::remove(const QString &id)
{
    const QMutexLocker lock(&m_mutex);
    ensureListed();
    const auto it = std::find_if(m_custom.begin(), m_custom.end(), [&](const EarSet &set) { return set.id == id; });
    if (it == m_custom.end())
        return std::unexpected(QCoreApplication::translate("EarLibrary", "Only imported ears can be removed."));
    const QString path = filePath(id, ".hrtf");
    if (QFile::exists(path) && !QFile::remove(path))
        return std::unexpected(QCoreApplication::translate("EarLibrary", "The ears could not be removed."));
    QFile::remove(filePath(id, ".json"));
    m_custom.erase(it);
    m_sets.removeIf([&](const auto &entry) { return entry.key().first == id; });
    ++m_revision;
    return {};
}

std::shared_ptr<const HrtfSet> EarLibrary::load(const QString &id, int sampleRate)
{
    const BuiltIn *shipped = builtIn(id);
    if (!shipped && !contains(id))
        return load(standardId(), sampleRate);
    const std::pair<QString, int> key(id, sampleRate);
    const quint64 revision = m_revision;
    {
        const QMutexLocker lock(&m_mutex);
        if (const auto it = m_sets.constFind(key); it != m_sets.cend())
            return *it;
    }
    // Not under the lock: another thread may want a set that is already there.
    std::shared_ptr<const HrtfSet> set = readSet(shipped ? QLatin1String(shipped->file) : filePath(id, ".hrtf"), sampleRate);
    if (!set)
        return id == standardId() ? nullptr : load(standardId(), sampleRate);
    const QMutexLocker lock(&m_mutex);
    if (revision == m_revision)
        m_sets.insert(key, set);
    return set;
}

} // namespace drift
