#pragma once

#include "engine/procedural/ProceduralScene.h"

#include <QList>
#include <QMatrix4x4>
#include <QSizeF>
#include <QVector3D>

#include <array>
#include <span>
#include <string>

// Finds what a scene graph node made in an evaluated scene, from the traces of its entries. For the
// editor's highlight and gizmo only.
namespace drift {

// Where a node with a matrix (Transform) stands: script space = parent * own * what the node was given.
struct ProceduralNodePlacement
{
    bool found = false;
    QMatrix4x4 parent; // everything after the node, the graph's origin at the canvas centre included
    QMatrix4x4 own;
    bool severalCopies = false; // it reaches the output in more than one place; this is the first
};
ProceduralNodePlacement proceduralNodePlacement(const ProceduralScene &scene, const std::string &node,
                                                const QSizeF &canvas);

// The bounds of one entry's mesh with its instances, in the space `toScript` maps to script space.
struct ProceduralNodeBox
{
    QMatrix4x4 toScript;
    QVector3D min;
    QVector3D max;
};
// One for each entry that went through one of the nodes.
QList<ProceduralNodeBox> proceduralNodeBoxes(const ProceduralScene &scene, std::span<const std::string> nodes);

} // namespace drift
