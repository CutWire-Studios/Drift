#pragma once

#include "core/project/folder/ProjectFolder.h"

// The project folder layout up to project format 57: a track is one file with its clips in it, and the
// big parts of a clip are in sidecars/<clipId>/. Frozen: only read, to convert such a folder on its next
// save. The layout in use is written and read by the parts code (parts/PartDocument.h).
namespace drift::projdir {

// Told by the "version" key of project.json, which the parts do not have.
bool isOldLayout(const FileMap &files);
// A file only the old layout has: timeline/tracks/x.json, sequences/s/tracks/x.json, sidecars/c/g.json.
bool isOldLayoutFile(const QString &path);
JoinResult joinOldLayout(const FileMap &files, const QString &rootDir);

} // namespace drift::projdir
