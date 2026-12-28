#include "engine/packages/procedurals/ProceduralRig.h"

#include "engine/render3d/models/ModelAnimation.h"
#include "engine/render3d/models/ModelAsset.h"

#include <QHash>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace drift {
namespace {

// A palette row on the scene's axes. Row-major.
struct Row
{
    float m[12];
    float normal[9];
    bool mirrors = false;
};

struct Influence
{
    std::array<std::uint16_t, 4> row{};
    std::array<float, 4> weight{}; // heaviest first, adding up to one
};

struct PartVertices
{
    std::vector<float> position; // node-local or bind space, as in the file
    std::vector<float> normal;
    std::vector<Influence> influences;
    bool hasNormals = true;
};

struct Rig : ProceduralModelRig
{
    std::unique_ptr<ProceduralPose> restPose() const override;

    ModelRig model; // without its geometry
    std::vector<PartVertices> vertices; // parallel to `parts`
    std::vector<bool> restMirrors; // per palette row, as the parts' triangles are wound
};

// The inverse transpose, up to a positive factor. Returns whether `m` mirrors.
bool normalMatrix(const float *m, float *out)
{
    const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    out[0] = e * i - f * h;
    out[1] = f * g - d * i;
    out[2] = d * h - e * g;
    out[3] = c * h - b * i;
    out[4] = a * i - c * g;
    out[5] = b * g - a * h;
    out[6] = b * f - c * e;
    out[7] = c * d - a * f;
    out[8] = a * e - b * d;
    if (a * out[0] + b * out[1] + c * out[2] >= 0.f)
        return false;
    for (int k = 0; k < 9; ++k)
        out[k] = -out[k];
    return true;
}

// glTF has +Y up and +Z towards the viewer, the scene the opposite of both.
std::vector<Row> sceneRows(const QVector<QMatrix4x4> &palette)
{
    std::vector<Row> rows(std::size_t(palette.size()));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const QMatrix4x4 &m = palette[qsizetype(i)];
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c)
                rows[i].m[r * 4 + c] = r == 0 ? m(r, c) : -m(r, c);
        rows[i].mirrors = normalMatrix(rows[i].m, rows[i].normal);
    }
    return rows;
}

void skin(const PartVertices &part, const std::vector<Row> &rows, ProceduralMesh &mesh)
{
    const std::size_t count = part.influences.size();
    mesh.position.resize(count * 3);
    mesh.normal.resize(count * 3);
    for (std::size_t v = 0; v < count; ++v) {
        const Influence &influence = part.influences[v];
        const float *m = rows[influence.row[0]].m;
        const float *n = rows[influence.row[0]].normal;
        float blended[12];
        float blendedNormal[9];
        if (influence.weight[1] > 0.f) {
            for (int k = 0; k < 12; ++k)
                blended[k] = influence.weight[0] * m[k];
            for (std::size_t j = 1; j < 4 && influence.weight[j] > 0.f; ++j) {
                const float *other = rows[influence.row[j]].m;
                for (int k = 0; k < 12; ++k)
                    blended[k] += influence.weight[j] * other[k];
            }
            normalMatrix(blended, blendedNormal);
            m = blended;
            n = blendedNormal;
        }
        const float *p = &part.position[v * 3];
        float *outPosition = &mesh.position[v * 3];
        for (int r = 0; r < 3; ++r)
            outPosition[r] = m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3];
        if (!part.hasNormals) {
            mesh.normal[v * 3 + 2] = -1.f; // normalsFromFaces keeps it where there is no face to tell
            continue;
        }
        const float *q = &part.normal[v * 3];
        const float x = n[0] * q[0] + n[1] * q[1] + n[2] * q[2];
        const float y = n[3] * q[0] + n[4] * q[1] + n[5] * q[2];
        const float z = n[6] * q[0] + n[7] * q[1] + n[8] * q[2];
        const float length = std::sqrt(x * x + y * y + z * z);
        const float scale = length > 0.f ? 1.f / length : 0.f;
        float *outNormal = &mesh.normal[v * 3];
        outNormal[0] = x * scale;
        outNormal[1] = y * scale;
        outNormal[2] = z * scale;
    }
}

