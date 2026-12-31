#pragma once

#include "core/base/Expected.h"
#include "engine/audio/spatial/HrtfSet.h"

#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>

#include <atomic>
#include <memory>
#include <utility>

namespace drift {

struct EarSet
{
    QString id;   // what a project stores: "standard", "ears1" .. "ears5" or "custom-<hash of the file>"
    QString name; // translated for the built-in ones
    bool builtin = true;

    bool operator==(const EarSet &) const = default;
};

// The ears 3D sound can be heard through: the ones Drift ships, and those imported from SOFA files,
// which live in the app data folder.
//
// Every function may be called from any thread. import() takes seconds and belongs on a worker.
class EarLibrary
{
public:
    static EarLibrary &instance();
    static QString standardId() { return QStringLiteral("standard"); }

    explicit EarLibrary(const QString &directory);

    // The built-in ones in their fixed order, then the imported ones by name.
    QList<EarSet> list() const;
    // False for ears imported on another computer or removed since: they sound like the standard ones.
    bool contains(const QString &id) const;

    // Converts and keeps a SOFA file; the file itself is not needed afterwards. An empty name means
    // the file's. The same file gets the same id anywhere, so importing it again restores the projects
    // that miss it. Errors are translated.
    [[nodiscard]] Expected<EarSet> import(const QString &path, const QString &name = {});
    [[nodiscard]] Expected<> rename(const QString &id, const QString &name);
    [[nodiscard]] Expected<> remove(const QString &id);

    // The shared set at a sample rate, or the standard one for an id that is not here. Reads the file the
    // first time it is asked for a set and rate. Null, with a warning, only if the build lost its own.
    std::shared_ptr<const HrtfSet> load(const QString &id, int sampleRate);

    // Changes whenever load() could return something else for an id than before.
    quint64 revision() const { return m_revision; }

private:
    QString filePath(const QString &id, const char *suffix) const;
    Expected<> writeName(const QString &id, const QString &name) const;
    void ensureListed() const; // call with m_mutex held

    const QString m_directory;
    mutable QMutex m_mutex;
    mutable bool m_listed = false;
    mutable QList<EarSet> m_custom;
    QHash<std::pair<QString, int>, std::shared_ptr<const HrtfSet>> m_sets;
    std::atomic<quint64> m_revision{1};
};

} // namespace drift
