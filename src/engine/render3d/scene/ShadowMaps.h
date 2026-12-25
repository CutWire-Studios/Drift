#pragma once

#include "engine/procedural/ProceduralScene.h"

#include <QMatrix4x4>
#include <QOpenGLExtraFunctions>
#include <QRect>
#include <QSize>
#include <QVarLengthArray>
#include <QVector3D>
#include <QVector4D>

#include <array>
#include <cstddef>

class QOpenGLShaderProgram;

// Fitting shadow maps to what casts into them, packing them into one atlas, and handing it to a shader.

namespace drift::gl {

class GlRuntime;
struct ProceduralTargetGpu;

inline constexpr int kMaxShadowLights = 4;

// `a` as ProceduralCamera.h and scripts write matrices: column by column.
QMatrix4x4 fromColumnMajor(const std::array<float, 16> &a);

struct ShadowCasterBounds
{
    std::array<float, 6> bounds; // min then max, before `transform`
    QMatrix4x4 transform;        // to the space the light is in
};
using ShadowCasters = QVarLengthArray<ShadowCasterBounds, 32>;

// What a light sees. `proj` puts the map's top row at clip y = -1, like every picture drawn here.
struct ShadowView
{
    QMatrix4x4 view;
    QMatrix4x4 proj;
    QVector3D eye;
    float bias = 0.f;  // in depth, for a clip w of 1
    float texel = 0.f; // world px a texel covers, for a clip w of 1
};

// The view of a spot or directional light for a map `size` texels wide. The light and `casters` are in
// one space, and `model` takes that space to the world `view` starts from.
// ProceduralShadow::bias is a fraction of the map's width where the point is, so it means the same
// whatever depth range the map ends up with.
ShadowView shadowView(const ProceduralLight &light, const ShadowCasters &casters, int size, const QMatrix4x4 &model);

// Places the square tiles, largest first, two to a row, all scaled down together until the atlas fits
// into `maxSide` texels a side and `maxBytes`. Returns the atlas size.
QSize layOutShadowTiles(QVarLengthArray<QRect, kMaxShadowLights> &tiles, int maxSide, size_t maxBytes);

// World to the uv and depth of a view's tile in the atlas.
QMatrix4x4 shadowAtlasMatrix(const ShadowView &view, const QRect &tile, const QSize &atlas);
// The uv a tap may touch, min then max: half a texel in, where linear filtering stops short of the
// neighbouring tile.
QVector4D shadowTileBounds(const QRect &tile, const QSize &atlas);

// A light's place in the atlas and what it sees there.
struct ShadowTile
{
    ShadowView view;
    QRect rect;
};

// What a shader with a set of shadow uniforms reads, for up to 8 lights. As constructed, no light has a
// shadow. The layout is described at kShadow in ProceduralIncludes.cpp.
struct ShadowMaps
{
    static constexpr int kLights = 8;

    ProceduralTargetGpu *atlas = nullptr;
    QMatrix4x4 matrices[kMaxShadowLights]; // the lights' space to atlas uv and depth
    QVector4D lights[2 * kLights];

    ShadowMaps();
    void set(int light, int slot, const ShadowTile &tile, const QSize &atlasSize);
};

struct ShadowUniformNames
{
    const char *map;
    const char *matrices;
    const char *lights;
};
inline constexpr ShadowUniformNames kScriptShadowUniforms{"u_shadowMap", "u_shadowMatrix", "u_lightShadow"};
inline constexpr ShadowUniformNames kSceneShadowUniforms{"u_driftSceneShadowMap", "u_driftSceneShadowMatrix",
                                                         "u_driftSceneShadow"};

// Sets the uniforms and binds the atlas to texture unit `unit`, which no other sampler of the program may
// use: a program that declares the map fails to draw without a depth-compare texture there, so without an
// atlas it gets litShadowMap(). Leaves unit 0 active.
void bindShadowMaps(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program,
                    const ShadowUniformNames &names, const ShadowMaps &maps, int unit);
void unbindShadowMaps(QOpenGLExtraFunctions *gl, int unit);

// Turns on what every shadow map is drawn with (scissor test, depth offset, no colour writes) and puts
// back what was there. The caller sets the scissor box, to one tile at a time.
struct ShadowStateGuard
{
    QOpenGLExtraFunctions *gl;
    GLboolean scissor;
    GLboolean polygonOffset;
    GLboolean colorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLint scissorBox[4] = {};
    GLfloat offsetFactor = 0.f;
    GLfloat offsetUnits = 0.f;

    explicit ShadowStateGuard(QOpenGLExtraFunctions *g);
    ~ShadowStateGuard();
    ShadowStateGuard(const ShadowStateGuard &) = delete;
    ShadowStateGuard &operator=(const ShadowStateGuard &) = delete;
};

} // namespace drift::gl
