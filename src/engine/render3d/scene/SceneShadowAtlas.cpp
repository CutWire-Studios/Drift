#include "engine/render3d/scene/SceneShadowAtlas.h"

#include "engine/gpu/GlRuntime.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/procedural/GlProceduralRenderer.h"
#include "engine/render3d/procedural/GlProceduralTargets.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/scene/SceneLights.h"

#include <algorithm>
#include <cmath>

namespace drift::gl {

static_assert(kMaxSceneShadows <= kMaxShadowLights && kMaxSceneLights <= ShadowMaps::kLights);

namespace {

// `light` as the map of a script's light is fitted. `middle` is somewhere amid the casters.
ProceduralLight shadowLight(const SceneLight &light, const QVector3D &middle)
{
    ProceduralLight out;
    out.type = light.type == LightType::Spot ? ProceduralLight::Type::Spot : ProceduralLight::Type::Directional;
    out.pos = {light.pos.x(), light.pos.y(), light.pos.z()};
    out.dir = {light.dir.x(), light.dir.y(), light.dir.z()};
    out.range = light.range;
    out.cone = std::acos(std::clamp(light.cosOuter, -1.f, 1.f));
    if (light.type == LightType::Directional && light.shadowArea > 0.f) {
        // Across the light the area lies around its axis, where it stands and aims; along it, at the casters.
        const QVector3D centre = light.pos + light.dir * QVector3D::dotProduct(middle - light.pos, light.dir);
        out.shadow.hasBounds = true;
        out.shadow.center = {centre.x(), centre.y(), centre.z()};
        out.shadow.extent = light.shadowArea * 0.5f;
    }
    return out;
}

QVector3D middleOf(const ShadowCasters &casters)
{
    QVector3D sum;
    for (const ShadowCasterBounds &caster : casters) {
        const std::array<float, 6> &b = caster.bounds;
        sum += caster.transform.map(QVector3D(b[0] + b[3], b[1] + b[4], b[2] + b[5]) * 0.5f);
    }
    return casters.isEmpty() ? sum : sum / float(casters.size());
}

} // namespace

const ShadowMaps &SceneShadowAtlas::frame(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    if (!m_holdsFrame)
        draw(rt, gl, {});
    m_holdsFrame = true;
    return m_maps;
}

const ShadowMaps &SceneShadowAtlas::withSample(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &own,
                                               const ProceduralRequest &sample, const QMatrix4x4 &toLights)
{
    const auto isOwn = [&own](const ShadowCaster &caster) { return caster.scene.get() == &own; };
    if (std::none_of(m_lights.casters.begin(), m_lights.casters.end(), isOwn))
        return frame(rt, gl);
    draw(rt, gl, {&own, &sample, toLights});
    m_holdsFrame = false;
    return m_maps;
}

void SceneShadowAtlas::release(quint64 draws)
{
    if (!m_maps.atlas)
        return;
    m_maps.atlas->lastUsed = draws;
    releaseProceduralTarget(m_maps.atlas);
    m_maps.atlas = nullptr;
}

void SceneShadowAtlas::draw(GlRuntime &rt, QOpenGLExtraFunctions *gl, const Sample &sample)
{
    ProceduralTargetGpu *const atlas = m_maps.atlas; // kept from one draw to the next
    m_maps = {};
    m_maps.atlas = atlas;

    // A light faded out keeps its slot but has nothing to block.
    QVarLengthArray<int, kMaxShadowLights> lights;
    for (int i = 0; i < int(m_lights.lights.size()); ++i) {
        if (m_lights.lights[i].shadowSlot >= 0 && !m_lights.lights[i].color.isNull())
            lights.append(i);
    }
    if (lights.isEmpty() || m_refused)
        return;

    ShadowCasters bounds;
    QVarLengthArray<ShadowCaster, 16> casters;
    for (ShadowCaster caster : m_lights.casters) {
        const bool sampled = sample.own && caster.scene.get() == sample.own;
        if (sampled) {
            caster.scene = std::shared_ptr<const ProceduralRequest>(caster.scene, sample.request);
            caster.toLights = sample.toLights;
        }
        bool invertible = false;
        caster.toLights.inverted(&invertible);
        if (!invertible)
            continue;
        const qsizetype before = bounds.size();
        if (caster.scene) {
            addProceduralCasters(rt, gl, *caster.scene, caster.toLights, &bounds);
        } else {
            ShadowCasterBounds box;
            if (model3d::modelDrawBounds(*caster.model, &box.bounds)) {
                box.transform = caster.toLights * model3d::modelDrawWorld(*caster.model, caster.model->canvas);
                bounds.append(box);
            }
        }
        if (bounds.size() > before)
            casters.append(caster);
    }
    if (casters.isEmpty())
        return;

    if (!m_maps.atlas) {
        size_t taken = 0;
        for (const ProceduralTargetGpu &target : rt.procedurals.targets)
            taken += target.inUse ? target.bytes : 0;
        m_tiles.clear();
        for (qsizetype i = 0; i < lights.size(); ++i)
            m_tiles.append(QRect(0, 0, kSceneShadowTile, kSceneShadowTile));
        if (!rt.sceneShadows->refuseAtlasForTest)
            m_maps.atlas = acquireShadowAtlas(rt, gl, m_tiles, taken);
        if (!m_maps.atlas) {
            // Out of memory, most likely. Nobody after this may take the error for its own.
            for (int i = 0; i < 8 && gl->glGetError() != GL_NO_ERROR; ++i) { }
            m_refused = true;
            m_warning = "this GPU has no room for the shadows of the scene lights, so they shine through everything";
            return;
        }
    }

    const QSize size(m_maps.atlas->width, m_maps.atlas->height);
    const QVector3D middle = middleOf(bounds);
    QVarLengthArray<ShadowTile, kMaxShadowLights> tiles;
    for (qsizetype slot = 0; slot < lights.size(); ++slot) {
        const ProceduralLight light = shadowLight(m_lights.lights[lights[slot]], middle);
        tiles.append({shadowView(light, bounds, m_tiles[slot].width(), QMatrix4x4()), m_tiles[slot]});
        m_maps.set(lights[slot], int(slot), tiles.last(), size);
    }

    GlStateGuard stateGuard(gl);
    ShadowStateGuard shadowGuard(gl);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, m_maps.atlas->fbo);
    gl->glScissor(0, 0, size.width(), size.height());
    gl->glDepthMask(GL_TRUE);
    gl->glClear(GL_DEPTH_BUFFER_BIT);
    ++rt.sceneShadows->atlasDraws;
    // Casters outside, lights inside: the GPU holds few models at once.
    for (const ShadowCaster &caster : casters) {
        if (caster.scene) {
            const TimeUs frameTimeUs = sample.own && caster.scene.get() == sample.request ? sample.own->sourceTimeUs
                                                                                          : caster.scene->sourceTimeUs;
            drawProceduralDepth(rt, gl, *caster.scene, frameTimeUs, caster.globalAudio,
                                {&m_lights, caster.toLights, SceneLighting::Add}, m_maps.atlas->fbo, tiles);
        } else if (!drawModelDepth(rt, gl, *caster.model, caster.model->canvas.toSize(), caster.toLights,
                                   m_maps.atlas->fbo, tiles)) {
            m_warning = "models and 3D text throw no shadow: their depth shader does not compile on this GPU";
        }
        rt.sceneShadows->casterDraws += quint64(tiles.size());
    }
    QOpenGLFramebufferObject::bindDefault();
}

