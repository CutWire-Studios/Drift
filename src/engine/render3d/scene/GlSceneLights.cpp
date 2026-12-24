#include "engine/render3d/scene/GlSceneLights.h"

#include "engine/gpu/GlRuntime.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralScene.h"

#include <QOpenGLShaderProgram>

namespace drift::gl {

static_assert(kMaxSceneLights == 8, "the size of the u_driftSceneLight arrays in ProceduralIncludes.cpp");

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

void SceneLightUniforms::setEnvironment(QOpenGLShaderProgram *program) const
{
    program->setUniformValue("u_driftSceneEnvironmentKind", m_environment.active ? 1.f : 0.f);
    if (!m_environment.active)
        return;
    program->setUniformValue("u_driftEnvironment", QVector2D(float(int(m_environment.rig)), m_environment.intensity));
    program->setUniformValue("u_driftSceneEnvironmentTurn", m_environment.turn);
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
