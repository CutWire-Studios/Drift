#pragma once

#include "app/editor/ProjectLiveness.h"
#include "app/editor/StorageValues.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <utility>

class AppController;
class QFileInfo;
class QLockFile;

// What Drift keeps on this device and the clearing of it, reached from QML as EditorState.storage.
// Every file under the cache root and the app data folders is in exactly one category. Files are
// walked and deleted off the GUI thread; nothing is ever cleared without being asked for.
class StorageController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QList<drift::StorageCategory> categories READ categories NOTIFY changed FINAL)
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed FINAL)
    Q_PROPERTY(qint64 selectedBytes READ selectedBytes NOTIFY changed FINAL)
    // Measuring or clearing.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(bool clearing READ clearing NOTIFY busyChanged FINAL)
    // False until the first measurement is in.
    Q_PROPERTY(bool measured READ measured NOTIFY changed FINAL)
    // Why no project data can be called unused right now; empty when it can.
    Q_PROPERTY(QString unusedBlocked READ unusedBlocked NOTIFY changed FINAL)

public:
    explicit StorageController(AppController *app, QObject *parent = nullptr);
    ~StorageController() override;

    static QStringList clearableIds();

    QList<drift::StorageCategory> categories() const;
    qint64 totalBytes() const;
    qint64 selectedBytes() const;
    bool busy() const { return m_state != State::Idle; }
    bool clearing() const { return m_state == State::Clearing; }
    bool measured() const { return m_measured; }
    QString unusedBlocked() const { return m_unusedBlocked; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setSelected(const QString &id, bool selected);
    // Clears the selected categories, reporting the result, or why it did not start, as a message.
    Q_INVOKABLE void clearSelected();
    // Clears these categories (each one of clearableIds()). Returns why it cannot start, empty when
    // it did; clearFinished follows.
    QString clear(const QStringList &ids);

    // The render queue lives beside the editor and not in it.
    void setRenderQueueBusy(std::function<bool()> busy) { m_renderQueueBusy = std::move(busy); }
    // Files changed since then are left alone. Test seam; it is when this object was made.
    void setSessionStart(const QDateTime &start) { m_sessionStart = start; }

signals:
    void changed();
    void busyChanged();
    void measureFinished();
    void clearFinished(qint64 freedBytes, const QStringList &problems);

private:
    enum class State { Idle, Measuring, Clearing };

    struct Places
    {
        QString cache;
        QString appData;
        QString appLocalData;
        QStringList addonDirs; // the ones that can be downloaded again
        QString addonCache;
        QString reversed;
        QStringList projectData;
        QHash<QString, QString> cacheFolders; // folder of the cache -> category id
    };
    struct Measurement
    {
        QHash<QString, qint64> bytes;
        QString unusedBlocked;
    };
    struct Removal
    {
        qint64 bytes = 0;
        QStringList failed;
    };

    static QString categoryOf(const QString &path, const Places &places);
    static void forEachFile(const Places &places,
                            const std::function<void(const QFileInfo &, const QString &category)> &fn);
    static Measurement measure(const Places &places, const drift::UnusedDataInput &input);
    static Removal removeCaches(const Places &places, const QSet<QString> &ids, const QDateTime &before,
                                const QStringList &trash);

    void setState(State state);
    void startMeasuring();
    void finishMeasuring(const Measurement &measurement);
    Places places() const;
    drift::UnusedDataInput unusedInput() const;
    // Why nothing may be deleted now. Empty when it may.
    QString workInTheWay() const;
    void removeUnused(const drift::UnusedData &plan, const drift::UnusedDataInput &input);
    void removeAddons();
    void continueClearing(const drift::UnusedData &plan, const drift::UnusedDataInput &input);
    void finishClearing(const Removal &removal);

    AppController *m_app = nullptr;
    QDateTime m_sessionStart;
    std::function<bool()> m_renderQueueBusy;

    State m_state = State::Idle;
    bool m_measured = false;
    QHash<QString, qint64> m_bytes;
    QString m_unusedBlocked;
    QSet<QString> m_selected;

    // The clearing under way.
    QSet<QString> m_clearing;
    QDateTime m_clearStarted;
    std::unique_ptr<QLockFile> m_instanceLock;
    QStringList m_trash;
    qint64 m_freed = 0;
    QStringList m_problems;
    // clearFinished goes out once the measurement after it is in.
    bool m_reportPending = false;
};
