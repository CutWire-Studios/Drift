#pragma once

#include "core/base/Json.h"
#include "core/project/sources/Model3dSource.h"

#include <QHash>
#include <QList>
#include <QString>

namespace drift {

// Old keys that are only inputs to a struct migration and have no format-49 field.
// Keyed by clip id; migrateToV49 mints an id first when the clip has none.
struct LegacyCarry
{
    QHash<QString, QString> stabilizePathByClipId;
    QHash<QString, Model3dSource::LegacyPose> poseByClipId;
};

// One undo state, parallel to undoHistory.states after migrateToV49. `version` is the
// state's own version (the file's, when the state did not carry one).
struct MigratedState
{
    int version = 1;
    LegacyCarry carry;
};

// Rewrites a save older than format 49 into {version, project, session?, undoHistory?, __recovery?}.
// `version` is the file's, already defaulted to 1. Slice functions do the per-object rewrites.
void migrateToV49(json::Generic &root, int version, LegacyCarry &carry, QList<MigratedState> &states);

} // namespace drift
