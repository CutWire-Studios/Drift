#pragma once

#include "core/base/Expected.h"
#include "core/project/SaveFileJson.h"
#include "core/project/parts/PartDocument.h"

#include <QStringList>

// A project as the parts of a save (docs/save-format.md), without the container around them. Any thread.
namespace drift::parts {

struct LoadedParts
{
    Project project;
    std::optional<json::wire::SessionDoc> session;
    std::optional<StoredHistory> history;
    std::optional<json::wire::RecoveryMeta> recovery;
    LoadReport report;
    // Hand to writeParts when saving this project again.
    PreservedParts preserved;
};

struct WriteOptions
{
    bool includeHistory = true;
    // Folder form (ProjectFolder.h): `$schema` references, clips sorted by start, no session, history or
    // recovery parts, and media paths relative to `rootDir`.
    bool forFolder = false;
    QString rootDir;
    const PreservedParts *preserved = nullptr;
    const PartTable *table = nullptr; // for tests of version changes
};

struct ReadOptions
{
    // The second copies, by the same paths as the parts (without "mirror/").
    PartSet mirror;
    // Parts the container could not deliver sound, or at all. Any part of these the mirror has counts as
    // repaired, the others as lost.
    QStringList damaged;
    // From the manifest, for a project.json that is lost.
    QString projectName;
    QString projectId;
    // Folder form: relative media paths are relative to it.
    QString rootDir;
    const PartTable *table = nullptr; // for tests of version changes
};

PartSet writeParts(const Project &project, const drift::SaveParts &save, const WriteOptions &options = {});

// Fails only when the project was saved by a newer Drift that this one cannot stand in for, or when no
// track could be read. Everything else that is wrong is in the report.
[[nodiscard]] Expected<LoadedParts> readParts(const PartSet &parts, const ReadOptions &options = {});

} // namespace drift::parts