// Between a transform in the file's axes and the same one in the scene's; its own inverse.
QMatrix4x4 turned(const QMatrix4x4 &m)
{
    QMatrix4x4 out = m;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if ((r == 1 || r == 2) != (c == 1 || c == 2))
                out(r, c) = -m(r, c);
        }
    }
    return out;
}

QMatrix4x4 fromColumns(const float m[16])
{
    return QMatrix4x4(m).transposed(); // the constructor takes rows
}

class Pose : public ProceduralPose
{
public:
    explicit Pose(const Rig &rig)
        : m_rig(rig)
        , m_local(modelLocalPose(rig.model, -1, 0.0))
    {
    }

    void blendIn(std::size_t animation, double time, float amount) override
    {
        ModelLocalPose sampled = modelLocalPose(m_rig.model, int(animation), time);
        if (amount >= 1.f)
            m_local = std::move(sampled);
        else
            blendModelLocalPose(m_local, sampled, amount);
        changed();
    }

    void node(std::size_t index, float out[16]) override
    {
        const QMatrix4x4 m = turned(matrices()[qsizetype(index)]);
        std::copy_n(m.constData(), 16, out);
    }

    void local(std::size_t index, float out[16]) const override
    {
        const QMatrix4x4 m = turned(modelNodeMatrix(m_local[qsizetype(index)]));
        std::copy_n(m.constData(), 16, out);
    }

    void setLocal(std::size_t index, const float m[16]) override
    {
        setMatrix(index, turned(fromColumns(m)));
    }

    bool offsetInModel(std::size_t index, const float m[16]) override
    {
        const int parent = m_rig.model.nodes[qsizetype(index)].parent;
        QMatrix4x4 toModel;
        if (parent >= 0) {
            toModel = matrices()[parent];
        } else {
            toModel.scale(m_rig.model.restInvScale);
            toModel.translate(-m_rig.model.restCentre);
        }
        bool invertible = false;
        const QMatrix4x4 toParent = toModel.inverted(&invertible);
        if (!invertible)
            return false;
        const QMatrix4x4 node = matrices()[qsizetype(index)];
        const QVector3D pivot = node.column(3).toVector3D();
        QMatrix4x4 about;
        about.translate(pivot);
        about *= turned(fromColumns(m));
        about.translate(-pivot);
        setMatrix(index, toParent * about * node);
        return true;
    }

    std::shared_ptr<ProceduralMesh> mesh(std::size_t part) override
    {
        if (m_rows.empty()) {
            m_rows = sceneRows(modelPalette(m_rig.model, matrices()).palette);
            m_flipped.assign(m_rows.size(), false);
            m_anyFlipped = false;
            for (std::size_t i = 0; i < m_rows.size(); ++i) {
                m_flipped[i] = m_rows[i].mirrors != m_rig.restMirrors[i];
                m_anyFlipped = m_anyFlipped || m_flipped[i];
            }
        }
        const PartVertices &vertices = m_rig.vertices[part];
        const ProceduralMesh &rest = *m_rig.parts[part].mesh;
        auto mesh = std::make_shared<ProceduralMesh>();
        mesh->uv = rest.uv;
        mesh->indices = rest.indices;
        skin(vertices, m_rows, *mesh);
        if (m_anyFlipped) {
            for (std::size_t t = 0; t + 2 < mesh->indices.size(); t += 3) {
                if (m_flipped[vertices.influences[mesh->indices[t]].row[0]])
                    std::swap(mesh->indices[t + 1], mesh->indices[t + 2]);
            }
        }
        if (!vertices.hasNormals)
            normalsFromFaces(*mesh);
        return mesh;
    }

private:
    const QVector<QMatrix4x4> &matrices()
    {
        if (m_matrices.isEmpty())
            m_matrices = modelNodeMatrices(m_rig.model, m_local);
        return m_matrices;
    }

    void setMatrix(std::size_t index, const QMatrix4x4 &m)
    {
        ModelNodePose &node = m_local[qsizetype(index)];
        node.hasMatrix = true;
        node.matrix = m;
        changed();
    }

