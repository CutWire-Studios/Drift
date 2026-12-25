#pragma once

#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneNodeDef.h"
#include "app/scenegraph/SceneOps.h"
#include "ui/nodes/NodeGraphController.h"

#include <QSet>

// Between a scene graph and the node editor. A list input (Merge.geometry, Output.light) is shown as
// the ports geometry#0, geometry#1, ... plus one empty one; the document has no such ids.
namespace drift::scenegraph {

struct PortRef
{
    QString socket;
    int index = -1; // place in a list input
};

PortRef parsePort(const QString &port);

// The canvas calls a number "float", which gives it the theme's colour and slider.
QString portType(SocketType type);
QString portTypeLabel(const QString &portType);
bool portsCompatible(const QString &outputType, const QString &inputType);

// A label or description of the registry in the user's language.
QString translated(const QString &english);

// Ids of nodes the Output does not depend on.
QSet<QString> unreachableNodes(const SceneDoc &doc);

QList<NodeItem> nodeItems(const SceneDoc &doc, const QList<NodeError> &errors);
QList<EdgeItem> edgeItems(const SceneDoc &doc);
QList<NodeGraphController::CatalogEntry> catalogEntries();

// "sphere", then "sphere2": the id applyOps() would choose, also counting `taken`.
QString freeNodeId(const SceneDoc &doc, const QString &type, const QSet<QString> &taken = {});

// Without the checks of applyOps() that cost more than a hover can afford. An exposed input is
// allowed, so that dropping on it says why not.
bool canWire(const SceneDoc &doc, const QString &fromNode, const QString &fromPort, const QString &toNode,
             const QString &toPort);
SceneOp connectOp(const QString &fromNode, const QString &fromPort, const QString &toNode, const QString &toPort);
// Empty when nothing goes into the port.
QList<SceneOp> disconnectOps(const SceneDoc &doc, const QString &node, const QString &port);
QList<SceneOp> removeOps(const SceneDoc &doc, const QStringList &nodes, bool force);

struct Copied
{
    QList<SceneNode> nodes;
    QList<SceneLink> links; // between the copied nodes
};
Copied copyNodes(const SceneDoc &doc, const QStringList &nodes);
// Adds the copied nodes with new ids, the first of them `dx`, `dy` from where it was.
QList<SceneOp> pasteOps(const SceneDoc &doc, const Copied &copied, double dx, double dy, QStringList *created);

// SceneOps has no reorder, so every entry is taken away and added again in the new order, in one batch.
// The keys stay, and with them the clips' values.
QList<SceneOp> reorderExposedOps(const SceneDoc &doc, const QString &key, int offset);

// The exposed entry of an input: the whole one, or of one component ("x", "y" or "z").
const ExposedInput *exposedEntry(const SceneDoc &doc, const QString &node, const QString &input,
                                 const QString &component = {});

} // namespace drift::scenegraph
