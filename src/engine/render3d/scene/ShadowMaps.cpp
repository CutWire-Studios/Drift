#include "engine/render3d/scene/ShadowMaps.h"

#include "engine/procedural/ProceduralCamera.h"
#include "engine/render3d/procedural/GlProceduralTargets.h"

#include <QOpenGLShaderProgram>

#include <algorithm>
#include <cmath>
#include <limits>

namespace drift::gl {

QMatrix4x4 fromColumnMajor(const std::array<float, 16> &a)
{
    return QMatrix4x4(a.data()).transposed();
}

ShadowView shadowView(const ProceduralLight &light, const ShadowCasters &casters, int size, const QMatrix4x4 &model)
{
    QVector3D dir(light.dir[0], light.dir[1], light.dir[2]);
    dir = dir.isNull() ? QVector3D(0.f, 0.f, 1.f) : dir.normalized();
    // lookAt has no right vector for an up along the view.
    const std::array<float, 3> up = std::abs(dir.y()) > 0.99f ? std::array<float, 3>{0, 0, 1}
                                                              : std::array<float, 3>{0, -1, 0};
    const bool spot = light.type == ProceduralLight::Type::Spot;
    QMatrix4x4 view = fromColumnMajor(proceduralcam::lookAt({0, 0, 0}, {dir.x(), dir.y(), dir.z()}, up));
    if (spot)
        view.translate(-light.pos[0], -light.pos[1], -light.pos[2]);

    constexpr float kInf = std::numeric_limits<float>::infinity();
    QVector3D low(kInf, kInf, kInf);
    QVector3D high(-kInf, -kInf, -kInf);
    for (const ShadowCasterBounds &caster : casters) {
        const std::array<float, 6> &box = caster.bounds;
        const QMatrix4x4 toLight = view * caster.transform;
        for (size_t corner = 0; corner < 8; ++corner) {
            const QVector3D p = toLight.map(QVector3D(box[corner & 1 ? 3 : 0], box[corner & 2 ? 4 : 1],
                                                   box[corner & 4 ? 5 : 2]));
            for (int axis = 0; axis < 3; ++axis) {
                low[axis] = std::min(low[axis], p[axis]);
                high[axis] = std::max(high[axis], p[axis]);
            }
        }
    }

    ShadowView out;
    // Room for what vertex shaders displace.
    constexpr float kPadding = 0.1f;
    if (spot) {
        // Receivers past the far plane still compare as behind every caster.
        float farPlane = light.range > 0.f ? light.range : high.z() * (1.f + kPadding);
        if (!(farPlane > 1e-3f))
            farPlane = 1.f;
        // Halfway to the nearest caster, which leaves room for what vertex shaders displace. Depth crowds
        // towards the far plane: with a near plane right at the light, what is left to tell surfaces apart
        // there is less than Apple's software renderer is off by, and lit ones shadow themselves.
        const float nearPlane = std::clamp(low.z() * 0.5f, farPlane * 1e-3f, farPlane * 0.5f);
        const float fov = std::min(2.f * light.cone + 0.05f, 2.9f);
        const float width = 2.f * std::tan(fov * 0.5f);
        out.proj.scale(1.f, -1.f, 1.f);
        out.proj *= fromColumnMajor(proceduralcam::perspective(fov, 1.f, nearPlane, farPlane));
        out.texel = width / float(size);
        out.bias = light.shadow.bias * width * farPlane * nearPlane / (farPlane - nearPlane);
    } else {
        QVector3D centre;
        float extent = 1.f;
        if (light.shadow.hasBounds) {
            centre = view.map(QVector3D(light.shadow.center[0], light.shadow.center[1], light.shadow.center[2]));
            extent = light.shadow.extent;
            // The depth takes in the whole box however the light is turned (its half diagonal), and
            // every caster outside it that throws a shadow in.
            low.setZ(std::min(low.z(), centre.z() - 1.75f * extent));
            high.setZ(std::max(high.z(), centre.z() + 1.75f * extent));
        } else if (low.x() <= high.x()) {
            centre = (low + high) * 0.5f;
            const QVector3D span = high - low;
            const float widest = std::max({span.x(), span.y(), span.z(), 1e-2f});
            extent = std::max(span.x(), span.y()) * 0.5f + widest * kPadding;
            low.setZ(low.z() - widest * kPadding);
            high.setZ(high.z() + widest * kPadding);
            // In steps, or a scene that breathes would rescale the map, and its edges crawl, every frame.
            extent = std::exp2(std::ceil(std::log2(extent) * 4.f) / 4.f);
        } else {
            low.setZ(-1.f);
            high.setZ(1.f);
        }
        // Moving by whole texels keeps every texel over the same piece of the scene.
        const float texel = 2.f * extent / float(size);
        const float x = std::round(centre.x() / texel) * texel;
        const float y = std::round(centre.y() / texel) * texel;
        const float range = high.z() - low.z();
        QMatrix4x4 toMap;
        toMap.translate(-x, -y, -low.z());
        view = toMap * view;
        out.proj = QMatrix4x4(1.f / extent, 0.f, 0.f, 0.f,
                              0.f, -1.f / extent, 0.f, 0.f,
                              0.f, 0.f, 2.f / range, -1.f,
                              0.f, 0.f, 0.f, 1.f);
        out.texel = texel;
        out.bias = light.shadow.bias * 2.f * extent / range;
    }
    out.view = view * model.inverted();
    out.eye = model.map(view.inverted().map(QVector3D()));
    out.texel *= float(std::cbrt(std::abs(model.determinant())));
    return out;
}

QSize layOutShadowTiles(QVarLengthArray<QRect, kMaxShadowLights> &tiles, int maxSide, size_t maxBytes)
{
    QVarLengthArray<int, kMaxShadowLights> order;
    for (int i = 0; i < int(tiles.size()); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return tiles[a].width() > tiles[b].width(); });
    const auto sideAt = [&](qsizetype rank) { return rank < order.size() ? tiles[order[rank]].width() : 0; };
    const auto atlasSize = [&] { return QSize(sideAt(0) + sideAt(1), sideAt(0) + sideAt(2)); };

