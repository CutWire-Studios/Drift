#pragma once

#include "core/base/Expected.h"

#include <QString>

#include <memory>
#include <optional>

class QLockFile;

// Where the open project keeps its procedural packages, and the catalog's view of it. A project
// folder holds them in <folder>/procedurals. Any other project, saved or not, holds them beside its
// other app-side media, in <AppData>/projects/<projectPathKey(id)>/media/procedurals: an unsaved
// project's first save keeps its id, so nothing has to move.
//
// GUI thread only.
class ProjectPackages
{
public:
    ProjectPackages();
    ~ProjectPackages();

    QString root() const { return m_root; }

    // The open project is a new one: its id is fresh, so nothing is on disk or locked yet.
    void openNew(const QString &id);
    // The open project is `id`, not a project folder. With a seed its packages are exactly the ones
    // in that folder (none when it does not exist); without, whatever its own folder holds.
    // `takeSeed` moves the seed instead of copying it.
    void open(const QString &id, const std::optional<QString> &seed = std::nullopt, bool takeSeed = false);
    // The open project is the folder project at `folder`.
    void openFolder(const QString &id, const QString &folder);
    // The open project is now saved elsewhere or under another id: copies its packages to where
    // they belong and continues there. The old folder keeps its copy. `folder` is empty for
    // anything but a project folder. On failure the packages stay where they were.
    [[nodiscard]] Expected<> relocate(const QString &id, const QString &folder);
    // The project took another id where it is (project.json edited on disk).
    void followId(const QString &id);

private:
    // The package folder of a project outside a folder project. Two running instances can have the
    // same project open; the second gets a folder of its own, or each would replace the other's.
    QString claim(const QString &id);
    void activate(const QString &id, const QString &root);

    QString m_id;
    QString m_root;
    QString m_claimedKey;
    QString m_claimedRoot;
    std::unique_ptr<QLockFile> m_lock;
};
