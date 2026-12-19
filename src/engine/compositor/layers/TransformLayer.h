#pragma once

#include "core/base/Time.h"

#include <QList>
#include <QMatrix4x4>
#include <QPolygonF>
#include <QSize>
#include <QTransform>

namespace drift {

struct Clip;
class Project;

// A transform clip's box as a parent: the matrix taking a point of the canvas its children are
// laid out on to where the layer puts it, in the same (render) pixels. The box's natural size is
// the canvas, so a full-canvas box is the identity; a tilted box is one flat card seen through
// the clip's own perspective. `opacity` receives the clip's opacity, fades and animation opacity.
// `projectSize` is the canvas in project pixels; the render canvas is that times `renderScale`.
// `world` receives the same placement in world space, before any eye looks at the card, so it also
// holds for points off the canvas plane.
QTransform transformLayerMatrix(const Clip &clip, TimeUs timelineUs, const QSize &projectSize,
                                double renderScale, double *opacity = nullptr, QMatrix4x4 *world = nullptr);

struct TransformParent
{
    QTransform matrix;       // outermost layer applied last
    double opacity = 1.0;    // product over every covering layer
    bool hasParent = false;  // false when the matrix is the identity, so nothing changes

    // For children with depth of their own (models, world-space procedural clips), which `matrix`
    // would squash onto the card. Set when any covering layer is a 3D layer; otherwise `matrix`
    // lifted by worldParentFromAffine says the same thing.
    bool in3d = false;
    QMatrix4x4 world;   // the child's world through every layer, for a shared viewpoint
    // The child's world -> homogeneous canvas px when there is no shared viewpoint: seen through
    // the innermost 3D layer's own eye, then carried as a picture by the layers outside it. On the
    // canvas plane it agrees with `matrix`.
    QMatrix4x4 eyeView;
};

// Per track of `project.tracks()`, what the transform layers over it do at `timelineUs`. Empty
// when the project has no transform layer, which callers take as "no parent anywhere". A hidden
// layer is bypassed; several transform clips live on one layer compose in list order.
QList<TransformParent> transformParentsAt(const Project &project, TimeUs timelineUs,
                                          double renderScale);

// A child's quad matrix (unit quad → homogeneous canvas pixels, see clipQuadToCanvas) carried
// through the parent `parent`. An affine parent passes the child's own depth through untouched;
// a projective one keeps both the child's near plane and the card's.
QMatrix4x4 parentedQuadToCanvas(const QTransform &parent, const QMatrix4x4 &quad);

// The unit quad's corners through `quad`, in canvas pixels (top-left, top-right, bottom-right,
// bottom-left); empty when any corner is at or behind the eye.
QPolygonF projectedQuad(const QMatrix4x4 &quad);

} // namespace drift
