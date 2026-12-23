#pragma once

#include <QString>
#include <QStringList>

// The 3D scene code this device may run although it came with a project: content hashes
// (ProceduralPackage::contentHash) the user accepted, or wrote here. Kept in <AppData>, never in a
// project, so a project cannot vouch for itself. Safe from any thread.
namespace ProceduralTrust {

QString storePath();
bool isTrusted(const QString &contentHash);
void trust(const QStringList &contentHashes);

} // namespace ProceduralTrust
