#pragma once

#include "core/base/Time.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QMatrix4x4>
#include <QOpenGLExtraFunctions>
#include <QRect>
#include <QVarLengthArray>

#include <map>
#include <string>

namespace drift {
struct ProceduralRequest;
struct SceneLights;
}

namespace drift::gl {

class GlRuntime;
struct ProceduralTargetGpu;
struct SceneLightInput;

// The shadows the Light clips of one sequence throw in one frame, all in one depth atlas. Nothing is drawn
// before a layer asks for it.
class SceneShadowAtlas
{
public:
    explicit SceneShadowAtlas(const SceneLights &lights)
        : m_lights(lights)
    {
    }

    // The shadows of the frame. Without an atlas, because nothing casts, no light wants a shadow or the
    // driver refused one, no light has any.
    const ShadowMaps &frame(GlRuntime &rt, QOpenGLExtraFunctions *gl);
    // Those at one instant of a motion blurred scene: `sample` at `toLights` casts in place of `own`, the
    // clip's scene in the frame. The frame's own when `own` casts nothing. Overwrites what either function
    // gave before, and frame() draws again after it.
    const ShadowMaps &withSample(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &own,
                                 const ProceduralRequest &sample, const QMatrix4x4 &toLights);
    void release(quint64 draws);

    // Why some shadow is missing that the lights ask for. Empty when none is.
    const std::string &warning() const { return m_warning; }

private:
    struct Sample
    {
        const ProceduralRequest *own = nullptr;
        const ProceduralRequest *request = nullptr;
        QMatrix4x4 toLights;
    };
    void draw(GlRuntime &rt, QOpenGLExtraFunctions *gl, const Sample &sample);

    const SceneLights &m_lights;
    ShadowMaps m_maps;
    QVarLengthArray<QRect, kMaxShadowLights> m_tiles;
    bool m_holdsFrame = false;
    bool m_refused = false;
    std::string m_warning;
};

// On GlRuntime::sceneShadows, for the composition under way.
struct SceneShadowStore
{
    int depth = 0;
    std::map<const SceneLights *, SceneShadowAtlas> atlases;
    // Since the start: how often an atlas was drawn, and a caster into the tile of a light.
    quint64 atlasDraws = 0;
    quint64 casterDraws = 0;
    bool refuseAtlasForTest = false;
};

// Brackets one composition. The atlases last until the outermost one ends, since the layers of a nested
// sequence and those lifted out of it are drawn at different times. It also ages the pool they go back to,
// which a project without 3D scenes would otherwise never do, and publishes
// ProceduralDiagnostics::sceneShadowsWarning.
class SceneShadowComposite
{
public:
    SceneShadowComposite(GlRuntime &rt, QOpenGLExtraFunctions *gl);
    ~SceneShadowComposite();
    SceneShadowComposite(const SceneShadowComposite &) = delete;
    SceneShadowComposite &operator=(const SceneShadowComposite &) = delete;

    // What SceneLightInput::shadows takes for a layer with these lights. Null without any.
    static SceneShadowAtlas *atlasFor(GlRuntime &rt, const SceneLights *lights);

private:
    GlRuntime &m_rt;
    QOpenGLExtraFunctions *m_gl;
    SceneShadowStore &m_store;
};

// The frame's shadows for a draw with `input`, null for none. Call it before binding anything: it may draw.
const ShadowMaps *sceneShadowMaps(GlRuntime &rt, QOpenGLExtraFunctions *gl, const SceneLightInput &input);

} // namespace drift::gl
