#pragma once

#include "core/base/Json.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/project/GuideSet.h"
#include "core/project/ProjectJson.h"

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <vector>

// The v48 save-file root (docs/dev-notes-project-v48.md section 3). Only the .cpp that reads or
// writes a save file includes this, and it includes it before anything else that needs meta.
// The project and the guide sets are still raw generic values: the switch-over replaces
// ProjectDocValue with ProjectDoc and GuideSetValue with GuideSet once their meta exists.

namespace drift::json::wire {

using ProjectDocValue = drift::ProjectDoc;
using GuideSetValue = drift::GuideSet;

struct RecoveryMeta
{
    QString originalPath;
    QString projectName;
    QString savedAt;
    // Where the session kept its procedural packages; the snapshot holds the document alone.
    std::optional<QString> packagesDir;
};

struct UndoHistorySettings
{
    std::optional<bool> persist;
    std::optional<int> steps;
};

struct GuidesDoc
{
    QStringList active;
    bool enabled = false;
    std::vector<GuideSetValue> sets;
};

struct SessionDoc
{
    bool allowClipOverlap = false;
    // The three optionals keep the open session's value when the file omits them (files from
    // before guides, the work-area loop or the media view mode were saved).
    std::optional<GuidesDoc> guides;
    std::optional<bool> loopWorkArea;
    std::optional<QString> mediaViewMode;
    int64_t playheadUs = 0;
    bool rippleEnabled = false;
    bool snapEnabled = true;
    std::optional<UndoHistorySettings> undoHistorySettings;
};

struct HistoryStep
{
    int after = 0;
    int before = 0;
    QString text;
};

struct HistoryDoc
{
    int index = 0;
    std::vector<ProjectDocValue> states;
    std::vector<HistoryStep> steps;
};

struct SaveFile
{
    int version = 0;
    ProjectDocValue project;
    std::optional<SessionDoc> session;
    std::optional<HistoryDoc> undoHistory;
    std::optional<RecoveryMeta> recovery;
};

} // namespace drift::json::wire

template <>
struct glz::meta<drift::json::wire::RecoveryMeta>
{
    using T = drift::json::wire::RecoveryMeta;
    static constexpr auto value =
        glz::object("originalPath", &T::originalPath, "packagesDir", &T::packagesDir, "projectName", &T::projectName, "savedAt", &T::savedAt);
};

template <>
struct glz::meta<drift::json::wire::UndoHistorySettings>
{
    using T = drift::json::wire::UndoHistorySettings;
    static constexpr auto value = glz::object("persist", &T::persist, "steps", &T::steps);
};

template <>
struct glz::meta<drift::json::wire::GuidesDoc>
{
    using T = drift::json::wire::GuidesDoc;
    static constexpr auto value = glz::object("active", &T::active, "enabled", &T::enabled, "sets", &T::sets);
};

template <>
struct glz::meta<drift::json::wire::SessionDoc>
{
    using T = drift::json::wire::SessionDoc;
    static constexpr auto value =
        glz::object("allowClipOverlap", &T::allowClipOverlap, "guides", &T::guides, "loopWorkArea", &T::loopWorkArea,
                    "mediaViewMode", &T::mediaViewMode, "playheadUs", &T::playheadUs, "rippleEnabled",
                    &T::rippleEnabled, "snapEnabled", &T::snapEnabled, "undoHistorySettings", &T::undoHistorySettings);
};

template <>
struct glz::meta<drift::json::wire::HistoryStep>
{
    using T = drift::json::wire::HistoryStep;
    static constexpr auto value = glz::object("after", &T::after, "before", &T::before, "text", &T::text);
};

template <>
struct glz::meta<drift::json::wire::HistoryDoc>
{
    using T = drift::json::wire::HistoryDoc;
    static constexpr auto value = glz::object("index", &T::index, "states", &T::states, "steps", &T::steps);
};

namespace drift {

struct SaveParts
{
    std::optional<json::wire::SessionDoc> session;
    std::optional<json::wire::HistoryDoc> history;
    std::optional<json::wire::RecoveryMeta> recovery;
};

struct LoadedSave
{
    Project project;
    std::optional<json::wire::SessionDoc> session;
    std::optional<StoredHistory> history;
    std::optional<json::wire::RecoveryMeta> recovery;
};

// Steps 1-6 of the load pipeline. A flat project document (version and tracks at the root) is
// accepted too: older than the current format is migrated, a current one is wrapped.
[[nodiscard]] Expected<LoadedSave> readProjectFile(QByteArrayView bytes);
// A project-only file (farm task, snapshot, interchange) passes an empty SaveParts.
[[nodiscard]] QByteArray writeProjectFile(const Project &project, const SaveParts &parts, bool pretty);

// Undo states for a save. `before` and `after` are the indexes historyToJson assigned.
[[nodiscard]] std::optional<json::wire::HistoryDoc> historyDocForSave(const HistoryCapture &capture);

} // namespace drift

// "__recovery" sorts before the other keys, as QJsonObject wrote it.
template <>
struct glz::meta<drift::json::wire::SaveFile>
{
    using T = drift::json::wire::SaveFile;
    static constexpr auto value = glz::object("__recovery", &T::recovery, "project", &T::project, "session",
                                              &T::session, "undoHistory", &T::undoHistory, "version", &T::version);
};