    void changed()
    {
        m_matrices.clear();
        m_rows.clear();
    }

    const Rig &m_rig;
    ModelLocalPose m_local;
    QVector<QMatrix4x4> m_matrices; // these are empty until asked for
    std::vector<Row> m_rows;
    std::vector<bool> m_flipped; // rows that mirror now and did not at rest, or the reverse
    bool m_anyFlipped = false;
};

std::unique_ptr<ProceduralPose> Rig::restPose() const
{
    return std::make_unique<Pose>(*this);
}

// The rig's primitives in the order of the asset's, or in their own when they do not pair up, which is so
// for a file without a default scene: the asset then has its meshes unplaced.
QList<ModelPrimitive> orderedPrimitives(const ModelAsset &asset)
{
    QList<ModelPrimitive> ordered;
    for (const ModelPrimitive &baked : asset.primitives) {
        const auto same = std::find_if(asset.rig->primitives.cbegin(), asset.rig->primitives.cend(), [&](const auto &p) {
            return p.sourceNode == baked.sourceNode && p.sourcePrimitive == baked.sourcePrimitive;
        });
        if (same == asset.rig->primitives.cend())
            return asset.rig->primitives;
        ModelPrimitive prim = *same;
        prim.hasNormals = baked.hasNormals;
        ordered.append(prim);
    }
    return ordered;
}

Influence influenceOf(const float *vertex)
{
    std::array<std::pair<float, std::uint16_t>, 4> joints;
    float sum = 0.f;
    for (std::size_t k = 0; k < 4; ++k) {
        joints[k] = {std::max(vertex[12 + k], 0.f), std::uint16_t(vertex[8 + k])};
        sum += joints[k].first;
    }
    if (sum <= 0.f) // every joint was out of range
        return {{joints[0].second}, {1.f}};
    std::stable_sort(joints.begin(), joints.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    Influence out;
    for (std::size_t k = 0; k < 4; ++k) {
        out.row[k] = joints[k].second;
        out.weight[k] = joints[k].first / sum;
    }
    return out;
}

} // namespace

