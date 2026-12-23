#pragma once

#include "engine/render3d/models/ModelAsset.h"

#include <QMatrix4x4>
#include <QVector>

#include <array>
#include <cstdint>

// Pure CPU animation for a ModelRig: sample the file's channels at a time, walk the node tree,
// and produce the palette the skinning shader reads. No GL, so it runs on the compositor worker
// and is unit-testable.

namespace drift {

struct ModelPose
{
    QVector<QMatrix4x4> palette; // rig.paletteSize rows, rest normalisation already applied
};

// Value of one sampler at `tSec`, clamped to the sampler's own range. `out` takes
// sampler.components floats. Quaternions come out normalised.
void sampleModelAnimSampler(const ModelAnimSampler &sampler, double tSec, float *out);

// Pose for animation `animIndex` at `tSec`; a negative or out-of-range index is the rest pose.
ModelPose evaluateModelPose(const ModelRig &rig, int animIndex, double tSec);

// ModelRig::rowBounds for the rig's vertices.
QVector<ModelRowBounds> modelRowBounds(const ModelRig &rig);

// A box around every vertex of the rig as `palette` poses it, in the space the palette's rows lead to,
// min then max. Loose where a vertex blends rows, never too small: a blend lies between the places its
// rows put it. False when there is nothing, or nothing finite, to bound.
bool posedModelBounds(const ModelRig &rig, const QVector<QMatrix4x4> &palette, std::array<float, 6> *bounds);

// Length of animation `animIndex` in microseconds, 0 when the asset has none at that index.
int64_t modelAnimationDurationUs(const ModelAsset &asset, int animIndex);

} // namespace drift