    const QSize wanted = atlasSize();
    const double bytes = 4.0 * wanted.width() * wanted.height();
    const double scale = std::min({1.0, double(maxSide) / std::max(wanted.width(), wanted.height()),
                                   std::sqrt(double(maxBytes) / bytes)});
    for (QRect &tile : tiles)
        tile.setSize(QSize(1, 1) * std::max(1, int(tile.width() * scale)));
    for (qsizetype rank = 0; rank < order.size(); ++rank)
        tiles[order[rank]].moveTo(rank % 2 ? sideAt(rank - 1) : 0, rank >= 2 ? sideAt(0) : 0);
    return atlasSize();
}

QMatrix4x4 shadowAtlasMatrix(const ShadowView &view, const QRect &tile, const QSize &atlas)
{
    const float w = float(atlas.width());
    const float h = float(atlas.height());
    const float side = float(tile.width());
    const float x = float(tile.x());
    const float y = float(tile.y());
    const QMatrix4x4 toAtlas(0.5f * side / w, 0.f, 0.f, (x + 0.5f * side) / w,
                             0.f, 0.5f * side / h, 0.f, (y + 0.5f * side) / h,
                             0.f, 0.f, 0.5f, 0.5f,
                             0.f, 0.f, 0.f, 1.f);
    return toAtlas * view.proj * view.view;
}

QVector4D shadowTileBounds(const QRect &tile, const QSize &atlas)
{
    const float w = float(atlas.width());
    const float h = float(atlas.height());
    const float side = float(tile.width());
    const float x = float(tile.x());
    const float y = float(tile.y());
    return QVector4D((x + 0.5f) / w, (y + 0.5f) / h, (x + side - 0.5f) / w, (y + side - 0.5f) / h);
}

ShadowMaps::ShadowMaps()
{
    for (int i = 0; i < kLights; ++i)
        lights[i].setX(-1.f);
}

void ShadowMaps::set(int light, int slot, const ShadowTile &tile, const QSize &atlasSize)
{
    matrices[slot] = shadowAtlasMatrix(tile.view, tile.rect, atlasSize);
    // Two texels is what a filtered 3x3 tap reaches sideways, so a surface clears itself at any slope.
    lights[light] = QVector4D(float(slot), tile.view.bias, 2.f * tile.view.texel, 0.f);
    lights[kLights + light] = shadowTileBounds(tile.rect, atlasSize);
}

void bindShadowMaps(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program,
                    const ShadowUniformNames &names, const ShadowMaps &maps, int unit)
{
    program->setUniformValueArray(names.matrices, maps.matrices, kMaxShadowLights);
    program->setUniformValueArray(names.lights, maps.lights, 2 * ShadowMaps::kLights);
    const int location = program->uniformLocation(names.map);
    if (location < 0)
        return;
    // First, since making the empty map binds it, and the unit left active holds the last sampler's texture.
    gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
    gl->glBindTexture(GL_TEXTURE_2D, maps.atlas ? maps.atlas->depthTexture : litShadowMap(rt, gl));
    gl->glUniform1i(location, unit);
    gl->glActiveTexture(GL_TEXTURE0);
}

void unbindShadowMaps(QOpenGLExtraFunctions *gl, int unit)
{
    gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE0);
}

ShadowStateGuard::ShadowStateGuard(QOpenGLExtraFunctions *g)
    : gl(g)
    , scissor(gl->glIsEnabled(GL_SCISSOR_TEST))
    , polygonOffset(gl->glIsEnabled(GL_POLYGON_OFFSET_FILL))
{
    gl->glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    gl->glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
    gl->glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &offsetFactor);
    gl->glGetFloatv(GL_POLYGON_OFFSET_UNITS, &offsetUnits);
    gl->glEnable(GL_SCISSOR_TEST);
    gl->glEnable(GL_POLYGON_OFFSET_FILL);
    gl->glPolygonOffset(1.5f, 2.f);
    gl->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
}

ShadowStateGuard::~ShadowStateGuard()
{
    if (!scissor)
        gl->glDisable(GL_SCISSOR_TEST);
    if (!polygonOffset)
        gl->glDisable(GL_POLYGON_OFFSET_FILL);
    gl->glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    gl->glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
    gl->glPolygonOffset(offsetFactor, offsetUnits);
}

} // namespace drift::gl
