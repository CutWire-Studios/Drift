#pragma once

#include "engine/packages/looks/LookCatalog.h"
#include "core/storage/StorageManager.h"

#include <QStringList>

namespace drift {

struct LookImportResult
{
    QStringList importedIds;
    QStringList errors; // "<file>: <reason>"
};

// Callers reload the look catalog afterwards.
LookImportResult importCubeFiles(const QStringList &paths,
                                  const QString &destRoot = storage::dir(storage::Location::Looks));
bool removeUserLook(const QString &id, const QString &destRoot = storage::dir(storage::Location::Looks));
bool renameUserLook(const QString &id, const QString &name,
                    const QString &destRoot = storage::dir(storage::Location::Looks));

} // namespace drift
