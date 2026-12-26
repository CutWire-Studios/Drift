#pragma once

#include "app/editor/RecoveryStore.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/project/Project.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

// Which of the files Drift keeps under <AppData> a project can still need. No controller state, so
// any thread may use it.
namespace drift {

struct SessionContents
{
    QString projectId;
    RecoveryMeta meta;
    QSet<QString> strings;
};

// What the newest readable snapshot of a session names. Its undo states count too: they are the only
// record of the media only they use.
std::optional<SessionContents> readSessionContents(const RecoveryStore &store, const QString &id);

// Every file a project points at.
QStringList projectMediaPaths(const Project &project);

struct ProjectLiveness
{
    QSet<QString> live;      // names under <AppData>/projects
    QSet<QString> liveFiles; // files outside any bundle that a known project still points at
    bool unreadableRecent = false;
};

// Follows the recents, the recovery sessions, the pending saves and the open project.
ProjectLiveness projectLiveness(const QString &appData, const QStringList &recentPaths,
                                const Project &project, const QSet<QString> &historyMedia);

// One file, or one folder under projects/, that some project owns or owned.
struct ProjectDataItem
{
    QString path; // canonical
    bool isDir = false;
    qint64 bytes = 0;
};

// Which of a fixed set of file names turn up in the text of project files. Looking for names and not
// for paths errs wide: a moved AppData, a symlink or another spelling of the path still counts.
class LiveNames
{
public:
    explicit LiveNames(const QList<ProjectDataItem> &candidates);

    bool contains(const QString &fileName) const;
    void addText(const QString &text);
    void addText(const QByteArray &utf8) { addText(QString::fromUtf8(utf8)); }
    void addProject(const Project &project);
    // The folder a project of this id unpacks into.
    void addProjectId(const QString &id, const QString &path = {});
    // A .drift file of any age, a project document or a project folder. False when it, or a part of
    // it, cannot be read.
    [[nodiscard]] bool addProjectFile(const QString &path);
    // projectPathKey of every project added so far.
    QSet<QString> projectKeys() const { return m_projectKeys; }

private:
    [[nodiscard]] bool addProjectFolder(const QString &path);

    QSet<QString> m_wanted;
    QSet<QString> m_found;
    QSet<QString> m_projectKeys;
};

struct UnusedDataInput
{
    QString appData;
    QString cacheRoot;
    QStringList recentPaths;
    Project project;
    Project clipboard; // the copied clips, on one track
    QStringList extraNames; // file names and paths the editor holds outside the project
    HistoryCapture history;
    QDateTime sessionStart;
};

struct UnusedData
{
    QList<ProjectDataItem> items;
    // Why nothing can be told apart; `items` is empty then.
    QString blocked;
};

// Folders under projects/, and files in the derived-media folders, that no known project names. This
// is for a clean the user asked for, so it looks further than projectLiveness and gives up with a
// reason when any place that could name a file cannot be read.
UnusedData unusedProjectData(const UnusedDataInput &input);

// Every ProjectData folder of the storage table, <AppData>/projects first.
QStringList projectDataFolders(const QString &appData, const QString &cacheRoot);

} // namespace drift
