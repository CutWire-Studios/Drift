#pragma once

#include <QMap>
#include <QStringList>
#include <QObject>
#include <QRect>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <vector>

// The on-disk shape of a workspace, in the preset files and in the saved list. Glaze reflects
// these structs, so the member names are the JSON keys.
struct WorkspacePanel
{
    QString type;
    std::optional<QString> tab;
};

struct WorkspaceNode
{
    std::optional<QString> split;
    std::optional<std::vector<WorkspaceNode>> children;
    std::optional<std::vector<double>> sizes;
    std::optional<std::vector<WorkspacePanel>> panels;
    std::optional<int> active;
};

struct WorkspaceWindow
{
    QString id;
    std::optional<QString> title;
    std::optional<WorkspaceNode> root;
    std::optional<std::vector<double>> geometry;
    std::optional<QString> screen;
    std::optional<bool> fullscreen;
};

struct Workspace
{
    QString id;
    QString name;
    bool builtin = false;
    std::optional<bool> modified;
    std::optional<int> order;
    std::optional<QString> portraitAlternative;
    std::vector<WorkspaceWindow> windows;
};

// Panel arrangements the desktop editor can switch between: a split tree per window
// whose leaves hold panel types. Built-in presets ship in qrc and are never edited in
// place — a customised preset is stored as an override sharing its id, so "reset" is
// just deleting the override.
//
// App-wide (QSettings) for the same reason as LayoutStore: a layout belongs to the
// displays the user is at, not to the project.
class WorkspaceStore : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList workspaces READ workspaces NOTIFY workspacesChanged FINAL)
    Q_PROPERTY(QString activeId READ activeId WRITE setActiveId NOTIFY activeIdChanged FINAL)
    Q_PROPERTY(QVariantList panelTypes READ panelTypes CONSTANT FINAL)

public:
    explicit WorkspaceStore(QObject *parent = nullptr);

    QVariantList workspaces() const;
    QString activeId() const { return m_activeId; }
    void setActiveId(const QString &id);
    QVariantList panelTypes() const;

    Q_INVOKABLE QVariantMap workspace(const QString &id) const;
    Q_INVOKABLE QString workspaceWithPanel(const QString &type) const;
    Q_INVOKABLE QString validate(const QVariantMap &ws) const;
    Q_INVOKABLE QString saveWorkspace(const QVariantMap &ws);
    Q_INVOKABLE QString duplicate(const QString &id);
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void resetPreset(const QString &id);
    Q_INVOKABLE void rename(const QString &id, const QString &name);

    // Live write-backs while a handle is dragged or a window is moved. They persist
    // without notifying, because the layout on screen already matches and rebuilding
    // it would tear the panels down mid-drag.
    Q_INVOKABLE void setSizes(const QString &id, const QString &windowId,
                              const QVariantList &nodePath, const QVariantList &sizes);
    Q_INVOKABLE void setWindowGeometry(const QString &id, const QString &windowId,
                                       const QRect &geometry, const QString &screenName);

signals:
    void workspacesChanged();
    void activeIdChanged();
    // The active workspace's structure changed, so the host has to rebuild. Not emitted
    // for size or geometry write-backs.
    void activeWorkspaceEdited();

private:
    bool exists(const QString &id) const;
    int userIndex(const QString &id) const;
    const Workspace *effective(const QString &id) const;
    QString newId() const;
    void store(const Workspace &ws);
    void persist() const;
    void loadPresets();
    void loadUser();
    void migrateOldFractions();
    void migrateCutTrim();
    void migrateSourceLabBin();
    void migrateSceneGraph();
    void fixActive();
    bool editQuietly(const QString &id, const std::function<bool(Workspace &)> &edit);

    QMap<QString, Workspace> m_presets;
    QStringList m_presetOrder;
    std::vector<Workspace> m_user;
    QString m_activeId;
};
