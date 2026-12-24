#pragma once

#include "core/project/clip/Clip.h"

#include <QMatrix4x4>
#include <QString>
#include <QVector4D>

#include <array>

class QOpenGLShaderProgram;

namespace drift {
struct SceneLights;
}

// The scene's Light clips on the GL side. Every renderer has two sets of programs: the ones from before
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

    bool lit() const { return lights != nullptr; }
    // Whether lights of the clip's own shine beside the scene's.
    bool keepsOwnLights() const { return !lit() || mode != SceneLighting::Replace; }
};

// The uniforms of ProceduralIncludes::sceneLights() but for the shadows (kSceneShadowUniforms), worked out
// once per draw.
class SceneLightUniforms
{
public:
    explicit SceneLightUniforms(const SceneLightInput &input);
    void set(QOpenGLShaderProgram *program) const;

private:
    int m_count = 0;
    QMatrix4x4 m_toLights;
    std::array<QVector4D, 8> m_pos;
    std::array<QVector4D, 8> m_dir;
    std::array<QVector4D, 8> m_color;
};

// The variant of the built-in program `id` that reads the scene lights. Null when it does not compile on
// this GPU, which is tried once; the caller then draws with the plain program and the clip's own lights,
// and ProceduralDiagnostics::sceneLightsWarning says so.
QOpenGLShaderProgram *sceneLitProgram(GlRuntime &rt, const QString &id, const char *vert, const char *frag);

} // namespace drift::gl
