#pragma once

#include "core/project/clip/Clip.h"
#include "engine/render3d/scene/SceneLights.h"

#include <QMatrix4x4>
#include <QString>
#include <QVector4D>

#include <array>

class QOpenGLExtraFunctions;
class QOpenGLShaderProgram;

// The scene's Light and Environment clips on the GL side. Every renderer has two sets of programs: the ones from before
// scene lights existed, and variants that also read the u_driftScene uniforms. A draw without scene lights
// never touches the second set.

namespace drift::gl {

class GlRuntime;
class SceneShadowAtlas;

// GpuLayer's sceneLights, toLights and sceneLighting, for one draw. As constructed no light reaches it.
struct SceneLightInput
{
    const SceneLights *lights = nullptr;
    QMatrix4x4 toLights; // the draw's v_world to the space of the lights
    SceneLighting mode = SceneLighting::Off;
    SceneShadowAtlas *shadows = nullptr; // SceneShadowAtlas.h; null: the lights shine through everything
    // Models, 3D text and splats: u_driftSceneToneMap and u_driftSceneExposure of their scene-lit programs.
    SceneToneMap toneMap = SceneToneMap::None;
    float exposure = 1.f;

    bool lit() const { return lights != nullptr; }
    // Whether lights of the clip's own shine beside the scene's.
    bool keepsOwnLights() const;
    // The same for its ambient light, whose place only an Environment clip takes.
    bool keepsOwnAmbient() const;
};

// The uniforms of ProceduralIncludes::sceneLights() and sceneEnvironment() but for the shadows
// (kSceneShadowUniforms), worked out once per draw.
class SceneLightUniforms
{
public:
    explicit SceneLightUniforms(const SceneLightInput &input);
    void set(QOpenGLShaderProgram *program) const;
    // After the draw's own surroundings are set, since an Environment clip replaces them. `unit`:
    // where its panorama goes, a texture unit no other sampler of the program uses.
    void setEnvironment(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program, int unit) const;

private:
    int m_count = 0;
    QMatrix4x4 m_toLights;
    std::array<QVector4D, 8> m_pos;
    std::array<QVector4D, 8> m_dir;
    std::array<QVector4D, 8> m_color;
    SceneEnvironment m_environment;
};

// The variant of the built-in program `id` that reads the scene lights. Null when it does not compile on
// this GPU, which is tried once; the caller then draws with the plain program and the clip's own lights,
// and ProceduralDiagnostics::sceneLightsWarning says so.
QOpenGLShaderProgram *sceneLitProgram(GlRuntime &rt, const QString &id, const char *vert, const char *frag);

void destroyGlEnvironments(GlRuntime &rt, QOpenGLExtraFunctions *gl);

} // namespace drift::gl