SceneShadowComposite::SceneShadowComposite(GlRuntime &rt, QOpenGLExtraFunctions *gl)
    : m_rt(rt)
    , m_gl(gl)
    , m_store(rt.sceneShadows ? *rt.sceneShadows : *(rt.sceneShadows = std::make_shared<SceneShadowStore>()))
{
    ++m_store.depth;
}

SceneShadowComposite::~SceneShadowComposite()
{
    if (--m_store.depth > 0)
        return;
    auto &pool = m_rt.procedurals;
    if (!m_store.atlases.empty()) {
        std::string warning;
        for (auto &[lights, atlas] : m_store.atlases) {
            if (warning.empty())
                warning = atlas.warning();
            atlas.release(pool.draws);
        }
        m_store.atlases.clear();
        ProceduralDiagnostics::shared().setSceneShadowsWarning(std::move(warning));
    }
    if (!pool.targets.empty()) {
        // Trimmed before it ages, or a frame whose targets are past the byte cap would lose its own.
        trimProceduralTargets(m_rt, m_gl);
        ++pool.draws;
    }
}

SceneShadowAtlas *SceneShadowComposite::atlasFor(GlRuntime &rt, const SceneLights *lights)
{
    return lights ? &rt.sceneShadows->atlases.try_emplace(lights, *lights).first->second : nullptr;
}

const ShadowMaps *sceneShadowMaps(GlRuntime &rt, QOpenGLExtraFunctions *gl, const SceneLightInput &input)
{
    return input.shadows ? &input.shadows->frame(rt, gl) : nullptr;
}

} // namespace drift::gl