void windToNormals(ProceduralMesh &mesh)
{
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const std::uint32_t corner[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
        const float *p0 = &mesh.position[corner[0] * 3];
        const float *p1 = &mesh.position[corner[1] * 3];
        const float *p2 = &mesh.position[corner[2] * 3];
        const float a[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const float b[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        float agreement = 0.f;
        for (const std::uint32_t i : corner) {
            for (int axis = 0; axis < 3; ++axis)
                agreement += n[axis] * mesh.normal[i * 3 + axis];
        }
        if (agreement < 0.f)
            std::swap(mesh.indices[t + 1], mesh.indices[t + 2]);
    }
}

void normalsFromFaces(ProceduralMesh &mesh)
{
    std::vector<float> sums(mesh.position.size(), 0.f);
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const std::uint32_t corner[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
        const float *p0 = &mesh.position[corner[0] * 3];
        const float *p1 = &mesh.position[corner[1] * 3];
        const float *p2 = &mesh.position[corner[2] * 3];
        const float a[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const float b[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        for (const std::uint32_t i : corner) {
            for (int axis = 0; axis < 3; ++axis)
                sums[i * 3 + axis] += n[axis];
        }
    }
    for (std::size_t i = 0; i + 2 < sums.size(); i += 3) {
        const float length = std::hypot(sums[i], sums[i + 1], sums[i + 2]);
        if (length <= 0.f)
            continue;
        for (std::size_t axis = 0; axis < 3; ++axis)
            mesh.normal[i + axis] = sums[i + axis] / length;
    }
}

std::shared_ptr<const ProceduralModelRig> makeProceduralRig(const ModelAsset &asset,
                                                            const std::vector<ProceduralModelPart> &materials)
{
    const ModelRig &source = *asset.rig;
    auto rig = std::make_shared<Rig>();
    rig->model = source;
    rig->model.vertices.clear();
    rig->model.indices.clear();
    rig->model.primitives.clear();
    rig->model.rowBounds.clear();
    rig->model.restCentre = {};
    rig->model.restInvScale = 1.f;

    // Every vertex counts, those no triangle uses included, as for the asset's own bounds.
    const QList<ModelPrimitive> primitives = orderedPrimitives(asset);
    const std::vector<Row> unscaled = sceneRows(evaluateModelPose(rig->model, -1, 0.0).palette);
    float low[3], high[3];
    std::fill_n(low, 3, std::numeric_limits<float>::infinity());
    std::fill_n(high, 3, -std::numeric_limits<float>::infinity());
    for (const ModelPrimitive &prim : primitives) {
        PartVertices all;
        all.hasNormals = false;
        for (int i = prim.firstVertex; i < prim.firstVertex + prim.vertexCount; ++i) {
            const float *v = source.vertices.constData() + qsizetype(i) * kRigVertStride;
            all.position.insert(all.position.end(), v, v + 3);
            all.influences.push_back(influenceOf(v));
        }
        ProceduralMesh posed;
        skin(all, unscaled, posed);
        for (std::size_t i = 0; i < posed.position.size(); ++i) {
            low[i % 3] = std::min(low[i % 3], posed.position[i]);
            high[i % 3] = std::max(high[i % 3], posed.position[i]);
        }
    }
    const float width = high[0] - low[0];
    const float largest = std::max({width, high[1] - low[1], high[2] - low[2], 1e-8f});
    // The rows are on the scene's axes, the centre on the file's.
    rig->model.restCentre = QVector3D(low[0] + high[0], -(low[1] + high[1]), -(low[2] + high[2])) * 0.5f;
    rig->model.restInvScale = 1.f / (width > 1e-6f ? width : largest);

    const std::vector<Row> rest = sceneRows(evaluateModelPose(rig->model, -1, 0.0).palette);
    for (const Row &row : rest)
        rig->restMirrors.push_back(row.mirrors);
    for (const ModelPrimitive &prim : primitives) {
        PartVertices vertices;
        vertices.hasNormals = prim.hasNormals;
        auto mesh = std::make_shared<ProceduralMesh>();
        QHash<std::uint32_t, std::uint32_t> remap;
        const int end = prim.firstIndex + prim.indexCount - prim.indexCount % 3;
        for (int i = prim.firstIndex; i < end; ++i) {
            const std::uint32_t index = source.indices.at(i);
            auto it = remap.constFind(index);
            if (it == remap.cend()) {
                const float *v = source.vertices.constData() + qsizetype(index) * kRigVertStride;
                it = remap.insert(index, std::uint32_t(vertices.influences.size()));
                vertices.position.insert(vertices.position.end(), v, v + 3);
                vertices.normal.insert(vertices.normal.end(), v + 3, v + 6);
                vertices.influences.push_back(influenceOf(v));
                mesh->uv.insert(mesh->uv.end(), {v[6], v[7]});
            }
            mesh->indices.push_back(*it);
        }
        skin(vertices, rest, *mesh);
        if (prim.hasNormals)
            windToNormals(*mesh);
        else
            normalsFromFaces(*mesh);
        rig->bytes += mesh->byteSize() + vertices.position.capacity() * 2 * sizeof(float)
                      + vertices.influences.capacity() * sizeof(Influence);

        ProceduralModelPart part = materials.at(std::size_t(prim.material));
        part.mesh = std::move(mesh);
        rig->parts.push_back(std::move(part));
        rig->vertices.push_back(std::move(vertices));
    }

    for (const ModelNode &node : source.nodes)
        rig->nodes.push_back(node.name.toStdString());
    rig->bytes += std::size_t(source.nodes.size()) * sizeof(ModelNode);
    for (const ModelAnimation &animation : source.animations) {
        ProceduralModelAnimation out;
        out.name = animation.name.toStdString();
        out.duration = animation.durationSec;
        out.morphs = std::any_of(animation.channels.cbegin(), animation.channels.cend(),
                                 [](const auto &c) { return c.path == ModelAnimChannel::Path::Weights; });
        rig->animations.push_back(std::move(out));
        for (const ModelAnimSampler &sampler : animation.samplers)
            rig->bytes += std::size_t(sampler.times.size() + sampler.values.size()) * sizeof(float);
    }
    return rig;
}

} // namespace drift
