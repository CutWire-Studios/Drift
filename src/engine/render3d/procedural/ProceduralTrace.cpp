#include "engine/render3d/procedural/ProceduralTrace.h"

#include <algorithm>

namespace drift {

namespace {

// Scenes are column-major; this constructor reads rows.
QMatrix4x4 matrixOf(const float *columns)
{
    return QMatrix4x4(columns).transposed();
}

} // namespace

ProceduralNodePlacement proceduralNodePlacement(const ProceduralScene &scene, const std::string &node,
                                                const QSizeF &canvas)
{
    ProceduralNodePlacement out;
    for (const ProceduralMeshEntry &entry : scene.meshes) {
        // The Output block's own offset, which is no node's (SceneEmit's `draw`).
        QMatrix4x4 parent;
        parent.translate(float(canvas.width() * 0.5), float(canvas.height() * 0.5));
        for (const ProceduralTraceStep &step : entry.trace) {
            if (step.node != node) {
                if (step.hasMatrix)
                    parent *= matrixOf(step.matrix.data());
                continue;
            }
            if (!step.hasMatrix)
                break;
            if (!out.found) {
                out.found = true;
                out.parent = parent;
                out.own = matrixOf(step.matrix.data());
            } else if (parent != out.parent) {
                out.severalCopies = true;
                return out;
            }
            break;
        }
    }
    return out;
}

QList<ProceduralNodeBox> proceduralNodeBoxes(const ProceduralScene &scene, std::span<const std::string> nodes)
{
    QList<ProceduralNodeBox> out;
    for (const ProceduralMeshEntry &entry : scene.meshes) {
        const bool made = std::any_of(entry.trace.begin(), entry.trace.end(), [&](const ProceduralTraceStep &step) {
            return std::find(nodes.begin(), nodes.end(), step.node) != nodes.end();
        });
        std::array<float, 3> lo;
        std::array<float, 3> hi;
        if (!made || !entry.mesh || !entry.mesh->bounds(lo, hi))
            continue;
        ProceduralNodeBox box{matrixOf(entry.transform.data()), {lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}};
        const std::size_t instances = entry.mesh->instanceCount();
        for (std::size_t i = 0; i < instances; ++i) {
            const QMatrix4x4 instance = matrixOf(&entry.mesh->instances[i * 16]);
            for (int corner = 0; corner < 8; ++corner) {
                const QVector3D p = instance.map(QVector3D((corner & 1) ? hi[0] : lo[0], (corner & 2) ? hi[1] : lo[1],
                                                           (corner & 4) ? hi[2] : lo[2]));
                if (i == 0 && corner == 0)
                    box.min = box.max = p;
                for (int axis = 0; axis < 3; ++axis) {
                    box.min[axis] = std::min(box.min[axis], p[axis]);
                    box.max[axis] = std::max(box.max[axis], p[axis]);
                }
            }
        }
        out.append(box);
    }
    return out;
}

} // namespace drift
