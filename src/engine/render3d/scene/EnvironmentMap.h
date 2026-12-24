#pragma once

#include "core/base/Expected.h"

#include <QHash>
#include <QMutex>
#include <QString>
#include <QVector3D>
#include <QWaitCondition>
#include <qfloat16.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace drift {

// The panorama (.hdr) of an Environment clip as light. The picture is equirectangular: its middle is
// straight ahead of the viewer, its left and right edges meet behind them.
//
// A matte surface needs only what nine colours can say; a shiny one looks into the picture, blurred as
// much as the surface is rough. Both are worked out here once per file, so drawing is a lookup.
struct EnvironmentMap
{
    static constexpr int kWidth = 512;
    static constexpr int kHeight = 256;
    // Level i is half the size of level i - 1 and blurred for a roughness of i / (kLevels - 1).
    static constexpr int kLevels = 6;

    // What reaches a surface facing (x, y, z), as factors of 1, x, y, z, xy, yz, xz, 3zz - 1 and xx - yy.
    std::array<QVector3D, 9> diffuse;
    std::array<std::vector<qfloat16>, kLevels> levels; // RGBA, linear light, top row first
};

// From a picture of any size: `rgb` holds width * height linear pixels, top row first.
std::shared_ptr<const EnvironmentMap> makeEnvironmentMap(const std::vector<float> &rgb, int width, int height);

// The file's picture through libavcodec, which gives floats where Qt gives 8 bits, then the above. The
// error is a sentence for the user.
[[nodiscard]] Expected<std::shared_ptr<const EnvironmentMap>> readEnvironmentMap(const QString &path);

// Why `path` cannot be a panorama, read from its first bytes. Empty when nothing speaks against it.
QString environmentFileProblem(const QString &path);

// The maps of the files in use, by path, size and time, so a file that changes on disk is read again.
class EnvironmentMaps
{
public:
    static EnvironmentMaps &shared();

    // Null when the file is missing or unreadable, which problem() then explains.
    std::shared_ptr<const EnvironmentMap> load(const QString &path);
    // The same without waiting: null as well while the file is read in the background, which this starts.
    std::shared_ptr<const EnvironmentMap> loadLater(const QString &path);

    struct Status
    {
        bool loading = false;
        QString problem; // a sentence for the user, empty when the file is fine
    };
    // Starts reading a file nobody has asked for yet.
    Status status(const QString &path);

    // Called from any thread when a file that loadLater() or status() started on is done.
    void setListener(std::function<void()> listener);

private:
    struct Entry
    {
        bool claimed = false; // somebody reads it
        bool awaited = false; // the listener wants to hear of it
        bool done = false;
        std::shared_ptr<const EnvironmentMap> map;
        QString problem;
        quint64 lastUsed = 0;
    };
    using EntryPtr = std::shared_ptr<Entry>;
    // The entry of the file as it is now. Needs m_mutex.
    EntryPtr entryFor(const QString &path);
    // Nothing when somebody else has claimed the entry.
    void read(const QString &path, const EntryPtr &entry);
    EntryPtr startReading(const QString &path);

    QMutex m_mutex;
    QWaitCondition m_done;
    QHash<QString, EntryPtr> m_entries;
    quint64 m_uses = 0;
    std::function<void()> m_listener;
};

} // namespace drift
