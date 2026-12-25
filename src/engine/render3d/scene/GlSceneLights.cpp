#include "engine/render3d/scene/GlSceneLights.h"

#include "engine/gpu/GlRuntime.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralScene.h"
#include "engine/render3d/scene/EnvironmentMap.h"

#include <QOpenGLShaderProgram>

#include <algorithm>

// Qt's GLES2 headers stop short of these ES 3.0 constants.
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif

namespace drift::gl {

namespace {

GLuint environmentTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const std::shared_ptr<const EnvironmentMap> &map)
{
    for (const GlRuntime::EnvironmentTexture &entry : rt.environmentTextures) {
        if (entry.map.lock() == map)
            return entry.texture;
    }
    std::erase_if(rt.environmentTextures, [gl](const GlRuntime::EnvironmentTexture &entry) {
        if (!entry.map.expired())
            return false;
        gl->glDeleteTextures(1, &entry.texture);
        return true;
    });
    GLuint texture = 0;
    gl->glGenTextures(1, &texture);
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    for (int level = 0; level < EnvironmentMap::kLevels; ++level) {
        gl->glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA16F, EnvironmentMap::kWidth >> level,
                         EnvironmentMap::kHeight >> level, 0, GL_RGBA, GL_HALF_FLOAT, map->levels[size_t(level)].data());
    }
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, EnvironmentMap::kLevels - 1);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // The left and right edges of the picture meet behind the viewer.
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    rt.environmentTextures.push_back({map, texture});
    return texture;
}

} // namespace

static_assert(kMaxSceneLights == 8, "the size of the u_driftSceneLight arrays in ProceduralIncludes.cpp");

static_assert(EnvironmentMap::kLevels == 6, "the last level in ProceduralIncludes.cpp");

static_assert(int(EnvironmentRig::Sunset) == int(ProceduralEnvironment::Rig::Sunset), "u_driftEnvironment takes both");

bool SceneLightInput::keepsOwnLights() const
{
    return !lit() || mode != SceneLighting::Replace || lights->lights.isEmpty();
}

bool SceneLightInput::keepsOwnAmbient() const
{
    return !lit() || mode != SceneLighting::Replace || !lights->environment.active;
}

SceneLightUniforms::SceneLightUniforms(const SceneLightInput &input)
{
    if (!input.lit())
        return;
    m_environment = input.lights->environment;
    bool invertible = false;
    input.toLights.inverted(&invertible);
    if (!invertible) { // squashed flat, there is no surface to light
        m_environment.intensity = 0.f;
        return;
    }
    m_toLights = input.toLights;
    for (const SceneLight &light : input.lights->lights) {
        const size_t i = size_t(m_count++);
        const bool spot = light.type == LightType::Spot;
        m_pos[i] = QVector4D(light.pos, light.type == LightType::Directional ? -1.f : light.range);
        m_dir[i] = QVector4D(light.dir, spot ? light.cosOuter : -3.f);
        m_color[i] = QVector4D(light.color, spot ? light.cosInner : -2.f);
    }
}

void SceneLightUniforms::set(QOpenGLShaderProgram *program) const
{
    program->setUniformValue("u_driftSceneLightCount", m_count);
    program->setUniformValue("u_driftSceneToLights", m_toLights);
    program->setUniformValue("u_driftSceneNormal", m_toLights.normalMatrix());
    program->setUniformValueArray("u_driftSceneLightPos", m_pos.data(), int(m_pos.size()));
    program->setUniformValueArray("u_driftSceneLightDir", m_dir.data(), int(m_dir.size()));
    program->setUniformValueArray("u_driftSceneLightColor", m_color.data(), int(m_color.size()));
}

void SceneLightUniforms::setEnvironment(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program,
                                        int unit) const
{
    const EnvironmentMap *map = m_environment.map.get();
    program->setUniformValue("u_driftSceneEnvironmentKind", !m_environment.active ? 0.f : map ? 2.f : 1.f);
    // Even without a picture: a sampler left on the unit of a shadow map fails the draw.
    program->setUniformValue("u_driftSceneEnvironmentMap", unit);
    if (!m_environment.active)
        return;
    const EnvironmentRig rig = m_environment.rig == EnvironmentRig::File ? EnvironmentRig::Even : m_environment.rig;
    program->setUniformValue("u_driftEnvironment", QVector2D(float(int(rig)), m_environment.intensity));
    program->setUniformValue("u_driftSceneEnvironmentTurn", m_environment.turn);
    if (!map)
        return;
    program->setUniformValueArray("u_driftSceneEnvironmentSh", map->diffuse.data(), int(map->diffuse.size()));
    gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
    gl->glBindTexture(GL_TEXTURE_2D, environmentTexture(rt, gl, m_environment.map));
    gl->glActiveTexture(GL_TEXTURE0);
}

void destroyGlEnvironments(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    for (const GlRuntime::EnvironmentTexture &entry : rt.environmentTextures)
        gl->glDeleteTextures(1, &entry.texture);
    rt.environmentTextures.clear();
}

QOpenGLShaderProgram *sceneLitProgram(GlRuntime &rt, const QString &id, const char *vert, const char *frag)
{
    if (!rt.failedSceneVariants.contains(id)) {
        if (QOpenGLShaderProgram *program = rt.builtinProgram(id + QLatin1String("_scene"), vert, frag))
            return program;
        rt.failedSceneVariants.insert(id);
    }
    ProceduralDiagnostics::shared().setSceneLightsWarning(ProceduralDiagnostics::kEngineShaders, id.toStdString(), {});
    return nullptr;
}

} // namespace drift::gl
