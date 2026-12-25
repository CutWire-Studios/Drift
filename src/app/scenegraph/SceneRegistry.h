#pragma once

#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneNodeDef.h"

#include <optional>

namespace drift::scenegraph {

// Defaults are left out of scene.json, so they are frozen: a different default needs a new node type.
const QList<NodeDef> &allNodeDefs();
const NodeDef *nodeDef(const QString &type);

// The sockets of this node: a Script node has its own, and the defaults of a PBR node come from its
// preset. Empty for an unknown type.
QList<SocketDef> nodeInputs(const SceneNode &node);
QList<SocketDef> nodeOutputs(const SceneNode &node);
std::optional<SocketDef> nodeInput(const SceneNode &node, const QString &id);
std::optional<SocketDef> nodeOutput(const SceneNode &node, const QString &id);

// False for an input the node's options make meaningless, such as the octaves of simplex noise.
bool inputUsed(const SceneNode &node, const QString &input);

QVariant optionValue(const SceneNode &node, const QString &id);

QString socketTypeName(SocketType type);
std::optional<SocketType> socketTypeFromName(const QString &name);
bool socketsConnect(SocketType from, SocketType to);

// `value` in the form SocketDef describes. On failure returns nothing and says why in `error`.
std::optional<QVariant> readSocketValue(const SocketDef &socket, const QVariant &value, QString *error = nullptr);
// The value the node uses when nothing is connected, without a value that does not fit the socket.
QVariant inputValue(const SceneNode &node, const SocketDef &socket);

// False when the option's value does not fit it. Names of package files are not looked up.
bool checkOption(const OptionDef &option, const QVariant &value, QString *error = nullptr);

} // namespace drift::scenegraph
