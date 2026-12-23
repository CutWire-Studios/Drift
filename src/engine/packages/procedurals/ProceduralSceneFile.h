#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QString>

#include <optional>

// scene.json: the node graph a package's main.lua and manifest parameters are generated from. What is in
// it belongs to the scene graph; a package only has to keep the file, and tell whether the graph still
// describes the script: its "lua.sha256" is the hash of the main.lua it was last written with.
namespace ProceduralSceneFile {

inline constexpr qint64 kMaxBytes = 1024 * 1024;

QString fileName(); // "scene.json"

enum class State {
    Script,         // no scene.json
    Graph,          // the graph made main.lua, so only the graph may change it
    ChangedOutside, // main.lua is not what the graph made, or scene.json cannot be read: treat it as a script
};

State state(const QString &packageDir);
QString stateName(State state); // "script", "graph" or "changed_outside"

// SHA-256 in hex with CRLF read as LF, so that a git checkout on Windows is not an edit.
QString luaHash(const QByteArray &lua);

// Saves an edit of the graph: scene.json, then procedural.json, then main.lua, each replaced as a whole.
// Leave out what has not changed. `scene` has to carry the hash of the script the package ends up with.
//
// A crash part way leaves ChangedOutside, never a graph beside a script or manifest it did not make. An
// error puts the files already replaced back.
//
// A package allowed to run on this device (ProceduralTrust) stays so; one that is not does not become so.
//
// Refuses a package that is ChangedOutside, whose script would be lost, unless `restore` is set.
[[nodiscard]] Expected<> write(const QString &packageDir, const QByteArray &scene,
                               const std::optional<QByteArray> &manifest, const std::optional<QByteArray> &lua,
                               bool restore = false);

} // namespace ProceduralSceneFile
