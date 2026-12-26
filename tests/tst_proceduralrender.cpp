#include <QtTest>

#include "data/procedural-render/LegacyProceduralRenderer.h"

#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/packages/procedurals/ProceduralMaterialShaders.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"
#include "engine/render3d/procedural/GlProceduralRenderer.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "engine/render3d/scene/SceneLights.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QCryptographicHash>
#include <QMatrix4x4>
#include <QPainter>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <cmath>
#include <functional>

using namespace drift;

namespace {

constexpr int W = 160;
constexpr int H = 90;

const QString kWorldVert = QStringLiteral(R"(#version 330 core
in vec3 a_position;
in vec2 a_uv;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
out vec3 v_world;
out vec2 v_uv;
void main()
{
    vec4 world = u_model * vec4(a_position, 1.0);
    v_world = world.xyz;
    v_uv = a_uv;
    gl_Position = u_proj * u_view * world;
}
)");

// Covers the framebuffer with a quad from -1 to 1, whatever the camera.
const QString kScreenVert = QStringLiteral(R"(#version 330 core
in vec3 a_position;
out vec2 v_screen;
void main()
{
    v_screen = a_position.xy * 0.5 + 0.5;
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
}
)");

const QString kFlatFrag = QStringLiteral(R"(#version 330 core
out vec4 fragColor;
uniform vec4 color;
void main() { fragColor = color; }
)");

// Green on front faces, blue when u_cameraPos is where the test says it is.
const QString kFacingFrag = QStringLiteral(R"(#version 330 core
out vec4 fragColor;
uniform vec3 u_cameraPos;
uniform vec3 expectedEye;
void main()
{
    fragColor = vec4(0.0, gl_FrontFacing ? 1.0 : 0.0, distance(u_cameraPos, expectedEye) < 0.5 ? 1.0 : 0.0, 1.0);
}
)");

const QString kPositionFrag = QStringLiteral(R"(#version 330 core
in vec3 v_world;
out vec4 fragColor;
void main() { fragColor = vec4(v_world / 100.0, 1.0); }
)");

const QString kTexturedFrag = QStringLiteral(R"(#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D image;
void main() { fragColor = texture(image, v_uv); }
)");

// Targets hold premultiplied colour and shaders put out straight alpha.
const QString kCopyFrag = QStringLiteral(R"(#version 330 core
in vec2 v_screen;
out vec4 fragColor;
uniform sampler2D source;
uniform float gain;
uniform float bias;
void main()
{
    vec4 c = texture(source, v_screen);
    fragColor = vec4((c.a > 0.0 ? c.rgb / c.a : vec3(0.0)) * gain + bias, c.a);
}
)");

const QString kFloatFlagFrag = QStringLiteral(R"(#version 330 core
out vec4 fragColor;
uniform float u_floatBuffers;
void main() { fragColor = vec4(u_floatBuffers, 1.0 - u_floatBuffers, 0.0, 1.0); }
)");

const QString kFrameIndexFrag = QStringLiteral(R"(#version 330 core
out vec4 fragColor;
uniform int u_frameIndex;
uniform float u_time;
void main() { fragColor = vec4(float(u_frameIndex) / 255.0, u_time, 0.0, 1.0); }
)");

// Green where the position rebuilt from depth is the one the geometry had, blue where there is none.
const QString kUnprojectFrag = QStringLiteral(R"(#version 330 core
in vec2 v_screen;
out vec4 fragColor;
uniform sampler2D depthMap;
uniform sampler2D positions;
uniform mat4 u_invViewProj;
void main()
{
    float d = texture(depthMap, v_screen).r;
    if (d >= 1.0) {
        fragColor = vec4(0.0, 0.0, 1.0, 1.0);
        return;
    }
    vec4 p = u_invViewProj * vec4(vec3(v_screen, d) * 2.0 - 1.0, 1.0);
    vec3 expected = texture(positions, v_screen).xyz * 100.0;
    fragColor = distance(p.xyz / p.w, expected) < 1.5 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);
}
)");

// Red and green are what gets through of lights 0 and 1, blue is on in the shadow pass. The image is
// here to share the units with the shadow map, whether an entry names it or not.
const QString kShadowedFrag = QStringLiteral(R"(#version 330 core
#include <drift/shadow.glsl>
in vec3 v_world;
in vec2 v_uv;
out vec4 fragColor;
uniform float u_shadowPass;
uniform vec3 facing;
uniform sampler2D image;
void main()
{
    fragColor = vec4(driftShadow(0, v_world, facing), driftShadow(1, v_world, facing),
                     max(u_shadowPass, texture(image, v_uv).b), 1.0);
}
)");

// Seen by lights only, with a square hole in the middle.
const QString kHoleFrag = QStringLiteral(R"(#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform float u_shadowPass;
void main()
{
    if (u_shadowPass < 0.5 || max(abs(v_uv.x - 0.5), abs(v_uv.y - 0.5)) < 0.25)
        discard;
    fragColor = vec4(1.0);
}
)");

const QString kRaisedVert = QStringLiteral(R"(#version 330 core
in vec3 a_position;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform vec3 shift;
void main() { gl_Position = u_proj * u_view * u_model * vec4(a_position + shift, 1.0); }
)");

// docs/procedural.md, "Worked example".
const QString kOrbVert = QStringLiteral(R"(#version 330 core
in vec3 a_position;
in vec3 a_normal;
in mat4 a_instanceMatrix;

uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat3 u_normalMatrix;

out vec3 v_world;
out vec3 v_normal;

void main()
{
    vec4 world = u_model * a_instanceMatrix * vec4(a_position, 1.0);
    v_world = world.xyz;
    v_normal = normalize(u_normalMatrix * mat3(a_instanceMatrix) * a_normal);
    gl_Position = u_proj * u_view * world;
}
)");

const QString kOrbFrag = QStringLiteral(R"(#version 330 core
in vec3 v_world;
in vec3 v_normal;
out vec4 fragColor;

uniform vec3 u_cameraPos;
uniform int u_lightCount;
uniform vec3 u_lightPos[8];
uniform vec3 u_lightColor[8];
uniform vec3 u_lightParams[8];

uniform vec3 tint;
uniform float shininess;

void main()
{
    vec3 n = normalize(v_normal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 v = normalize(u_cameraPos - v_world);
    vec3 color = tint * 0.12;
    for (int i = 0; i < 8; ++i) {
        if (i >= u_lightCount)
            break;
        vec3 toLight = u_lightPos[i] - v_world;
        float dist = length(toLight);
        vec3 l = toLight / max(dist, 1e-4);
        float range = u_lightParams[i].y;
        float falloff = range > 0.0 ? clamp(1.0 - dist / range, 0.0, 1.0) : 1.0;
        float diffuse = max(dot(n, l), 0.0);
        float specular = pow(max(dot(n, normalize(l + v)), 0.0), shininess);
        color += (tint * diffuse + vec3(specular)) * u_lightColor[i] * falloff;
    }
    fragColor = vec4(color, 1.0);
}
)");

using MeshPtr = std::shared_ptr<const ProceduralMesh>;

// Corners in order around the quad; wound so the front faces the default viewer (-Z).
MeshPtr quad(const std::array<QVector3D, 4> &corners, float uvScale = 1.f)
{
    auto mesh = std::make_shared<ProceduralMesh>();
    for (const QVector3D &c : corners)
        mesh->position.insert(mesh->position.end(), {c.x(), c.y(), c.z()});
    mesh->uv = {0.f, 0.f, 0.f, uvScale, uvScale, uvScale, uvScale, 0.f};
    mesh->indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

MeshPtr rect(float x0, float y0, float x1, float y1, float z = 0.f, float uvScale = 1.f)
{
    return quad({QVector3D(x0, y0, z), QVector3D(x0, y1, z), QVector3D(x1, y1, z), QVector3D(x1, y0, z)}, uvScale);
}

MeshPtr box(const QVector3D &a, const QVector3D &b)
{
    auto mesh = std::make_shared<ProceduralMesh>();
    for (int i = 0; i < 8; ++i)
        mesh->position.insert(mesh->position.end(), {i & 1 ? b.x() : a.x(), i & 2 ? b.y() : a.y(), i & 4 ? b.z() : a.z()});
    mesh->indices = {0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3};
    return mesh;
}

MeshPtr screenQuad()
{
    return rect(-1.f, -1.f, 1.f, 1.f);
}

ProceduralMeshEntry entry(MeshPtr mesh, const std::string &shader, std::vector<std::string> passes = {})
{
    ProceduralMeshEntry e;
    e.mesh = std::move(mesh);
    e.shader = shader;
    e.state.passes = std::move(passes);
    return e;
}

ProceduralMeshEntry flat(MeshPtr mesh, std::vector<float> color, std::vector<std::string> passes = {})
{
    ProceduralMeshEntry e = entry(std::move(mesh), "flat", std::move(passes));
    e.uniforms["color"] = std::move(color);
    return e;
}

ProceduralMeshEntry copyOf(const std::string &source, std::vector<std::string> passes = {}, float gain = 1.f,
                           float bias = 0.f)
{
    ProceduralMeshEntry e = entry(screenQuad(), "copy", std::move(passes));
    e.textures["source"] = source;
    e.uniforms["gain"] = {gain};
    e.uniforms["bias"] = {bias};
    return e;
}

ProceduralMeshEntry shadowed(MeshPtr mesh, const QVector3D &facing = QVector3D(0, 0, -1), std::vector<std::string> passes = {})
{
    ProceduralMeshEntry e = entry(std::move(mesh), "shadowed", std::move(passes));
    e.uniforms["facing"] = {facing.x(), facing.y(), facing.z()};
    return e;
}

ProceduralLight sun(const QVector3D &dir, int size = 1024)
{
    ProceduralLight light;
    light.type = ProceduralLight::Type::Directional;
    light.dir = {dir.x(), dir.y(), dir.z()};
    light.shadow.enabled = true;
    light.shadow.size = size;
    return light;
}

ProceduralLight lamp(const QVector3D &pos, const QVector3D &dir, float cone = 0.5f, int size = 1024)
{
    ProceduralLight light = sun(dir, size);
    light.type = ProceduralLight::Type::Spot;
    light.pos = {pos.x(), pos.y(), pos.z()};
    light.cone = cone;
    return light;
}

ProceduralTarget target(const std::string &name, double scale = 1.0,
                        ProceduralTarget::Format format = ProceduralTarget::Format::Rgba8)
{
    ProceduralTarget t;
    t.name = name;
    t.scale = scale;
    t.format = format;
    return t;
}

ProceduralPass pass(const std::string &name, const std::string &targetName,
                    ProceduralPass::Stage stage = ProceduralPass::Stage::Before)
{
    ProceduralPass p;
    p.name = name;
    p.target = targetName;
    p.stage = stage;
    return p;
}

struct Shot
{
    QImage color;
    QImage depth;
};

// A clip on a project canvas, in one of the ways the compositor shows one:
//   world  the default camera, for which project px on the z = 0 plane are canvas px
//   own    a scene:camera placed to frame the canvas the same way
//   orbit  the 3D workspace's view
//   moved  world, with the clip dragged away from its default place
struct Stage
{
    QString mode;
    QSize project;
    QSize canvas;
    ProceduralScene scene;
    ProceduralRequest request;
    QMatrix4x4 viewProjection;
    float eyeDistance = 0.f;

    explicit Stage(const QString &modeName = QStringLiteral("world"), QSize projectSize = QSize(W, H), double scale = 1.0)
        : mode(modeName)
        , project(projectSize)
        , canvas(QSizeF(projectSize * scale).toSize())
    {
        const QSizeF canvasF(canvas);
        const SceneCamera3d camera = defaultSceneCamera(canvasF);
        eyeDistance = float(defaultSceneCamera(QSizeF(project)).zoom);
        if (mode == QLatin1String("orbit")) {
            EditorView3d view;
            view.target = QVector3D(float(canvas.width()) * 0.5f, float(canvas.height()) * 0.5f, 0.f);
            view.yaw = 25.0;
            view.pitch = 15.0;
            view.distance = canvas.height() * 2.4;
            viewProjection = editorViewProjection(view, canvasF, camera);
        } else {
            viewProjection = cameraViewProjection(camera, canvasF);
        }
        if (mode == QLatin1String("own")) {
            const float cx = float(project.width()) * 0.5f;
            const float cy = float(project.height()) * 0.5f;
            scene.hasCamera = true;
            scene.camera.eye = {cx, cy, -eyeDistance};
            scene.camera.target = {cx, cy, 0.f};
            scene.camera.fov = 2.f * std::atan(cy / eyeDistance);
            scene.camera.nearPlane = 10.f;
            scene.camera.farPlane = 5000.f;
        }
        if (mode == QLatin1String("moved"))
            request.model.translate(8.f, 4.f, 0.f);
        request.packageId = QStringLiteral("test.render");
        request.sourceHash = "tst_proceduralrender";
        request.shaders = {{QStringLiteral("orb"), {kOrbVert, kOrbFrag}},
                           {QStringLiteral("flat"), {kWorldVert, kFlatFrag}},
                           {QStringLiteral("facing"), {kWorldVert, kFacingFrag}},
                           {QStringLiteral("position"), {kWorldVert, kPositionFrag}},
                           {QStringLiteral("textured"), {kWorldVert, kTexturedFrag}},
                           {QStringLiteral("shadowed"),
                            {kWorldVert, ProceduralIncludes::expand(kShadowedFrag, QStringLiteral("shadowed.frag"), {})
                                             .value_or(ProceduralIncludes::Expanded{})
                                             .source}},
                           {QStringLiteral("hole"), {kWorldVert, kHoleFrag}},
                           {QStringLiteral("raised"), {kRaisedVert, kFlatFrag}},
                           {QStringLiteral("screenflat"), {kScreenVert, kFlatFrag}},
                           {QStringLiteral("copy"), {kScreenVert, kCopyFrag}},
                           {QStringLiteral("floatflag"), {kScreenVert, kFloatFlagFrag}},
                           {QStringLiteral("frameindex"), {kScreenVert, kFrameIndexFrag}},
                           {QStringLiteral("unproject"), {kScreenVert, kUnprojectFrag}}};
        request.pose3d.perspective = camera.zoom;
        request.renderScale = scale;
        request.projectSize = project;
        request.sourceTimeUs = 500'000;
    }

    ProceduralRequest finished() const
    {
        ProceduralRequest r = request;
        r.scene = std::make_shared<ProceduralScene>(scene);
        return r;
    }

    // World (project px) to clip space, the picture's top row at y = -1.
    QMatrix4x4 clipMatrix() const
    {
        QMatrix4x4 m;
        if (scene.hasCamera) {
            const ProceduralSceneCamera &c = scene.camera;
            m.scale(1.f, -1.f, 1.f);
            m *= QMatrix4x4(proceduralcam::perspective(c.fov, float(project.width()) / float(project.height()), c.nearPlane,
                                                       c.farPlane)
                                .data())
                     .transposed();
            m *= QMatrix4x4(proceduralcam::lookAt(c.eye, c.target, c.up).data()).transposed();
            return m;
        }
        m.translate(-1.f, -1.f);
        m.scale(2.f / float(canvas.width()), 2.f / float(canvas.height()));
        m *= viewProjection;
        m.scale(float(request.renderScale));
        return m;
    }

    QPoint pixel(const QVector3D &world) const
    {
        const QVector3D ndc = clipMatrix().map(world);
        return QPoint(int(std::floor((ndc.x() * 0.5f + 0.5f) * float(canvas.width()))),
                      int(std::floor((ndc.y() * 0.5f + 0.5f) * float(canvas.height()))));
    }

    QVector3D eye() const { return clipMatrix().inverted().map(QVector4D(0.f, 0.f, 1.f, 0.f)).toVector3DAffine(); }

    using Draw = std::function<gl::GlTarget(gl::GlRuntime &, QOpenGLExtraFunctions *, const ProceduralRequest &,
                                            const QSize &, const QMatrix4x4 &, gl::GlTarget *, const std::array<float, 3> &)>;

    static gl::GlTarget plainDraw(gl::GlRuntime &rt, QOpenGLExtraFunctions *f, const ProceduralRequest &request,
                                  const QSize &canvas, const QMatrix4x4 &viewProjection, gl::GlTarget *depth,
                                  const std::array<float, 3> &audio)
    {
        return gl::drawProceduralClip(rt, f, request, canvas, viewProjection, depth, audio);
    }

    Shot render(bool wantDepth = false, const Draw &draw = plainDraw) const
    {
        Shot shot;
        const ProceduralRequest r = finished();
        gl::runtime().exec([&] {
            gl::GlRuntime &rt = gl::runtime();
            gl::GlTarget depth;
            gl::GlTarget color = draw(rt, rt.functions(), r, canvas, viewProjection, wantDepth ? &depth : nullptr, {});
            QCOMPARE(rt.functions()->glGetError(), GLenum(GL_NO_ERROR));
            if (color.isValid())
                shot.color = rt.readStraightTarget(color);
            if (depth.isValid())
                shot.depth = rt.readStraightTarget(depth);
            rt.releaseTarget(std::move(color));
            rt.releaseTarget(std::move(depth));
        });
        return shot;
    }
};

// `centre` blurred over `samples`, each a clip at one instant of the shutter.
Shot renderMotion(const Stage &centre, const std::vector<Stage> &samples, bool wantDepth = false,
                  const QTransform &placement = {})
{
    std::vector<ProceduralRequest> requests;
    for (const Stage &stage : samples)
        requests.push_back(stage.finished());
    std::vector<gl::ProceduralMotionSample> motion;
    for (size_t i = 0; i < samples.size(); ++i)
        motion.push_back({&requests[i], samples[i].viewProjection, placement, {}});
    return centre.render(wantDepth, [&](gl::GlRuntime &rt, QOpenGLExtraFunctions *f, const ProceduralRequest &request,
                                        const QSize &canvas, const QMatrix4x4 &viewProjection, gl::GlTarget *depth,
                                        const std::array<float, 3> &audio) {
        return gl::drawProceduralMotion(rt, f, request, motion, canvas, viewProjection, depth, audio);
    });
}

// `light` of a script as a Light clip hands it to the renderer.
SceneLight sceneLight(const ProceduralLight &light)
{
    SceneLight out;
    out.type = light.type == ProceduralLight::Type::Point         ? LightType::Point
               : light.type == ProceduralLight::Type::Directional ? LightType::Directional
                                                                  : LightType::Spot;
    out.pos = QVector3D(light.pos[0], light.pos[1], light.pos[2]);
    out.dir = QVector3D(light.dir[0], light.dir[1], light.dir[2]).normalized();
    const auto linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    out.color = QVector3D(linear(light.color[0]), linear(light.color[1]), linear(light.color[2])) * light.intensity;
    out.range = light.range;
    out.cosOuter = std::cos(light.cone);
    out.cosInner = std::max(std::cos(light.cone * 0.8f), out.cosOuter + 1e-4f);
    return out;
}

QImage renderLit(const Stage &stage, const SceneLights &lights, SceneLighting mode, const QMatrix4x4 &toLights = {})
{
    return stage.render(false, [&](gl::GlRuntime &rt, QOpenGLExtraFunctions *f, const ProceduralRequest &request,
                                   const QSize &canvas, const QMatrix4x4 &viewProjection, gl::GlTarget *depth,
                                   const std::array<float, 3> &audio) {
        return gl::drawProceduralClip(rt, f, request, canvas, viewProjection, depth, audio, {&lights, toLights, mode});
    }).color;
}

// The compiled programs of the package `sourceHash`, and whether each is a scene-lit variant.
QStringList programsOf(const QString &sourceHash)
{
    QStringList out;
    gl::runtime().exec([&] {
        for (const auto &[key, program] : gl::runtime().userPrograms) {
            if (key.startsWith(sourceHash + QLatin1Char('/')))
                out << key.mid(sourceHash.size() + 1);
        }
    });
    return out;
}

// Runs `test` with half-float targets, where there are any, and without.
void withAndWithoutFloatTargets(const std::function<void()> &test)
{
    for (const bool disabled : {false, true}) {
        gl::runtime().exec([&] { gl::runtime().setFloatTargetsDisabledForTest(disabled); });
        test();
    }
    gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(false); });
}

QString pixelError(const QImage &image, QPoint at, const std::array<int, 4> &expected, int tolerance)
{
    if (!image.rect().contains(at))
        return QStringLiteral("(%1, %2) is outside the %3x%4 picture").arg(at.x()).arg(at.y()).arg(image.width()).arg(image.height());
    const QColor c = image.pixelColor(at);
    const std::array<int, 4> actual{c.red(), c.green(), c.blue(), c.alpha()};
    for (size_t i = 0; i < 4; ++i) {
        if (std::abs(actual[i] - expected[i]) > tolerance) {
            return QStringLiteral("(%1, %2) is rgba(%3, %4, %5, %6), expected rgba(%7, %8, %9, %10)")
                .arg(at.x()).arg(at.y()).arg(actual[0]).arg(actual[1]).arg(actual[2]).arg(actual[3])
                .arg(expected[0]).arg(expected[1]).arg(expected[2]).arg(expected[3]);
        }
    }
    return {};
}

#define VERIFY_PIXEL(image, at, ...) \
    do { \
        const QString why = pixelError(image, at, std::array<int, 4>{__VA_ARGS__}, 2); \
        QVERIFY2(why.isEmpty(), qPrintable(why)); \
    } while (false)

// The atlases in the pool, by size.
std::vector<QSize> shadowAtlases()
{
    std::vector<QSize> sizes;
    gl::GlRuntime &rt = gl::runtime();
    rt.exec([&] {
        for (const gl::ProceduralTargetGpu &t : rt.procedurals.targets) {
            if (t.depthCompare)
                sizes.push_back(QSize(t.width, t.height));
        }
    });
    return sizes;
}

void dropGpuCaches()
{
    gl::GlRuntime &rt = gl::runtime();
    rt.exec([&] { gl::destroyGlProcedurals(rt, rt.functions()); });
}

// Replaces the stage's scene by what `script` builds on its canvas, but for the stage's own camera. The
// built-in materials it names come along, as makeProceduralRequest brings them.
void play(Stage &stage, const std::string &script)
{
    ProceduralScene scene = ProceduralEvaluator::evaluate(script, {}, 0.0, {}, {stage.project.width(), stage.project.height()},
                                                          ProceduralBudgets::forPlatform());
    QVERIFY2(scene.ok(), scene.ok() ? "" : scene.errors.front().c_str());
    scene.hasCamera = stage.scene.hasCamera;
    scene.camera = stage.scene.camera;
    stage.scene = std::move(scene);
    for (const ProceduralMeshEntry &e : stage.scene.meshes) {
        const QString name = QString::fromStdString(e.shader);
        if (const ProceduralShaderPair *pair = builtinProceduralShader(name))
            stage.request.shaders.insert(name, *pair);
    }
}

// How many pixels are further apart than `tolerance` in some channel.
int differing(const QImage &a, const QImage &b, int tolerance)
{
    int count = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QColor p = a.pixelColor(x, y);
            const QColor q = b.pixelColor(x, y);
            count += std::max({std::abs(p.red() - q.red()), std::abs(p.green() - q.green()), std::abs(p.blue() - q.blue()),
                               std::abs(p.alpha() - q.alpha())})
                     > tolerance;
        }
    }
    return count;
}

// How many pixels are further apart than `tolerance`, and the first of them.
QString difference(const QImage &a, const QImage &b, int tolerance)
{
    if (a.size() != b.size())
        return QStringLiteral("%1x%2 against %3x%4").arg(a.width()).arg(a.height()).arg(b.width()).arg(b.height());
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRect one(x, y, 1, 1);
            if (differing(a.copy(one), b.copy(one), tolerance)) {
                return QStringLiteral("%1 pixels differ, first (%2, %3): %4 against %5")
                    .arg(differing(a, b, tolerance)).arg(x).arg(y)
                    .arg(a.pixelColor(x, y).name(QColor::HexArgb), b.pixelColor(x, y).name(QColor::HexArgb));
            }
        }
    }
    return QStringLiteral("no difference");
}

int brightness(const QImage &image, QPoint at)
{
    const QColor c = image.pixelColor(at);
    return c.red() + c.green() + c.blue();
}

// A square of `light` on a 320 x 180 canvas, in a linear scene with bloom.
Stage bloomStage(float light, float amount, float threshold = 1.f, float radius = 0.5f, double scale = 1.0)
{
    Stage stage(QStringLiteral("world"), QSize(320, 180), scale);
    stage.scene.output.hdr = stage.scene.output.linear = true;
    stage.scene.output.bloom = {amount, threshold, radius};
    stage.scene.meshes = {flat(rect(140, 70, 180, 110), {light, light * 0.5f, light * 0.25f, 1})};
    return stage;
}

bool floatTargets()
{
    bool ok = false;
    return gl::runtime().exec([&] { ok = gl::runtime().supportsFloatTargets(); }) && ok;
}

// The largest difference in a channel of two pictures premultiplied, and how many pixels are more than
// `tolerance` apart.
std::pair<int, int> premultipliedDifference(const QImage &a, const QImage &b, int tolerance)
{
    const QImage p = a.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage q = b.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int largest = 0;
    int count = 0;
    for (int y = 0; y < p.height(); ++y) {
        for (int x = 0; x < p.width(); ++x) {
            const QRgb u = p.pixel(x, y);
            const QRgb v = q.pixel(x, y);
            const int d = std::max({std::abs(qRed(u) - qRed(v)), std::abs(qGreen(u) - qGreen(v)), std::abs(qBlue(u) - qBlue(v)),
                                    std::abs(qAlpha(u) - qAlpha(v))});
            largest = std::max(largest, d);
            count += d > tolerance;
        }
    }
    return {largest, count};
}

// A box in front of a wall at z = 40, whose shadow lands on (120, 45, 40) by the lights below.
const QVector3D kShade(120, 45, 40);
const QVector3D kLit(120, 75, 40);

void addBoxAndWall(Stage &stage)
{
    stage.scene.meshes = {shadowed(rect(0, 0, 160, 90, 40)), flat(box({72, 37, -8}, {88, 53, 8}), {1, 1, 1, 1})};
}

QByteArray hashOf(const QImage &image)
{
    return QCryptographicHash::hash(QByteArrayView(image.constBits(), image.sizeInBytes()), QCryptographicHash::Sha256)
        .toHex()
        .left(16);
}

int clampByte(double v)
{
    return int(std::lround(std::clamp(v, 0.0, 1.0) * 255.0));
}

// As <drift/color.glsl> has them, for 0 to 1.
double toLinear(double c)
{
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double toSrgb(double c)
{
    return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
}

double aces(double x)
{
    return std::clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

// As kFinishFrag has it.
std::array<double, 3> agx(const std::array<double, 3> &c)
{
    static constexpr double kIn[3][3] = {{0.842479062253094, 0.0784335999999992, 0.0792237451477643},
                                         {0.0423282422610123, 0.878468636469772, 0.0791661274605434},
                                         {0.0423756549057051, 0.0784336, 0.879142973793104}};
    static constexpr double kOut[3][3] = {{1.19687900512017, -0.0980208811401368, -0.0990297440797205},
                                          {-0.0528968517574562, 1.15190312990417, -0.0989611768448433},
                                          {-0.0529716355144438, -0.0980434501171241, 1.15107367264116}};
    std::array<double, 3> curve;
    for (size_t i = 0; i < 3; ++i) {
        const double x = kIn[i][0] * c[0] + kIn[i][1] * c[1] + kIn[i][2] * c[2];
        const double t = std::clamp((std::log2(std::max(x, 1e-10)) + 12.47393) / 16.5, 0.0, 1.0);
        curve[i] = 15.5 * std::pow(t, 6) - 40.14 * std::pow(t, 5) + 31.96 * std::pow(t, 4) - 6.868 * std::pow(t, 3)
                   + 0.4298 * t * t + 0.1191 * t - 0.00232;
    }
    std::array<double, 3> out;
    for (size_t i = 0; i < 3; ++i)
        out[i] = std::pow(std::max(kOut[i][0] * curve[0] + kOut[i][1] * curve[1] + kOut[i][2] * curve[2], 0.0), 2.2);
    return out;
}

// The worked example of docs/procedural.md with its geometry built here: one lumpy sphere drawn as a
// grid of instances under two point lights.
void addOrbField(Stage &stage)
{
    auto orb = std::make_shared<ProceduralMesh>();
    constexpr int kSegments = 24;
    constexpr int kRings = 12;
    for (int ring = 0; ring <= kRings; ++ring) {
        const float phi = float(M_PI) * float(ring) / kRings;
        for (int s = 0; s <= kSegments; ++s) {
            const float theta = 2.f * float(M_PI) * float(s) / kSegments;
            const QVector3D n(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
            const QVector3D p = n * (1.f + 0.25f * proceduralFbm(n.x() * 1.4f + 0.25f, n.y() * 1.4f, n.z() * 1.4f, 2, 2.f, 0.5f));
            orb->position.insert(orb->position.end(), {p.x(), p.y(), p.z()});
            orb->normal.insert(orb->normal.end(), {n.x(), n.y(), n.z()});
        }
    }
    for (std::uint32_t ring = 0; ring < kRings; ++ring) {
        for (std::uint32_t s = 0; s < kSegments; ++s) {
            const std::uint32_t a = ring * (kSegments + 1) + s;
            const std::uint32_t b = a + kSegments + 1;
            orb->indices.insert(orb->indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    const float unit = float(stage.project.height()) / 1080.f;
    const float cx = float(stage.project.width()) * 0.5f;
    const float cy = float(stage.project.height()) * 0.5f;
    constexpr int n = 6;
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            const float wave = std::sin(1.f + float(i + j) * 0.7f);
            const float s = 45.f * unit * (0.85f + 0.15f * wave);
            orb->instances.insert(orb->instances.end(),
                                  {s, 0, 0, 0, 0, s, 0, 0, 0, 0, s, 0, cx + (float(i) - 2.5f) * 130.f * unit,
                                   cy + (float(j) - 2.5f) * 130.f * unit, wave * 40.f * unit, 1.f});
        }
    }
    ProceduralMeshEntry e = entry(orb, "orb");
    e.uniforms["shininess"] = {28.f};
    stage.scene.meshes.push_back(e);
    const float reach = n * 130.f * unit * 0.5f;
    for (int i = 0; i < 2; ++i) {
        const float side = i ? -1.f : 1.f;
        ProceduralLight light;
        light.pos = {cx + side * std::cos(0.5f) * reach, cy + side * std::sin(0.5f) * reach * 0.6f, -220.f * unit};
        light.color = i ? std::array<float, 3>{0.3f, 0.8f, 1.f} : std::array<float, 3>{1.f, 0.55f, 0.3f};
        light.intensity = i ? 1.1f : 1.3f;
        light.range = reach * 3.f;
        stage.scene.lights.push_back(light);
    }
    stage.request.uniforms.insert(QStringLiteral("tint"), QStringLiteral("#4fa3ff"));
}

} // namespace

class TestProceduralRender : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void legacySceneMatchesReference_data();
    void legacySceneMatchesReference();
    void targetSampledAsColour_data();
    void targetSampledAsColour();
    void depthRebuildsWorldPositions_data();
    void depthRebuildsWorldPositions();
    void mirrorLandsOppositeThePlane_data();
    void mirrorLandsOppositeThePlane();
    void passCamerasShareTheOrientation_data();
    void passCamerasShareTheOrientation();
    void additiveDrawKeepsWhatIsBehind();
    void blendNoneReplaces();
    void depthStates();
    void culling();
    void afterPassesChain();
    void afterPassMayDrawIntoATarget();
    void unwrittenTargetIsTransparent();
    void depthOutComesFromMain();
    void hdrSurvivesToTheToneMap();
    void toneMapWithoutHdr();
    void rgba8Fallback();
    void texturesRepeatAndMinify();
    void missingTextureIsTransparent();
    void glStateIsRestored();
    void halfSizePreviewMatches();
    void targetsArePooled();
    void targetPoolIsCapped();
    void failedTargetReleasesEverything();
    void packageTexturesAreCached();
    void shadowFallsWhereTheLightIsBlocked_data();
    void shadowFallsWhereTheLightIsBlocked();
    void shadowFromStraightAbove();
    void castShadowOffCastsNothing();
    void discardedFragmentsLetLightThrough();
    void displacedVerticesCastFromWhereTheyAre();
    void shadowTilesDoNotBleed();
    void flatSurfaceDoesNotShadowItself_data();
    void flatSurfaceDoesNotShadowItself();
    void shadowInsideAMirroredPass();
    void movingBoxKeepsShadowTexelsStill();
    void shadowlessClipHasNoAtlas();
    void shadowAtlasIsScaledToFit();
    void shadowTilesShareTheAtlas();
    void motionSpreadsWhatMoves();
    void motionKeepsStillPartsExact();
    void motionPlacesThePicture();
    void motionDepthIsTheCentres();
    void motionAveragesLightBeforeTheToneMap();
    void motionKeepsTheFrameIndex();
    void motionKeepsLineWidth();
    void motionReusesTargets();
    void agxToneMap();
    void handWrittenShadersKeepDisplayValues();
    void linearOutput();
    void linearFallback();
    void linearTargets();
    void materialsMatchInBothModes();
    void unlitMaterial();
    void pbrMaterial();
    void pbrMaterialTextures_data();
    void pbrMaterialTextures();
    void pbrMaterialShadows();
    void pbrMaterialGlass();
    void environmentRigs();
    void toonMaterial();
    void matcapMaterial_data();
    void matcapMaterial();
    void wireframeMaterial();
    void outlineMaterial();
    void instancedMaterialNormals();
    void clonesLandWhereTheyShould();
    void clonedGraph();
    void instanceColours_data();
    void instanceColours();
    void entryTransform_data();
    void entryTransform();
    void entryTransformUploadsNothing();
    void traceIsNotDrawn();
    void lightingInclude();
    void lightingIncludeIsUnchangedWithoutSceneLights();
    void sceneLightsShineAsTheScripts_data();
    void sceneLightsShineAsTheScripts();
    void lightsBehindTheViewerLeaveNoHoles();
    void sceneLightVariantsAreCompiledOnDemand();
    void environmentClipReplacesTheScripts();
    void environmentAverageMatchesTheRigs();
    void brokenSceneLightVariantFallsBack();
    void motionSamplesKeepTheirOwnLightSpace();
    void packageWithoutShaders();
    void bloomOffChangesNothing();
    void bloomGlows_data();
    void bloomGlows();
    void bloomFollowsTheMotionBlur();
    void bloomAtHalfScale();
    void bloomOnATransparentBackground();
    void neonGlowsInAGraph();
};

void TestProceduralRender::init()
{
    if (!gl::runtime().available())
        QSKIP("GL unavailable");
}

void TestProceduralRender::legacySceneMatchesReference_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QSize>("project");
    QTest::addColumn<bool>("wantDepth");
    QTest::newRow("world with depth") << "world" << QSize(480, 270) << true;
    QTest::newRow("world") << "world" << QSize(480, 270) << false;
    QTest::newRow("orbit with depth") << "orbit" << QSize(480, 270) << true;
    QTest::newRow("own camera") << "own" << QSize(480, 270) << false;
    QTest::newRow("own camera asked for depth") << "own" << QSize(480, 270) << true;
    QTest::newRow("too large to supersample") << "world" << QSize(2048, 1152) << true;
}

void TestProceduralRender::legacySceneMatchesReference()
{
    QFETCH(QString, mode);
    QFETCH(QSize, project);
    QFETCH(bool, wantDepth);
    Stage stage(mode, project);
    addOrbField(stage);

    // Not compared: on Apple Silicon the first draw of a process leaves depths a step or two off from every
    // later one, whichever renderer draws it.
    stage.render(wantDepth, gl::legacyref::drawProceduralClip);
    const Shot reference = stage.render(wantDepth, gl::legacyref::drawProceduralClip);
    const Shot actual = stage.render(wantDepth);
    QCOMPARE(actual.color.size(), project);
    int covered = 0;
    for (int y = 0; y < project.height(); ++y) {
        for (int x = 0; x < project.width(); ++x)
            covered += qAlpha(actual.color.pixel(x, y)) != 0;
    }
    QVERIFY(covered > project.width() * project.height() / 50);
    QCOMPARE(actual.depth.isNull(), !wantDepth || mode == QLatin1String("own"));
    QVERIFY(actual.color == reference.color);
    if (actual.depth != reference.depth) {
        // Whether the two paths differ, or the driver draws the same thing differently the second time.
        const QImage again = stage.render(wantDepth, gl::legacyref::drawProceduralClip).depth;
        QFAIL(qPrintable(QStringLiteral("depth: %1; reference drawn again: %2")
                             .arg(difference(actual.depth, reference.depth, 0), difference(actual.depth, again, 0))));
    }
    qInfo("colour %s depth %s", hashOf(actual.color).constData(),
          actual.depth.isNull() ? "-" : hashOf(actual.depth).constData());
}

void TestProceduralRender::targetSampledAsColour_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<double>("scale");
    QTest::addColumn<QSize>("size");
    for (const char *mode : {"world", "own", "orbit"}) {
        QTest::addRow("%s", mode) << QString(mode) << 1.0 << QSize();
        QTest::addRow("%s half", mode) << QString(mode) << 0.5 << QSize();
        QTest::addRow("%s explicit", mode) << QString(mode) << 1.0 << QSize(200, 64);
    }
}

void TestProceduralRender::targetSampledAsColour()
{
    QFETCH(QString, mode);
    QFETCH(double, scale);
    QFETCH(QSize, size);
    Stage stage(mode);
    ProceduralTarget t = target("a", scale);
    if (!size.isEmpty()) {
        t.width = size.width();
        t.height = size.height();
    }
    stage.scene.targets = {t};
    stage.scene.passes = {pass("draw", "a")};
    stage.scene.meshes = {flat(rect(10, 10, 60, 40), {1, 0, 0, 1}, {"draw"}), copyOf("@a")};

    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel({35, 25, 0}), 255, 0, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel({35, 65, 0}), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, stage.pixel({125, 25, 0}), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, stage.pixel({125, 65, 0}), 0, 0, 0, 0);
}

void TestProceduralRender::depthRebuildsWorldPositions_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<double>("scale");
    QTest::addColumn<bool>("mainDepth");
    for (const char *mode : {"world", "own", "orbit", "moved"}) {
        QTest::addRow("%s target depth", mode) << QString(mode) << 1.0 << false;
        QTest::addRow("%s main depth", mode) << QString(mode) << 1.0 << true;
    }
    QTest::newRow("world half-size preview") << "world" << 0.5 << true;
    QTest::newRow("own half-size preview") << "own" << 0.5 << true;
}

void TestProceduralRender::depthRebuildsWorldPositions()
{
    if (bool ok = false; !gl::runtime().exec([&] { ok = gl::runtime().supportsFloatTargets(); }) || !ok)
        QSKIP("no float targets to record positions in");
    QFETCH(QString, mode);
    QFETCH(double, scale);
    QFETCH(bool, mainDepth);
    Stage stage(mode, QSize(W, H), scale);
    const MeshPtr slope = quad({QVector3D(25, 20, -30), QVector3D(25, 70, 0), QVector3D(130, 70, 60), QVector3D(130, 20, 30)});
    stage.scene.targets = {target("pos", 1.0, ProceduralTarget::Format::Rgba16F)};
    stage.scene.passes = {pass("record", "pos")};
    stage.scene.meshes = {entry(slope, "position", {"record"})};
    ProceduralMeshEntry check = entry(screenQuad(), "unproject", {"main"});
    check.textures = {{"positions", "@pos"}, {"depthMap", "@pos.depth"}};
    if (mainDepth) {
        stage.scene.meshes.push_back(flat(slope, {1, 1, 1, 1}));
        stage.scene.passes.push_back(pass("check", "", ProceduralPass::Stage::After));
        check.state.passes = {"check"};
        check.textures["depthMap"] = "@main.depth";
    }
    stage.scene.meshes.push_back(check);

    const QImage picture = stage.render().color;
    const QVector3D moved = stage.request.model.map(QVector3D());
    for (const float u : {0.15f, 0.5f, 0.85f}) {
        for (const float v : {0.15f, 0.5f, 0.85f}) {
            const QVector3D onSlope(25 + 105 * u, 20 + 50 * v, -30 + 60 * u + 30 * v);
            VERIFY_PIXEL(picture, stage.pixel(onSlope + moved), 0, 255, 0, 255);
        }
    }
    VERIFY_PIXEL(picture, QPoint(1, 1), 0, 0, 255, 255);
}

void TestProceduralRender::mirrorLandsOppositeThePlane_data()
{
    QTest::addColumn<QString>("mode");
    for (const char *mode : {"world", "own", "orbit", "moved"})
        QTest::newRow(mode) << QString(mode);
}

void TestProceduralRender::mirrorLandsOppositeThePlane()
{
    QFETCH(QString, mode);
    Stage stage(mode);
    const QVector3D moved = stage.request.model.map(QVector3D());
    const float plane = W * 0.5f + moved.x();
    const QVector3D object = QVector3D(40, 35, 10) + moved;
    const QVector3D image(2.f * plane - object.x(), object.y(), object.z());
    const QVector3D eye = stage.eye();

    ProceduralPass reflect = pass("reflect", "m");
    reflect.camera.kind = ProceduralPassCamera::Kind::Mirror;
    reflect.camera.point = {W * 0.5f, 0, 0};
    reflect.camera.normal = {2, 0, 0};
    stage.scene.targets = {target("m")};
    stage.scene.passes = {reflect};
    ProceduralMeshEntry shape = entry(rect(20, 20, 60, 50, 10), "facing", {"reflect"});
    shape.uniforms["expectedEye"] = {2.f * plane - eye.x(), eye.y(), eye.z()};
    stage.scene.meshes = {shape, copyOf("@m")};

    QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(image), 0, 255, 255, 255);
    VERIFY_PIXEL(picture, stage.pixel(object), 0, 0, 0, 0);

    stage.scene.meshes[0].state.cull = ProceduralDrawState::Cull::Back;
    picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(image), 0, 255, 255, 255);

    stage.scene.meshes[0].state.cull = ProceduralDrawState::Cull::Front;
    picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(image), 0, 0, 0, 0);
}

void TestProceduralRender::passCamerasShareTheOrientation_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<int>("kind");
    for (const char *mode : {"world", "own", "moved"}) {
        QTest::addRow("%s look-at", mode) << QString(mode) << int(ProceduralPassCamera::Kind::LookAt);
        QTest::addRow("%s ortho", mode) << QString(mode) << int(ProceduralPassCamera::Kind::Ortho);
        QTest::addRow("%s matrices", mode) << QString(mode) << int(ProceduralPassCamera::Kind::Matrices);
    }
}

void TestProceduralRender::passCamerasShareTheOrientation()
{
    QFETCH(QString, mode);
    QFETCH(int, kind);
    Stage stage(mode);
    ProceduralPass view = pass("view", "v");
    ProceduralSceneCamera &look = view.camera.look;
    view.camera.kind = ProceduralPassCamera::Kind(kind);
    look.eye = {W * 0.5f, H * 0.5f, -200.f};
    look.target = {W * 0.5f, H * 0.5f, 0.f};
    look.fov = 2.f * std::atan(H * 0.5f / 200.f);
    look.nearPlane = 1.f;
    look.farPlane = 1000.f;
    view.camera.orthoWidth = W;
    view.camera.orthoHeight = H;
    view.camera.view = proceduralcam::lookAt(look.eye, look.target, look.up);
    view.camera.proj = proceduralcam::perspective(look.fov, float(W) / float(H), look.nearPlane, look.farPlane);
    const QVector3D eye = stage.request.model.map(QVector3D(look.eye[0], look.eye[1], look.eye[2]));

    stage.scene.targets = {target("v")};
    stage.scene.passes = {view};
    ProceduralMeshEntry shape = entry(rect(10, 10, 60, 40), "facing", {"view"});
    shape.uniforms["expectedEye"] = {eye.x(), eye.y(), eye.z()};
    stage.scene.meshes = {shape, copyOf("@v")};

    // Seen by a camera of its own that moves with the clip, so the place on the canvas stays put.
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(35, 25), 0, 255, 255, 255);
    VERIFY_PIXEL(picture, QPoint(12, 12), 0, 255, 255, 255);
    VERIFY_PIXEL(picture, QPoint(7, 7), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, QPoint(35, 65), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, QPoint(125, 25), 0, 0, 0, 0);
}

void TestProceduralRender::additiveDrawKeepsWhatIsBehind()
{
    Stage stage;
    ProceduralMeshEntry glow = flat(rect(10, 10, 100, 80, 0), {0, 1, 0, 0.5f});
    glow.state.blend = ProceduralDrawState::Blend::Add;
    glow.state.depthWrite = false;
    const ProceduralMeshEntry wall = flat(rect(40, 0, 160, 90, 0.5f), {1, 0, 0, 1});

    stage.scene.meshes = {wall, glow};
    QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(70, 45), 255, 128, 0, 255);
    VERIFY_PIXEL(picture, QPoint(130, 45), 255, 0, 0, 255);
    // Light alone covers nothing.
    QCOMPARE(picture.pixelColor(20, 45).alpha(), 0);

    // Drawn first and in front, it must not stop the wall from being drawn.
    stage.scene.meshes = {glow, wall};
    picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(70, 45), 255, 0, 0, 255);
}

void TestProceduralRender::blendNoneReplaces()
{
    Stage stage;
    ProceduralMeshEntry pane = flat(rect(40, 0, 100, 90, 0), {0, 1, 0, 0.5f});
    stage.scene.meshes = {flat(rect(0, 0, 160, 90, 0.5f), {1, 0, 0, 1}), pane};
    VERIFY_PIXEL(stage.render().color, QPoint(70, 45), 128, 128, 0, 255);

    stage.scene.meshes[1].state.blend = ProceduralDrawState::Blend::None;
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(70, 45), 0, 255, 0, 128);
    VERIFY_PIXEL(picture, QPoint(130, 45), 255, 0, 0, 255);
}

void TestProceduralRender::depthStates()
{
    Stage stage;
    const MeshPtr nearRect = rect(0, 0, 160, 90, -1);
    const MeshPtr midRect = rect(0, 0, 160, 90, 0);
    const MeshPtr farRect = rect(0, 0, 160, 90, 1);
    const QPoint centre(80, 45);

    stage.scene.meshes = {flat(nearRect, {1, 0, 0, 1}), flat(farRect, {0, 0, 1, 1})};
    VERIFY_PIXEL(stage.render().color, centre, 255, 0, 0, 255);

    // Untested, the far one paints over the near one, and still records its own depth.
    stage.scene.meshes[1].state.depthTest = false;
    VERIFY_PIXEL(stage.render().color, centre, 0, 0, 255, 255);
    stage.scene.meshes.push_back(flat(midRect, {0, 1, 0, 1}));
    VERIFY_PIXEL(stage.render().color, centre, 0, 255, 0, 255);

    // Without the depth write the near one's depth stands and hides the middle one.
    stage.scene.meshes[1].state.depthWrite = false;
    VERIFY_PIXEL(stage.render().color, centre, 0, 0, 255, 255);
}

void TestProceduralRender::culling()
{
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own")}) {
        Stage stage(mode);
        ProceduralMeshEntry front = flat(rect(0, 0, 80, 90), {1, 0, 0, 1});
        // The same winding seen from behind.
        ProceduralMeshEntry back = flat(quad({QVector3D(160, 0, 0), QVector3D(160, 90, 0), QVector3D(80, 90, 0), QVector3D(80, 0, 0)}),
                                        {0, 1, 0, 1});
        front.state.cull = back.state.cull = ProceduralDrawState::Cull::Back;
        stage.scene.meshes = {front, back};
        QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, QPoint(40, 45), 255, 0, 0, 255);
        VERIFY_PIXEL(picture, QPoint(120, 45), 0, 0, 0, 0);

        stage.scene.meshes[0].state.cull = stage.scene.meshes[1].state.cull = ProceduralDrawState::Cull::Front;
        picture = stage.render().color;
        VERIFY_PIXEL(picture, QPoint(40, 45), 0, 0, 0, 0);
        VERIFY_PIXEL(picture, QPoint(120, 45), 0, 255, 0, 255);
    }
}

void TestProceduralRender::afterPassesChain()
{
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own")}) {
        Stage stage(mode);
        stage.scene.passes = {pass("lift", "", ProceduralPass::Stage::After), pass("halve", "", ProceduralPass::Stage::After)};
        stage.scene.meshes = {flat(rect(10, 10, 60, 40), {0.5f, 0, 0, 1}), copyOf("@main", {"lift"}, 1.f, 0.25f),
                              copyOf("@main", {"halve"}, 0.5f)};
        QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, QPoint(35, 25), 96, 32, 32, 255);
        VERIFY_PIXEL(picture, QPoint(35, 65), 0, 0, 0, 0);

        std::swap(stage.scene.passes[0], stage.scene.passes[1]);
        picture = stage.render().color;
        VERIFY_PIXEL(picture, QPoint(35, 25), 128, 64, 64, 255);
    }
}

void TestProceduralRender::afterPassMayDrawIntoATarget()
{
    Stage stage;
    stage.scene.targets = {target("half", 0.5)};
    stage.scene.passes = {pass("shrink", "half", ProceduralPass::Stage::After), pass("show", "", ProceduralPass::Stage::After)};
    stage.scene.passes[0].clear = {0, 0, 1, 1};
    ProceduralMeshEntry sum = copyOf("@half", {"show"});
    ProceduralMeshEntry original = copyOf("@main", {"show"});
    original.state.blend = ProceduralDrawState::Blend::Add;
    original.state.depthTest = false;
    stage.scene.meshes = {flat(rect(10, 10, 60, 40), {0.5f, 0, 0, 1}), copyOf("@main", {"shrink"}, 1.f, 0.25f), sum, original};
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(35, 25), 255, 64, 64, 255);
    VERIFY_PIXEL(picture, QPoint(125, 65), 0, 0, 255, 255);
}

void TestProceduralRender::unwrittenTargetIsTransparent()
{
    Stage stage;
    stage.scene.targets = {target("late")};
    stage.scene.passes = {pass("fill", "late", ProceduralPass::Stage::After)};
    ProceduralMeshEntry fill = flat(screenQuad(), {1, 1, 1, 1}, {"fill"});
    fill.shader = "screenflat";
    stage.scene.meshes = {fill, copyOf("@late")};
    // Twice: the second frame draws into the pooled texture the first one filled.
    for (int i = 0; i < 2; ++i)
        VERIFY_PIXEL(stage.render().color, QPoint(80, 45), 0, 0, 0, 0);
}

void TestProceduralRender::depthOutComesFromMain()
{
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("orbit")}) {
        Stage stage(mode);
        stage.scene.meshes = {flat(rect(40, 20, 120, 70, 5), {1, 1, 1, 1})};
        const Shot plain = stage.render(true);
        ProceduralMeshEntry paint = flat(screenQuad(), {0, 1, 0, 1}, {"paint"});
        paint.shader = "screenflat";
        stage.scene.passes = {pass("paint", "", ProceduralPass::Stage::After)};
        stage.scene.meshes.push_back(paint);
        const Shot graded = stage.render(true);
        QCOMPARE(graded.depth.size(), plain.depth.size());
        VERIFY_PIXEL(graded.color, QPoint(2, 2), 0, 255, 0, 255);
        QCOMPARE(qAlpha(plain.color.pixel(2, 2)), 0);
        QCOMPARE(plain.depth.pixel(2, 2), qRgb(255, 255, 254));
        QCOMPARE(qAlpha(plain.color.pixel(stage.pixel({80, 45, 5}))), 255);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                // The compositor's depth test drops the far plane itself, and with it whatever an
                // after pass painted there, so those pixels sit one step in front of it.
                const QRgb expected = qAlpha(plain.color.pixel(x, y)) == 0 ? qRgb(255, 255, 254)
                                                                          : plain.depth.pixel(x, y);
                QCOMPARE(graded.depth.pixel(x, y), expected);
            }
        }
    }
}

void TestProceduralRender::hdrSurvivesToTheToneMap()
{
    if (bool ok = false; !gl::runtime().exec([&] { ok = gl::runtime().supportsFloatTargets(); }) || !ok)
        QSKIP("no float targets");
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own")}) {
        Stage stage(mode);
        stage.scene.output.hdr = true;
        stage.scene.output.exposure = 0.25f;
        stage.scene.meshes = {flat(rect(0, 0, 80, 90), {3, 1.5f, 0.5f, 1}), flat(rect(80, 0, 160, 45), {3, 3, 3, 0.5f})};
        QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, QPoint(40, 45), 191, 96, 32, 255);
        VERIFY_PIXEL(picture, QPoint(120, 20), 191, 191, 191, 128);
        VERIFY_PIXEL(picture, QPoint(120, 70), 0, 0, 0, 0);
        // The dither depends on the pixel alone.
        QVERIFY(stage.render().color == picture);

        // An after pass keeps the range too.
        stage.scene.passes = {pass("dim", "", ProceduralPass::Stage::After)};
        stage.scene.meshes.push_back(copyOf("@main", {"dim"}, 0.5f));
        stage.scene.output.exposure = 0.5f;
        VERIFY_PIXEL(stage.render().color, QPoint(40, 45), 191, 96, 32, 255);

        stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
        VERIFY_PIXEL(stage.render().color, QPoint(40, 45), clampByte(aces(0.75)), clampByte(aces(0.375)),
                     clampByte(aces(0.125)), 255);
    }
}

void TestProceduralRender::toneMapWithoutHdr()
{
    Stage stage;
    stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
    stage.scene.output.exposure = 2.f;
    stage.scene.meshes = {flat(rect(0, 0, 160, 90), {3, 0.4f, 0, 1})};
    VERIFY_PIXEL(stage.render().color, QPoint(80, 45), clampByte(aces(2.0)), clampByte(aces(0.8)), 0, 255);
}

void TestProceduralRender::rgba8Fallback()
{
    const auto warnings = [](const std::string &hash) {
        int count = 0;
        for (const auto &[name, status] : ProceduralDiagnostics::shared().shaders(hash)) {
            if (QString::fromStdString(status.log).contains(QLatin1String("float"))) {
                ++count;
                if (!status.ok)
                    return -1;
            }
        }
        return count;
    };
    bool supported = false;
    gl::runtime().exec([&] { supported = gl::runtime().supportsFloatTargets(); });

    Stage stage;
    stage.scene.output.hdr = true;
    stage.scene.output.exposure = 0.25f;
    stage.scene.targets = {target("t", 1.0, ProceduralTarget::Format::Rgba16F)};
    stage.scene.passes = {pass("fill", "t")};
    stage.scene.meshes = {flat(rect(0, 0, 80, 90), {3, 0, 0, 1}, {"fill"}), copyOf("@t")};
    Stage flag;
    flag.scene.output.hdr = true;
    flag.scene.meshes = {entry(screenQuad(), "floatflag")};
    if (supported) {
        stage.request.sourceHash = "tst_proceduralrender-float";
        VERIFY_PIXEL(stage.render().color, QPoint(40, 45), 191, 0, 0, 255);
        VERIFY_PIXEL(flag.render().color, QPoint(40, 45), 255, 0, 0, 255);
        QCOMPARE(warnings(stage.request.sourceHash), 0);
    }

    gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(true); });
    const auto restore = qScopeGuard(
        [] { gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(false); }); });
    stage.request.sourceHash = "tst_proceduralrender-rgba8";
    VERIFY_PIXEL(stage.render().color, QPoint(40, 45), 64, 0, 0, 255);
    VERIFY_PIXEL(stage.render().color, QPoint(120, 45), 0, 0, 0, 0);
    VERIFY_PIXEL(flag.render().color, QPoint(40, 45), 0, 255, 0, 255);
    QCOMPARE(warnings(stage.request.sourceHash), 1);
}

void TestProceduralRender::texturesRepeatAndMinify()
{
    Stage stage;
    QImage stripes(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            stripes.setPixelColor(x, y, y < 32 ? QColor(255, 0, 0) : x < 32 ? QColor(0, 255, 0) : QColor(0, 0, 255));
    }
    QImage checker(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            checker.setPixelColor(x, y, (x + y) % 2 ? QColor(255, 255, 255) : QColor(0, 0, 0));
    }
    stage.request.textures = {{QStringLiteral("stripes.png"), stripes}, {QStringLiteral("checker.png"), checker}};

    // uv 0..2 over 80 px, so each tile is 40 px: the first row of the image on top, then again.
    ProceduralMeshEntry tiled = entry(rect(0, 0, 80, 80, 0, 2.f), "textured");
    tiled.textures["image"] = "stripes.png";
    ProceduralMeshEntry small = entry(rect(100, 10, 104, 14, 0), "textured");
    small.textures["image"] = "checker.png";
    stage.scene.meshes = {tiled, small};
    const QImage picture = stage.render().color;
    for (const QPoint &tile : {QPoint(0, 0), QPoint(40, 0), QPoint(0, 40), QPoint(40, 40)}) {
        VERIFY_PIXEL(picture, tile + QPoint(10, 10), 255, 0, 0, 255);
        VERIFY_PIXEL(picture, tile + QPoint(10, 30), 0, 255, 0, 255);
        VERIFY_PIXEL(picture, tile + QPoint(30, 30), 0, 0, 255, 255);
    }
    VERIFY_PIXEL(picture, QPoint(102, 12), 128, 128, 128, 255);
}

void TestProceduralRender::missingTextureIsTransparent()
{
    Stage stage;
    QImage white(4, 4, QImage::Format_RGBA8888);
    white.fill(Qt::white);
    stage.request.textures = {{QStringLiteral("white.png"), white}};
    ProceduralMeshEntry present = entry(rect(0, 0, 50, 90), "textured");
    present.textures["image"] = "white.png";
    ProceduralMeshEntry missing = entry(rect(50, 0, 100, 90), "textured");
    missing.textures["image"] = "gone.png";
    // Not named at all: must not show the picture the previous mesh had bound.
    const ProceduralMeshEntry unnamed = entry(rect(100, 0, 160, 90), "textured");
    stage.scene.meshes = {present, missing, present, unnamed};
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(25, 45), 255, 255, 255, 255);
    VERIFY_PIXEL(picture, QPoint(75, 45), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, QPoint(130, 45), 0, 0, 0, 0);
}

void TestProceduralRender::glStateIsRestored()
{
    Stage stage;
    stage.scene.output.hdr = true;
    stage.scene.targets = {target("t"), target("d", 1.0, ProceduralTarget::Format::Depth)};
    ProceduralPass first = pass("first", "t");
    first.clear = {0.2f, 0.4f, 0.6f, 1.f};
    stage.scene.passes = {first, pass("depth", "d"), pass("grade", "", ProceduralPass::Stage::After)};
    ProceduralMeshEntry shape = flat(rect(10, 10, 60, 40), {1, 0, 0, 1}, {"first", "depth", "main"});
    shape.state.blend = ProceduralDrawState::Blend::Add;
    shape.state.cull = ProceduralDrawState::Cull::Front;
    shape.state.depthWrite = shape.state.depthTest = false;
    ProceduralMeshEntry read = entry(screenQuad(), "unproject", {"grade"});
    read.textures = {{"depthMap", "@d.depth"}, {"positions", "@main"}};
    stage.scene.meshes = {shape, copyOf("@t"), read, shadowed(rect(0, 0, 160, 90, 40))};
    stage.scene.lights = {sun({1, 0, 1}), lamp({40, 45, -40}, {1, 0, 1})};
    const ProceduralRequest request = stage.finished();

    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        QOpenGLExtraFunctions *f = rt.functions();
        const auto snapshot = [f] {
            QVector<GLint> state;
            for (GLenum what : {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_POLYGON_OFFSET_FILL})
                state.append(f->glIsEnabled(what));
            for (GLenum what : {GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_DEPTH_FUNC,
                                GL_CULL_FACE_MODE, GL_FRONT_FACE, GL_ACTIVE_TEXTURE, GL_FRAMEBUFFER_BINDING, GL_CURRENT_PROGRAM,
                                GL_VERTEX_ARRAY_BINDING}) {
                GLint v = 0;
                f->glGetIntegerv(what, &v);
                state.append(v);
            }
            GLboolean mask = GL_FALSE;
            f->glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
            state.append(mask);
            GLboolean colorMask[4];
            f->glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
            GLint scissor[4];
            f->glGetIntegerv(GL_SCISSOR_BOX, scissor);
            for (int i = 0; i < 4; ++i)
                state << colorMask[i] << scissor[i];
            for (GLenum what : {GL_POLYGON_OFFSET_FACTOR, GL_POLYGON_OFFSET_UNITS}) {
                GLfloat v = 0.f;
                f->glGetFloatv(what, &v);
                state.append(int(std::lround(v * 1000.f)));
            }
            GLfloat clear[4];
            f->glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
            for (GLfloat c : clear)
                state.append(int(std::lround(c * 1000.f)));
            return state;
        };
        f->glActiveTexture(GL_TEXTURE0);
        f->glEnable(GL_BLEND);
        f->glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        f->glDepthFunc(GL_LEQUAL);
        f->glDepthMask(GL_FALSE);
        f->glCullFace(GL_FRONT);
        f->glFrontFace(GL_CCW);
        f->glClearColor(0.1f, 0.3f, 0.5f, 0.7f);
        f->glPolygonOffset(3.f, 5.f);
        GLint scissor[4];
        f->glGetIntegerv(GL_SCISSOR_BOX, scissor);
        f->glScissor(1, 2, 3, 4);
        const QVector<GLint> before = snapshot();
        gl::GlTarget out = gl::drawProceduralClip(rt, f, request, stage.canvas, stage.viewProjection);
        const QVector<GLint> after = snapshot();
        rt.releaseTarget(std::move(out));
        const std::vector<gl::ProceduralMotionSample> samples(8, {&request, stage.viewProjection, {}, {}});
        out = gl::drawProceduralMotion(rt, f, request, samples, stage.canvas, stage.viewProjection);
        const QVector<GLint> afterMotion = snapshot();
        const bool motionDrew = out.isValid();
        rt.releaseTarget(std::move(out));
        rt.setFloatTargetsDisabledForTest(true);
        out = gl::drawProceduralMotion(rt, f, request, samples, stage.canvas, stage.viewProjection);
        const QVector<GLint> afterMotion8 = snapshot();
        rt.releaseTarget(std::move(out));
        rt.setFloatTargetsDisabledForTest(false);
        f->glDisable(GL_BLEND);
        f->glBlendFunc(GL_ONE, GL_ZERO);
        f->glDepthFunc(GL_LESS);
        f->glDepthMask(GL_TRUE);
        f->glCullFace(GL_BACK);
        f->glClearColor(0.f, 0.f, 0.f, 0.f);
        f->glPolygonOffset(0.f, 0.f);
        f->glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        QCOMPARE(after, before);
        QVERIFY(motionDrew);
        QCOMPARE(afterMotion, before);
        QCOMPARE(afterMotion8, before);
        for (int unit = 0; unit < 16; ++unit) {
            GLint bound = 0;
            f->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
            f->glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
            f->glActiveTexture(GL_TEXTURE0);
            QCOMPARE(bound, 0);
        }
        QCOMPARE(f->glGetError(), GLenum(GL_NO_ERROR));
    });
}

void TestProceduralRender::halfSizePreviewMatches()
{
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own")}) {
        const auto build = [&mode](double scale) {
            Stage stage(mode, QSize(640, 360), scale);
            addOrbField(stage);
            stage.scene.meshes[0].state.passes = {"main", "reflect"};
            ProceduralPass reflect = pass("reflect", "r");
            reflect.camera.kind = ProceduralPassCamera::Kind::Mirror;
            reflect.camera.point = {0, 200, 0};
            reflect.camera.normal = {0, -1, 0};
            stage.scene.targets = {target("r", 0.5, ProceduralTarget::Format::Rgba16F)};
            stage.scene.passes = {reflect, pass("grade", "", ProceduralPass::Stage::After)};
            ProceduralMeshEntry glow = copyOf("@r", {"main"}, 0.5f);
            glow.state.blend = ProceduralDrawState::Blend::Add;
            glow.state.depthTest = glow.state.depthWrite = false;
            ProceduralMeshEntry backdrop = flat(screenQuad(), {0.1f, 0.1f, 0.2f, 1});
            backdrop.shader = "screenflat";
            backdrop.state.depthWrite = false;
            stage.scene.meshes.insert(stage.scene.meshes.begin(), backdrop);
            stage.scene.meshes.push_back(glow);
            stage.scene.meshes.push_back(copyOf("@main", {"grade"}, 1.2f));
            stage.scene.output.hdr = true;
            stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
            return stage.render().color;
        };
        const QImage half = build(0.5);
        const QImage full = build(1.0).scaled(half.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                .convertToFormat(QImage::Format_RGBA8888);
        QCOMPARE(half.size(), QSize(320, 180));
        qint64 total = 0;
        for (int y = 0; y < half.height(); ++y) {
            for (int x = 0; x < half.width() * 4; ++x)
                total += std::abs(int(half.constScanLine(y)[x]) - int(full.constScanLine(y)[x]));
        }
        const double mean = double(total) / double(half.sizeInBytes());
        QVERIFY2(mean < 2.0, qPrintable(QStringLiteral("%1: mean difference %2").arg(mode).arg(mean)));
    }
}

void TestProceduralRender::targetsArePooled()
{
    gl::GlRuntime &rt = gl::runtime();
    const auto pooled = [&rt] {
        std::map<GLuint, int> out;
        rt.exec([&] {
            for (const gl::ProceduralTargetGpu &t : rt.procedurals.targets) {
                if (t.inUse)
                    out[0] = -1;
                out[t.fbo] = t.width;
            }
        });
        return out;
    };
    rt.exec([&] { gl::destroyGlProcedurals(rt, rt.functions()); });

    const auto build = [](double scale) {
        Stage stage(QStringLiteral("world"), QSize(W, H), scale);
        stage.scene.targets = {target("a"), target("b"), target("c", 0.5, ProceduralTarget::Format::Depth)};
        stage.scene.passes = {pass("one", "a"), pass("two", "b"), pass("three", "c")};
        stage.scene.meshes = {flat(rect(0, 0, 160, 90), {1, 0, 0, 1}, {"one", "three"}), copyOf("@a", {"two"}), copyOf("@b")};
        return stage;
    };
    const Stage full = build(1.0);
    VERIFY_PIXEL(full.render().color, QPoint(80, 45), 255, 0, 0, 255);
    const std::map<GLuint, int> first = pooled();
    QCOMPARE(first.size(), size_t(3));
    for (int i = 0; i < 3; ++i)
        full.render();
    QVERIFY(pooled() == first);

    // A resized preview gets its own, and the old size goes once nothing has asked for it in a while.
    const Stage half = build(0.5);
    half.render();
    QCOMPARE(pooled().size(), size_t(6));
    Stage plain;
    plain.scene.meshes = {flat(rect(0, 0, 160, 90), {1, 0, 0, 1})};
    for (quint64 i = 0; i <= gl::GlRuntime::ProceduralCache::kMaxIdleDraws; ++i)
        plain.render();
    QCOMPARE(pooled().size(), size_t(0));
    rt.exec([&] { QCOMPARE(rt.procedurals.targetBytes, size_t(0)); });
}

void TestProceduralRender::targetPoolIsCapped()
{
    gl::GlRuntime &rt = gl::runtime();
    // 128 MiB each, all different.
    for (int i = 0; i < 4; ++i) {
        Stage stage;
        ProceduralTarget big = target("big");
        big.width = 4096;
        big.height = 4096 - i;
        stage.scene.targets = {big};
        stage.scene.passes = {pass("fill", "big")};
        stage.scene.meshes = {flat(rect(0, 0, 160, 90), {0, 1, 0, 1}, {"fill"}), copyOf("@big")};
        VERIFY_PIXEL(stage.render().color, QPoint(80, 45), 0, 255, 0, 255);
        rt.exec([&] { QVERIFY(rt.procedurals.targetBytes <= gl::GlRuntime::ProceduralCache::kMaxTargetBytes); });
    }
    rt.exec([&] { gl::destroyGlProcedurals(rt, rt.functions()); });
}

void TestProceduralRender::failedTargetReleasesEverything()
{
    Stage stage;
    ProceduralTarget huge = target("huge");
    huge.width = huge.height = 1 << 20;
    stage.scene.targets = {target("fine"), huge};
    stage.scene.meshes = {flat(rect(0, 0, 160, 90), {1, 0, 0, 1})};
    const ProceduralRequest request = stage.finished();
    gl::runtime().exec([&] {
        gl::GlRuntime &rt = gl::runtime();
        gl::GlTarget depth;
        const gl::GlTarget out = gl::drawProceduralClip(rt, rt.functions(), request, stage.canvas, stage.viewProjection, &depth);
        while (rt.functions()->glGetError() != GL_NO_ERROR) { }
        QVERIFY(!out.isValid());
        QVERIFY(!depth.isValid());
        for (const gl::ProceduralTargetGpu &t : rt.procedurals.targets)
            QVERIFY(!t.inUse);
    });
    stage.scene.targets.clear();
    VERIFY_PIXEL(stage.render(true).color, QPoint(80, 45), 255, 0, 0, 255);
}

void TestProceduralRender::packageTexturesAreCached()
{
    gl::GlRuntime &rt = gl::runtime();
    rt.exec([&] { gl::destroyGlProcedurals(rt, rt.functions()); });
    Stage stage;
    QImage image(8, 8, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    stage.request.textures = {{QStringLiteral("a.png"), image}};
    ProceduralMeshEntry e = entry(rect(0, 0, 160, 90), "textured");
    e.textures["image"] = "a.png";
    stage.scene.meshes = {e, e};
    const auto cached = [&rt] {
        std::vector<GLuint> names;
        rt.exec([&] {
            for (const gl::ProceduralTextureGpu &t : rt.procedurals.textures)
                names.push_back(t.texture);
        });
        return names;
    };
    VERIFY_PIXEL(stage.render().color, QPoint(80, 45), 255, 0, 0, 255);
    const std::vector<GLuint> first = cached();
    QCOMPARE(first.size(), size_t(1));
    stage.render();
    QVERIFY(cached() == first);

    // An edit of the script alone uploads nothing.
    stage.request.sourceHash = "tst_proceduralrender-edited";
    stage.render();
    QVERIFY(cached() == first);

    // The same name in another package, or after the files changed, is another picture.
    image.fill(Qt::blue);
    stage.request.textures = {{QStringLiteral("a.png"), image}};
    stage.request.assetHash = "tst_proceduralrender-other-files";
    VERIFY_PIXEL(stage.render().color, QPoint(80, 45), 0, 0, 255, 255);
    QCOMPARE(cached().size(), size_t(2));
}

void TestProceduralRender::shadowFallsWhereTheLightIsBlocked_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("kind");
    for (const char *mode : {"world", "own", "orbit", "moved"}) {
        for (const char *kind : {"directional", "directional box", "spot", "spot range"})
            QTest::addRow("%s %s", mode, kind) << QString(mode) << QString(kind);
    }
}

void TestProceduralRender::shadowFallsWhereTheLightIsBlocked()
{
    QFETCH(QString, mode);
    QFETCH(QString, kind);
    Stage stage(mode);
    const QVector3D moved = stage.request.model.map(QVector3D());
    addBoxAndWall(stage);
    ProceduralLight light = kind.startsWith(QLatin1String("spot")) ? lamp({40, 45, -40}, {1, 0, 1}) : sun({1, 0, 1});
    if (kind == QLatin1String("directional box")) {
        light.shadow.hasBounds = true;
        light.shadow.center = {120, 45, 40};
        light.shadow.extent = 40.f;
    } else if (kind == QLatin1String("spot range")) {
        light.range = 400.f;
    }
    stage.scene.lights = {light};
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(kShade + moved), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel(kLit + moved), 255, 255, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel(QVector3D(40, 75, 40) + moved), 255, 255, 0, 255);
}

void TestProceduralRender::shadowFromStraightAbove()
{
    for (const bool spot : {false, true}) {
        Stage stage;
        const MeshPtr floor = quad({QVector3D(0, 80, 0), QVector3D(160, 80, 0), QVector3D(160, 80, 100), QVector3D(0, 80, 100)});
        stage.scene.meshes = {shadowed(floor, {0, -1, 0}), flat(box({70, 40, 40}, {90, 50, 60}), {1, 1, 1, 1})};
        stage.scene.lights = {spot ? lamp({80, -20, 50}, {0, 1, 0}, 0.8f) : sun({0, 1, 0})};
        const QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, stage.pixel({80, 80, 50}), 0, 255, 0, 255);
        VERIFY_PIXEL(picture, stage.pixel({125, 80, 50}), 255, 255, 0, 255);
    }
}

void TestProceduralRender::castShadowOffCastsNothing()
{
    Stage stage;
    addBoxAndWall(stage);
    stage.scene.lights = {sun({1, 0, 1}), lamp({40, 45, -40}, {1, 0, 1})};
    VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 0, 0, 0, 255);
    stage.scene.meshes[1].state.castShadow = false;
    VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 255, 255, 0, 255);

    // Neither does one the main pass does not show.
    stage.scene.meshes[1].state.castShadow = true;
    stage.scene.targets = {target("t")};
    stage.scene.passes = {pass("aside", "t")};
    stage.scene.meshes[1].state.passes = {"aside"};
    VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 255, 255, 0, 255);
}

void TestProceduralRender::discardedFragmentsLetLightThrough()
{
    Stage stage;
    addBoxAndWall(stage);
    stage.scene.meshes[1] = entry(rect(60, 25, 100, 65), "hole");
    stage.scene.lights = {sun({1, 0, 1})};
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(kShade), 255, 255, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel({105, 45, 40}), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel({135, 45, 40}), 0, 255, 0, 255);
}

void TestProceduralRender::displacedVerticesCastFromWhereTheyAre()
{
    for (const ProceduralLight &light : {sun({1, 0, 1}), lamp({40, 45, -40}, {1, 0, 1}, 0.9f)}) {
        Stage stage;
        addBoxAndWall(stage);
        stage.scene.meshes[1] = flat(box({75, 40, -5}, {85, 50, 5}), {1, 1, 1, 1});
        stage.scene.meshes[1].shader = "raised";
        stage.scene.meshes[1].uniforms["shift"] = {0, 0, 0};
        stage.scene.lights = {light};
        VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 0, 255, 0, 255);
        stage.scene.meshes[1].uniforms["shift"] = {0, 15, 0};
        const QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, stage.pixel(kShade), 255, 255, 0, 255);
        // The spot is as far from the box as the box is from the wall, which doubles the way.
        const float y = light.type == ProceduralLight::Type::Spot ? 75.f : 60.f;
        VERIFY_PIXEL(picture, stage.pixel({120, y, 40}), 0, 255, 0, 255);
    }
}

void TestProceduralRender::shadowTilesDoNotBleed()
{
    // Maps smaller than the wall, so it runs across every edge of both tiles, and a caster that
    // covers the edge the tiles have in common. It ends not far outside the maps: Apple's software renderer
    // loses whole triangles of one as wide as the wall, and so the picture to compare with.
    const auto build = [](bool first, bool second) {
        Stage stage;
        stage.scene.meshes = {shadowed(rect(0, 0, 160, 90, 40)), flat(rect(30, 0, 130, 40, 20), {1, 1, 1, 1})};
        stage.scene.meshes[1].shader = "hole";
        ProceduralLight a = sun({0.1f, 0.4f, 1}, 512);
        ProceduralLight b = sun({-0.1f, -0.4f, 1}, 256);
        for (ProceduralLight *light : {&a, &b}) {
            light->shadow.hasBounds = true;
            light->shadow.center = {80, 45, 40};
            light->shadow.extent = 30.f;
        }
        a.shadow.enabled = first;
        b.shadow.enabled = second;
        stage.scene.lights = {a, b};
        return stage.render().color;
    };
    const QImage both = build(true, true);
    const QImage onlyFirst = build(true, false);
    const QImage onlySecond = build(false, true);
    int dark = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const QRgb p = both.pixel(x, y);
            // The bilinear weights are fixed point, so another place in another atlas rounds differently.
            QVERIFY(std::abs(qRed(p) - qRed(onlyFirst.pixel(x, y))) <= 6);
            QVERIFY(std::abs(qGreen(p) - qGreen(onlySecond.pixel(x, y))) <= 6);
            dark += qAlpha(p) == 255 && qRed(p) != qGreen(p);
        }
    }
    QVERIFY(dark > 100);
}

void TestProceduralRender::flatSurfaceDoesNotShadowItself_data()
{
    QTest::addColumn<QVector3D>("dir");
    QTest::addColumn<bool>("spot");
    QTest::addColumn<int>("size");
    for (const int size : {256, 2048}) {
        QTest::addRow("head on %d", size) << QVector3D(0, 0, 1) << false << size;
        QTest::addRow("slanted %d", size) << QVector3D(1, 0.7f, 1) << false << size;
        QTest::addRow("grazing %d", size) << QVector3D(4, 1, 1) << false << size;
        QTest::addRow("spot %d", size) << QVector3D(1, 0.3f, 1) << true << size;
    }
}

void TestProceduralRender::flatSurfaceDoesNotShadowItself()
{
    QFETCH(QVector3D, dir);
    QFETCH(bool, spot);
    QFETCH(int, size);
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own")}) {
        Stage stage(mode);
        const std::array<QVector3D, 4> corners{QVector3D(-40, -40, 10), QVector3D(-40, 130, 40), QVector3D(200, 130, 70),
                                               QVector3D(200, -40, 40)};
        const QVector3D facing = QVector3D::crossProduct(corners[1] - corners[0], corners[2] - corners[0]).normalized();
        stage.scene.meshes = {shadowed(quad(corners), facing)};
        stage.scene.lights = {spot ? lamp({-40, 0, -100}, dir, 0.9f, size) : sun(dir, size)};
        const QImage picture = stage.render().color;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x)
                VERIFY_PIXEL(picture, QPoint(x, y), 255, 255, 0, 255);
        }
    }
}

void TestProceduralRender::shadowInsideAMirroredPass()
{
    for (const QString &mode : {QStringLiteral("world"), QStringLiteral("own"), QStringLiteral("moved")}) {
        Stage stage(mode);
        const QVector3D moved = stage.request.model.map(QVector3D());
        addBoxAndWall(stage);
        for (ProceduralMeshEntry &e : stage.scene.meshes)
            e.state.passes = {"main", "reflect"};
        ProceduralPass reflect = pass("reflect", "m");
        reflect.camera.kind = ProceduralPassCamera::Kind::Mirror;
        reflect.camera.point = {W * 0.5f, 0, 0};
        reflect.camera.normal = {1, 0, 0};
        stage.scene.targets = {target("m")};
        stage.scene.passes = {reflect};
        ProceduralMeshEntry cover = copyOf("@m");
        cover.state.depthTest = false;
        cover.state.castShadow = false;
        stage.scene.meshes.push_back(cover);
        stage.scene.lights = {sun({1, 0, 1})};
        const QImage picture = stage.render().color;
        VERIFY_PIXEL(picture, stage.pixel(QVector3D(40, 45, 40) + moved), 0, 255, 0, 255);
        VERIFY_PIXEL(picture, stage.pixel(QVector3D(120, 45, 40) + moved), 255, 255, 0, 255);
    }
}

void TestProceduralRender::movingBoxKeepsShadowTexelsStill()
{
    // Coarse texels, about 1.2 px, and a box around the view that creeps by fractions of one.
    const auto render = [](float shift) {
        Stage stage;
        addBoxAndWall(stage);
        ProceduralLight light = sun({1, 0.3f, 1}, 256);
        light.shadow.hasBounds = true;
        light.shadow.center = {80 + shift, 45 + shift, 20};
        light.shadow.extent = 150.f;
        stage.scene.lights = {light};
        return stage.render().color;
    };
    const QImage still = render(0.f);
    for (const float shift : {0.3f, 0.7f, 5.1f}) {
        const QImage crept = render(shift);
        int changed = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x)
                changed += std::abs(qRed(still.pixel(x, y)) - qRed(crept.pixel(x, y))) > 8;
        }
        QCOMPARE(changed, 0);
    }
}

void TestProceduralRender::shadowlessClipHasNoAtlas()
{
    dropGpuCaches();
    Stage stage;
    addBoxAndWall(stage);
    // A shader that asks for shadows still has something valid to read.
    VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 255, 255, 0, 255);
    stage.scene.lights = {sun({1, 0, 1})};
    stage.scene.lights[0].shadow.enabled = false;
    VERIFY_PIXEL(stage.render().color, stage.pixel(kShade), 255, 255, 0, 255);
    QCOMPARE(shadowAtlases().size(), size_t(0));

    // Nor is there one for a light with nothing to cast.
    stage.scene.lights[0].shadow.enabled = true;
    for (ProceduralMeshEntry &e : stage.scene.meshes)
        e.state.castShadow = false;
    stage.render();
    QCOMPARE(shadowAtlases().size(), size_t(0));

    for (ProceduralMeshEntry &e : stage.scene.meshes)
        e.state.castShadow = true;
    for (int i = 0; i < 3; ++i)
        stage.render();
    QCOMPARE(shadowAtlases(), std::vector<QSize>{QSize(1024, 1024)});
}

void TestProceduralRender::shadowAtlasIsScaledToFit()
{
    dropGpuCaches();
    Stage stage;
    addBoxAndWall(stage);
    // The scene's own target leaves no room for two maps this large beside it.
    ProceduralTarget big = target("big");
    big.width = big.height = 4096;
    stage.scene.targets = {big, target("small")};
    stage.scene.lights = {sun({1, 0, 1}, 4096), lamp({40, 45, -40}, {1, 0, 1}, 0.5f, 4096),
                          sun({-1, 0, 1}, 4096), sun({0, 1, 1}, 2048)};
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, stage.pixel(kShade), 0, 0, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel(kLit), 255, 255, 0, 255);
    const std::vector<QSize> atlases = shadowAtlases();
    QCOMPARE(atlases.size(), size_t(1));
    QVERIFY(atlases[0].width() < 8192);
    gl::runtime().exec([] {
        const auto &cache = gl::runtime().procedurals;
        QVERIFY(cache.targetBytes <= cache.kMaxTargetBytes);
    });
    dropGpuCaches();
}

void TestProceduralRender::shadowTilesShareTheAtlas()
{
    for (const size_t cap : {size_t(1) << 30, size_t(16) << 20}) {
        QVarLengthArray<QRect, gl::kMaxShadowLights> tiles;
        for (const int side : {1024, 2048, 512, 2048})
            tiles.append(QRect(0, 0, side, side));
        const QSize atlas = gl::layOutShadowTiles(tiles, 16384, cap);
        QVERIFY(4 * size_t(atlas.width()) * size_t(atlas.height()) <= cap);
        QCOMPARE(tiles[1].width(), 2 * tiles[0].width());
        for (int i = 0; i < 4; ++i) {
            QVERIFY(QRect(QPoint(), atlas).contains(tiles[i]));
            for (int j = 0; j < i; ++j)
                QVERIFY(!tiles[i].intersects(tiles[j]));

            // The middle of what the light sees is the middle of its tile.
            gl::ShadowCasters casters;
            casters.append({{10, 20, 30, 50, 60, 70}, QMatrix4x4()});
            const gl::ShadowView view = gl::shadowView(sun({0, 0, 1}), casters, tiles[i].width(), QMatrix4x4());
            const QVector3D at = gl::shadowAtlasMatrix(view, tiles[i], atlas).map(QVector3D(30, 40, 50));
            const QPointF middle = QRectF(tiles[i]).center();
            QVERIFY(std::abs(at.x() * float(atlas.width()) - middle.x()) <= 1.0);
            QVERIFY(std::abs(at.y() * float(atlas.height()) - middle.y()) <= 1.0);
            QVERIFY(std::abs(at.z() - 0.5f) < 1e-3f);
            const QVector4D uv = gl::shadowTileBounds(tiles[i], atlas);
            QVERIFY(at.x() > uv.x() && at.x() < uv.z() && at.y() > uv.y() && at.y() < uv.w());
        }
    }
}

void TestProceduralRender::motionSpreadsWhatMoves()
{
    withAndWithoutFloatTargets([] {
        // An 8 px wide bar that crosses 32 px in 4 steps, so each column is covered once.
        std::vector<Stage> samples;
        for (int i = 0; i < 4; ++i) {
            Stage stage;
            const float x = 40.f + 8.f * float(i);
            stage.scene.meshes = {flat(rect(x, 20, x + 8, 70), {1, 0.5f, 0, 1})};
            samples.push_back(stage);
        }
        const QImage picture = renderMotion(samples[2], samples).color;
        for (int x : {44, 52, 60, 68})
            VERIFY_PIXEL(picture, QPoint(x, 45), 255, 128, 0, 64);
        VERIFY_PIXEL(picture, QPoint(35, 45), 0, 0, 0, 0);
        VERIFY_PIXEL(picture, QPoint(78, 45), 0, 0, 0, 0);

        // An instant without the bar is a transparent one.
        samples[0].scene.meshes.clear();
        const QImage late = renderMotion(samples[2], samples).color;
        VERIFY_PIXEL(late, QPoint(44, 45), 0, 0, 0, 0);
        VERIFY_PIXEL(late, QPoint(52, 45), 255, 128, 0, 64);
    });
}

void TestProceduralRender::motionKeepsStillPartsExact()
{
    withAndWithoutFloatTargets([] {
        // A ramp with an edge between pixels, graded by a pass that reads main by screen uv.
        Stage stage;
        stage.scene.meshes = {entry(rect(10.5f, 10.5f, 100, 80), "position"), copyOf("@main", {"grade"})};
        stage.scene.passes = {pass("grade", "", ProceduralPass::Stage::After)};
        const QImage sharp = stage.render().color;
        for (const size_t count : {4, 8, 16}) {
            const QImage blurred = renderMotion(stage, std::vector<Stage>(count, stage)).color;
            int worst = 0;
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    worst = std::max({worst, std::abs(qAlpha(sharp.pixel(x, y)) - qAlpha(blurred.pixel(x, y))),
                                      std::abs(qRed(sharp.pixel(x, y)) - qRed(blurred.pixel(x, y)))});
                }
            }
            QVERIFY2(worst <= 3, qPrintable(QStringLiteral("%1 samples: off by %2; %3")
                                                .arg(count).arg(worst).arg(difference(blurred, sharp, 3))));
        }
    });
}

void TestProceduralRender::motionPlacesThePicture()
{
    withAndWithoutFloatTargets([] {
        Stage stage;
        stage.scene.meshes = {flat(rect(40, 20, 60, 70), {1, 1, 1, 1})};
        const QImage picture =
            renderMotion(stage, std::vector<Stage>(4, stage), false, QTransform::fromTranslate(30, 0)).color;
        VERIFY_PIXEL(picture, QPoint(50, 45), 0, 0, 0, 0);
        VERIFY_PIXEL(picture, QPoint(80, 45), 255, 255, 255, 255);
    });
}

void TestProceduralRender::motionDepthIsTheCentres()
{
    std::vector<Stage> samples;
    for (int i = 0; i < 8; ++i) {
        Stage stage;
        const float x = 30.f + 5.f * float(i);
        stage.scene.meshes = {flat(box({x, 20, -8}, {x + 20, 70, 8}), {1, 1, 1, 1})};
        samples.push_back(stage);
    }
    const Shot sharp = samples[4].render(true);
    const Shot blurred = renderMotion(samples[4], samples, true);
    QVERIFY(!sharp.depth.isNull());
    QCOMPARE(blurred.depth.size(), sharp.depth.size());
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            // Where the centre has nothing, a hair nearer than the far plane.
            const QRgb expected = qAlpha(sharp.color.pixel(x, y)) ? sharp.depth.pixel(x, y) : qRgb(255, 255, 254);
            QCOMPARE(blurred.depth.pixel(x, y), expected);
        }
    }
}

void TestProceduralRender::motionAveragesLightBeforeTheToneMap()
{
    if (bool ok = false; !gl::runtime().exec([&] { ok = gl::runtime().supportsFloatTargets(); }) || !ok)
        QSKIP("no float targets");
    // A highlight of 8 for a quarter of the shutter is a steady 2. Tone mapped first, it would clip
    // and come out at a quarter.
    std::vector<Stage> samples;
    for (int i = 0; i < 4; ++i) {
        Stage stage;
        const float light = i == 1 ? 8.f : 0.f;
        stage.scene.output.hdr = true;
        stage.scene.output.exposure = 0.25f;
        stage.scene.meshes = {flat(rect(0, 0, 160, 90), {light, light, light, 1})};
        samples.push_back(stage);
    }
    VERIFY_PIXEL(renderMotion(samples[2], samples).color, QPoint(80, 45), 128, 128, 128, 255);
}

void TestProceduralRender::motionKeepsTheFrameIndex()
{
    Stage centre;
    centre.scene.meshes = {entry(screenQuad(), "frameindex")};
    std::vector<Stage> samples(4, centre);
    for (int i = 0; i < 4; ++i)
        samples[size_t(i)].request.sourceTimeUs = 300'000 + 100'000 * i;
    // Frame 15 throughout, at 0.45 s on average.
    VERIFY_PIXEL(renderMotion(centre, samples).color, QPoint(80, 45), 15, clampByte(0.45), 0, 255);
}

void TestProceduralRender::motionKeepsLineWidth()
{
    auto line = std::make_shared<ProceduralMesh>();
    line->topology = ProceduralMesh::Topology::Lines;
    line->position = {20, 45, 0, 140, 45, 0};
    Stage stage;
    stage.scene.meshes = {flat(line, {1, 1, 1, 1})};
    const auto coverage = [](const QImage &image) {
        int sum = 0;
        for (int y = 0; y < H; ++y)
            sum += qAlpha(image.pixel(80, y));
        return sum;
    };
    const int sharp = coverage(stage.render().color);
    const int blurred = coverage(renderMotion(stage, std::vector<Stage>(8, stage)).color);
    QVERIFY(sharp > 0);
    QVERIFY2(std::abs(blurred - sharp) <= 8, qPrintable(QStringLiteral("%1 %2").arg(sharp).arg(blurred)));
}

void TestProceduralRender::motionReusesTargets()
{
    dropGpuCaches();
    Stage stage;
    addBoxAndWall(stage);
    stage.scene.targets = {target("t")};
    stage.scene.passes = {pass("fill", "t")};
    stage.scene.lights = {sun({1, 0, 1})};
    const QImage picture = renderMotion(stage, std::vector<Stage>(16, stage)).color;
    VERIFY_PIXEL(picture, stage.pixel(kShade), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, stage.pixel(kLit), 255, 255, 0, 255);
    QCOMPARE(shadowAtlases(), std::vector<QSize>{QSize(1024, 1024)});
    gl::runtime().exec([] { QCOMPARE(gl::runtime().procedurals.targets.size(), size_t(2)); });
}

void TestProceduralRender::agxToneMap()
{
    // AgX puts middle grey at half the encoded range.
    QVERIFY(std::abs(std::pow(agx({0.18, 0.18, 0.18})[0], 1 / 2.2) - 0.5) < 0.01);
    Stage stage;
    stage.scene.output.tonemap = ProceduralOutput::Tonemap::Agx;
    stage.scene.output.exposure = 2.f;
    stage.scene.meshes = {flat(rect(0, 0, 80, 90), {0.5f, 0.2f, 0.05f, 1}), flat(rect(80, 0, 160, 90), {0, 0, 0, 1})};
    const QImage picture = stage.render().color;
    // It works on the light the display values stand for, in every scene.
    const std::array<double, 3> warm = agx({2 * toLinear(0.5), 2 * toLinear(0.2), 2 * toLinear(0.05)});
    VERIFY_PIXEL(picture, QPoint(40, 45), clampByte(toSrgb(warm[0])), clampByte(toSrgb(warm[1])), clampByte(toSrgb(warm[2])), 255);
    VERIFY_PIXEL(picture, QPoint(120, 45), 0, 0, 0, 255);
}

// Packages from before the built-in materials: no conversion anywhere, with or without a tone map.
void TestProceduralRender::handWrittenShadersKeepDisplayValues()
{
    const auto expand = [](const char *body) {
        return ProceduralIncludes::expand(QStringLiteral("#version 330 core\n#include <drift/shadow.glsl>\n") + QLatin1String(body),
                                          QStringLiteral("own.frag"), {})
            .value_or(ProceduralIncludes::Expanded{})
            .source;
    };
    Stage stage;
    stage.request.shaders.insert(QStringLiteral("display"), {kWorldVert, expand(R"(in vec3 v_world;
out vec4 fragColor;
uniform vec3 u_lightDir[8];
uniform vec3 u_lightColor[8];
void main()
{
    vec3 n = vec3(0.0, 0.0, -1.0);
    fragColor = vec4(u_lightColor[0] * max(dot(n, -u_lightDir[0]), 0.0) * driftShadow(0, v_world, n) + 0.1, 1.0);
}
)")});
    ProceduralLight light = sun({0, 0, 1});
    light.color = {0.5f, 0.25f, 0.f};
    light.intensity = 1.2f;
    stage.scene.lights = {light};
    stage.scene.meshes = {entry(rect(0, 0, 80, 90), "display"), flat(rect(80, 0, 160, 90), {0.5f, 0.2f, 0.05f, 1})};
    // A built-in material in the same scene changes nothing for them.
    for (const bool mixed : {false, true}) {
        if (mixed) {
            stage.request.shaders.insert(QStringLiteral("drift.pbr"), *builtinProceduralShader(QStringLiteral("drift.pbr")));
            stage.scene.meshes.push_back(entry(rect(150, 80, 160, 90, -5), "drift.pbr"));
        }
        for (const bool hdr : {false, true}) {
            stage.scene.output = {};
            stage.scene.output.hdr = hdr;
            QImage picture = stage.render().color;
            VERIFY_PIXEL(picture, QPoint(40, 45), clampByte(0.7), clampByte(0.4), clampByte(0.1), 255);
            VERIFY_PIXEL(picture, QPoint(120, 45), clampByte(0.5), clampByte(0.2), clampByte(0.05), 255);
            stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
            picture = stage.render().color;
            VERIFY_PIXEL(picture, QPoint(40, 45), clampByte(aces(0.7)), clampByte(aces(0.4)), clampByte(aces(0.1)), 255);
            VERIFY_PIXEL(picture, QPoint(120, 45), clampByte(aces(0.5)), clampByte(aces(0.2)), clampByte(aces(0.05)), 255);
        }
    }
}

void TestProceduralRender::linearOutput()
{
    if (bool ok = false; !gl::runtime().exec([&] { ok = gl::runtime().supportsFloatTargets(); }) || !ok)
        QSKIP("no float targets");
    Stage stage;
    stage.scene.output.hdr = true;
    stage.scene.output.linear = true;
    stage.scene.output.exposure = 0.5f;
    stage.scene.meshes = {flat(rect(0, 0, 80, 90), {1.5f, 0.4f, 0.002f, 1}), flat(rect(80, 0, 160, 90), {1, 1, 1, 0.5f})};
    QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(40, 45), clampByte(toSrgb(0.75)), clampByte(toSrgb(0.2)), clampByte(toSrgb(0.001)), 255);
    VERIFY_PIXEL(picture, QPoint(120, 45), clampByte(toSrgb(0.5)), clampByte(toSrgb(0.5)), clampByte(toSrgb(0.5)), 128);

    stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
    VERIFY_PIXEL(stage.render().color, QPoint(40, 45), clampByte(toSrgb(aces(0.75))), clampByte(toSrgb(aces(0.2))),
                 clampByte(toSrgb(aces(0.001))), 255);
    stage.scene.output.tonemap = ProceduralOutput::Tonemap::Agx;
    const std::array<double, 3> c = agx({0.75, 0.2, 0.001});
    VERIFY_PIXEL(stage.render().color, QPoint(40, 45), clampByte(toSrgb(c[0])), clampByte(toSrgb(c[1])), clampByte(toSrgb(c[2])), 255);
}

void TestProceduralRender::linearFallback()
{
    const QString frag = ProceduralIncludes::expand(QStringLiteral(R"(#version 330 core
#include <drift/color.glsl>
out vec4 fragColor;
uniform vec4 color;
void main() { fragColor = vec4(driftStore(color.rgb), color.a); }
)"), QStringLiteral("store.frag"), {}).value_or(ProceduralIncludes::Expanded{}).source;
    Stage stage;
    stage.request.shaders.insert(QStringLiteral("store"), {kWorldVert, frag});
    stage.scene.output.hdr = true;
    stage.scene.output.linear = true;
    stage.scene.output.tonemap = ProceduralOutput::Tonemap::Aces;
    stage.scene.output.exposure = 1.5f;
    stage.scene.meshes = {entry(rect(0, 0, 160, 90), "store")};
    stage.scene.meshes[0].uniforms["color"] = {0.6f, 0.2f, 0.02f, 1.f};
    const auto check = [&] {
        VERIFY_PIXEL(stage.render().color, QPoint(80, 45), clampByte(toSrgb(aces(0.9))), clampByte(toSrgb(aces(0.3))),
                     clampByte(toSrgb(aces(0.03))), 255);
    };
    check();
    gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(true); });
    const auto restore = qScopeGuard(
        [] { gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(false); }); });
    check();
}

void TestProceduralRender::linearTargets()
{
    // A target holds what the main picture does: a copy of one lands on the colour it was drawn with.
    for (const bool linear : {true, false}) {
        for (const bool floats : {true, false}) {
            gl::runtime().exec([&] { gl::runtime().setFloatTargetsDisabledForTest(!floats); });
            const auto restore = qScopeGuard(
                [] { gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(false); }); });
            Stage stage;
            play(stage, "scene:output{linear = " + std::string(linear ? "true" : "false") + R"(}
                scene:target("t")
                scene:pass("fill", {target = "t", clear = {0.25, 0.5, 0.75, 1}})
                scene:add(geo.grid(80, 90):transform(mat.translate(40, 45, 0)), "drift.unlit", {baseColor = {0.8, 0.4, 0.1}}, {pass = "fill"})
            )");
            stage.scene.meshes.push_back(copyOf("@t"));
            const QImage picture = stage.render().color;
            VERIFY_PIXEL(picture, QPoint(40, 45), clampByte(0.8), clampByte(0.4), clampByte(0.1), 255);
            VERIFY_PIXEL(picture, QPoint(120, 45), clampByte(0.25), clampByte(0.5), clampByte(0.75), 255);
        }
    }
}

void TestProceduralRender::materialsMatchInBothModes()
{
    // Opaque colours within range: the encode in the shader and the one in the last step agree.
    const auto draw = [](const char *output) {
        Stage stage;
        play(stage, std::string(output) + R"(
            scene:light{type = "directional", dir = {0.5, 0.8, 1}, intensity = 0.4}
            scene:add(geo.grid(240, 150):transform(mat.translate(80, 45, 60)), "drift.unlit", {baseColor = {0.2, 0.3, 0.4}})
            for i, name in ipairs{"drift.pbr", "drift.toon", "drift.matcap"} do
                scene:add(geo.sphere(22, 48, 24):transform(mat.translate(i * 50 - 20, 45, 0)), name, {baseColor = {0.7, 0.5, 0.2}})
            end
        )");
        return stage.render().color;
    };
    const QImage plain = draw("");
    const QImage linear = draw("scene:output{linear = true}");
    for (const QPoint at : {QPoint(5, 5), QPoint(30, 45), QPoint(36, 56), QPoint(80, 50), QPoint(130, 50), QPoint(136, 56)}) {
        const QColor c = plain.pixelColor(at);
        VERIFY_PIXEL(linear, at, c.red(), c.green(), c.blue(), 255);
    }
}

void TestProceduralRender::unlitMaterial()
{
    Stage stage;
    // A package parameter that shares the name must not reach the material.
    stage.request.uniforms.insert(QStringLiteral("baseColor"), QStringLiteral("#00ff00"));
    play(stage, R"(
        scene:add(geo.grid(80, 90):transform(mat.translate(40, 45, 0)), "drift.unlit", {baseColor = {1, 0.5, 0.25}, opacity = 0.5})
        local painted = geo.grid(80, 90):transform(mat.translate(120, 45, 0))
        painted:set("color", buf.new("vec4", 4):fill(0.5))
        scene:add(painted, "drift.unlit", {baseColor = {1, 0.5, 0, 2}})
    )");
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(40, 45), 255, 128, 64, 128);
    VERIFY_PIXEL(picture, QPoint(120, 45), 128, clampByte(toSrgb(toLinear(0.5) * toLinear(0.5))), 0, 255);

    // Its colour comes out as given, also through a linear scene.
    for (const char *output : {"", "scene:output{linear = true}", "scene:output{hdr = true}"}) {
        Stage ramp;
        play(ramp, std::string(output) + R"(
            for i = 0, 15 do
                local v = i / 15
                scene:add(geo.grid(10, 90):transform(mat.translate(i * 10 + 5, 45, 0)), "drift.unlit", {baseColor = {v, 1 - v, v * v}})
            end
        )");
        const QImage steps = ramp.render().color;
        for (int i = 0; i < 16; ++i) {
            const double v = i / 15.0;
            const QString why = pixelError(steps, QPoint(i * 10 + 5, 45), {clampByte(v), clampByte(1 - v), clampByte(v * v), 255}, 1);
            QVERIFY2(why.isEmpty(), qPrintable(QLatin1String(output) + why));
        }
    }
}

void TestProceduralRender::pbrMaterial()
{
    const auto centre = [](const std::string &light, const std::string &uniforms) {
        Stage stage;
        play(stage, "scene:environment{intensity = 0}\n" + light + "\nscene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 0)), "
                        "'drift.pbr', " + uniforms + ")");
        return stage.render().color;
    };
    const std::string sunlight = "scene:light{type = 'directional', dir = {0, 0, 1}}";
    // Head on and fully rough: D is 1 / pi, the visibility 1 / 4 and Fresnel the reflectance itself.
    const int white = clampByte(toSrgb(0.96 + 0.04 / 4));
    VERIFY_PIXEL(centre(sunlight, "{roughness = 1}"), QPoint(80, 45), white, white, white, 255);
    VERIFY_PIXEL(centre(sunlight, "{roughness = 1, metallic = 1, baseColor = {1, 0.5, 0.25}}"), QPoint(80, 45),
                 clampByte(toSrgb(0.25)), clampByte(toSrgb(toLinear(0.5) / 4)), clampByte(toSrgb(toLinear(0.25) / 4)), 255);
    VERIFY_PIXEL(centre("", "{emissive = {0, 0.25, 0.5}}"), QPoint(80, 45), 0, 64, 128, 255);

    // Half the range away, then out of it; then beside the cone.
    const int half = clampByte(toSrgb((0.96 + 0.04 / 4) / 2));
    VERIFY_PIXEL(centre("scene:light{pos = {80, 45, -50}, range = 100}", "{roughness = 1}"), QPoint(80, 45), half, half, half, 255);
    VERIFY_PIXEL(centre("scene:light{pos = {80, 45, -50}, range = 49}", "{roughness = 1}"), QPoint(80, 45), 0, 0, 0, 255);
    const QImage spot = centre("scene:light{type = 'spot', pos = {80, 45, -50}, dir = {0, 0, 1}, cone = 0.5}", "{roughness = 1}");
    VERIFY_PIXEL(spot, QPoint(80, 45), white, white, white, 255);
    VERIFY_PIXEL(spot, QPoint(120, 45), 0, 0, 0, 255);

    // A smoother surface gathers the highlight.
    const QImage rough = centre("scene:light{pos = {80, 45, -50}}", "{baseColor = {0, 0, 0}, roughness = 0.6}");
    const QImage smooth = centre("scene:light{pos = {80, 45, -50}}", "{baseColor = {0, 0, 0}, roughness = 0.2}");
    QVERIFY(brightness(smooth, QPoint(80, 45)) > brightness(rough, QPoint(80, 45)));
    QVERIFY(brightness(smooth, QPoint(110, 45)) < brightness(rough, QPoint(110, 45)));

    // Unlit and without a call for an environment there is a little grey, not black.
    Stage plain;
    play(plain, "scene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 0)), 'drift.pbr')");
    const int grey = brightness(plain.render().color, QPoint(80, 45)) / 3;
    QVERIFY2(grey > 95 && grey < 125, qPrintable(QString::number(grey)));
}

void TestProceduralRender::pbrMaterialTextures_data()
{
    QTest::addColumn<bool>("shadows");
    QTest::newRow("plain") << false;
    QTest::newRow("beside the shadow map") << true;
}

void TestProceduralRender::pbrMaterialTextures()
{
    QFETCH(bool, shadows);
    const auto filled = [](const QColor &colour) {
        QImage image(4, 4, QImage::Format_RGBA8888);
        image.fill(colour);
        return image;
    };
    const QString hash = QStringLiteral("tst_proceduralrender-pbr");
    const auto draw = [&](const std::string &uniforms, const std::map<std::string, QImage> &images, const std::string &light = {},
                          const std::string &turn = "mat.identity()") {
        dropGpuCaches();
        Stage stage;
        play(stage, "scene:environment{intensity = 0}\n"
                        + (light.empty() ? std::string("scene:light{type = 'directional', dir = {0, 0, 1}, shadow = ")
                                               + (shadows ? "true}" : "false}")
                                         : light)
                        + "\nscene:add(geo.grid(160, 90), 'drift.pbr', " + uniforms
                        + ", {transform = mat.translate(80, 45, 0) * " + turn + "})");
        stage.request.sourceHash = hash.toStdString();
        stage.request.assetHash = stage.request.sourceHash;
        for (const auto &[sampler, image] : images) {
            stage.scene.meshes[0].textures[sampler] = sampler + ".png";
            stage.request.textures.insert(QString::fromStdString(sampler + ".png"), image);
        }
        return stage.render().color;
    };
    const QPoint centre(80, 45);
    // A texture is the same as its value given as the parameter. 51 / 255 is 0.2.
    const auto verifySame = [&](const std::string &textured, const std::map<std::string, QImage> &images, const std::string &plain) {
        const QImage a = draw(textured, images);
        const QImage b = draw(plain, {});
        QVERIFY(!a.isNull() && a.pixelColor(centre).alpha() > 0);
        const int apart = differing(a, b, 1);
        QVERIFY2(apart == 0, qPrintable(QStringLiteral("%1: %2 pixels differ; %3 against %4 in the centre").arg(plain.c_str()).arg(apart)
                                            .arg(a.pixelColor(centre).name(QColor::HexArgb), b.pixelColor(centre).name(QColor::HexArgb))));
    };
    verifySame("{roughness = 1}", {{"baseColorTexture", filled(QColor(255, 102, 51))}}, "{roughness = 1, baseColor = {1, 0.4, 0.2}}");
    verifySame("{roughness = 1}", {{"baseColorTexture", filled(QColor(255, 255, 255, 51))}}, "{roughness = 1, opacity = 0.2}");
    verifySame("{roughness = 0.5, metallic = 1, baseColor = {1, 0.5, 0.2}}",
               {{"metallicRoughnessTexture", filled(QColor(7, 204, 102))}}, "{roughness = 0.4, metallic = 0.4, baseColor = {1, 0.5, 0.2}}");
    verifySame("{roughness = 1, baseColor = {0, 0, 0}, emissive = {1, 1, 1}}", {{"emissiveTexture", filled(QColor(0, 102, 204))}},
               "{roughness = 1, baseColor = {0, 0, 0}, emissive = {0, 0.4, 0.8}}");
    verifySame("{roughness = 1}", {{"emissiveTexture", filled(Qt::white)}}, "{roughness = 1}"); // emissive is black
    // Factors multiply in linear light, and a picture that could not be decoded counts as none.
    const int product = clampByte(toSrgb(0.96 * toLinear(0.4) * toLinear(0.8) + 0.04 / 4));
    VERIFY_PIXEL(draw("{roughness = 1, baseColor = {0.4, 0.4, 0.4}}", {{"baseColorTexture", filled(QColor(204, 204, 204))}}), centre,
                 product, product, product, 255);
    verifySame("{roughness = 1}", {{"baseColorTexture", QImage()}, {"normalTexture", QImage()}}, "{roughness = 1}");

    // Leaning towards the image's right (red) or top (green up, on screen as in the image). The mesh
    // seen as it is, from behind, and mirrored.
    const auto lean = [&](const QColor &normal, const char *dir, const char *turn) {
        const QImage image = draw("{roughness = 1}", {{"normalTexture", filled(normal)}},
                                  std::string("scene:light{type = 'directional', dir = ") + dir + "}", turn);
        return brightness(image, centre);
    };
    const QColor right(218, 128, 218);
    const QColor top(128, 218, 218);
    for (const char *turn : {"mat.identity()", "mat.scale(1, 1, -1)"}) {
        QVERIFY(lean(right, "{-1, 0, 1}", turn) > lean(right, "{1, 0, 1}", turn) + 200);
        QVERIFY(lean(top, "{0, 1, 1}", turn) > lean(top, "{0, -1, 1}", turn) + 200);
    }
    // Mirrored left to right, the image's right is on the left.
    QVERIFY(lean(right, "{1, 0, 1}", "mat.scale(-1, 1, 1)") > lean(right, "{-1, 0, 1}", "mat.scale(-1, 1, 1)") + 200);
    QVERIFY(lean(top, "{0, 1, 1}", "mat.scale(-1, 1, 1)") > lean(top, "{0, -1, 1}", "mat.scale(-1, 1, 1)") + 200);
    verifySame("{roughness = 1}", {{"normalTexture", filled(QColor(128, 128, 255))}}, "{roughness = 1}");

    // Upright and not mirrored: the image's top left is the mesh's uv origin.
    QImage corners(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            corners.setPixelColor(x, y, y < 32 ? (x < 32 ? Qt::red : Qt::green) : (x < 32 ? Qt::blue : Qt::black));
    }
    const QImage picture = draw("{roughness = 1}", {{"baseColorTexture", corners}});
    QVERIFY(picture.pixelColor(40, 22).red() > 200 && picture.pixelColor(40, 22).green() < 60);
    QVERIFY(picture.pixelColor(120, 22).green() > 200 && picture.pixelColor(120, 22).red() < 60);
    QVERIFY(picture.pixelColor(40, 67).blue() > 200 && picture.pixelColor(40, 67).red() < 60);
}

void TestProceduralRender::pbrMaterialShadows()
{
    for (const char *light : {"scene:light{type = 'directional', dir = {1, 0, 1}, shadow = {size = 1024}}",
                              "scene:light{type = 'spot', pos = {40, 45, -40}, dir = {1, 0, 1}, shadow = {size = 1024}}"}) {
        for (const char *material : {"'drift.pbr'", "'drift.toon', {shade = 0}"}) {
            Stage stage;
            play(stage, std::string("scene:environment{intensity = 0}\n") + light
                            + "\nscene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 40)), " + material + ")"
                            + "\nscene:add(geo.sphere(8):transform(mat.translate(80, 45, 0)), " + material + ")");
            const QImage picture = stage.render().color;
            const int shade = brightness(picture, stage.pixel(kShade));
            const int lit = brightness(picture, stage.pixel(kLit));
            QVERIFY2(lit > shade * 2 && lit > 150, qPrintable(QStringLiteral("%1: lit %2, shade %3").arg(material).arg(lit).arg(shade)));
            stage.scene.meshes[1].state.castShadow = false;
            QVERIFY(brightness(stage.render().color, stage.pixel(kShade)) > shade * 2);
        }
    }
}

void TestProceduralRender::pbrMaterialGlass()
{
    Stage stage;
    play(stage, R"(
        scene:environment{rig = "studio"}
        scene:add(geo.sphere(40, 64, 32):transform(mat.translate(80, 45, 0)), "drift.glass")
    )");
    const QImage picture = stage.render().color;
    const int middle = picture.pixelColor(80, 45).alpha();
    const int rim = picture.pixelColor(80, 45 + 39).alpha();
    QVERIFY2(middle > 20 && middle < 128 && rim > middle + 40, qPrintable(QStringLiteral("middle %1, rim %2").arg(middle).arg(rim)));

    // What is behind it shows, tinted by nothing but the glass.
    Stage behind;
    play(behind, R"(
        scene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 60)), "drift.unlit", {baseColor = {1, 0, 0}})
        scene:add(geo.sphere(40, 64, 32):transform(mat.translate(80, 45, 0)), "drift.glass")
    )");
    const QColor through = behind.render().color.pixelColor(80, 45);
    QVERIFY(through.red() > 180 && through.blue() < 60);
}

void TestProceduralRender::environmentRigs()
{
    QList<QImage> pictures;
    for (const char *rig : {"studio", "three-point", "sunset"}) {
        Stage stage;
        play(stage, std::string("scene:environment{rig = '") + rig + R"('}
            scene:add(geo.sphere(35, 64, 32):transform(mat.translate(40, 45, 0)), "drift.chrome")
            scene:add(geo.sphere(35, 64, 32):transform(mat.translate(120, 45, 0)), "drift.pbr", {roughness = 1})
        )");
        const QImage picture = stage.render().color;
        // Light comes from above: the lower side of the matte ball is the darker one.
        QVERIFY2(brightness(picture, QPoint(120, 20)) > brightness(picture, QPoint(120, 76)) + 20, rig);
        QVERIFY2(brightness(picture, QPoint(120, 45)) > 40, rig);
        for (const QImage &other : pictures) {
            QVERIFY(std::abs(brightness(picture, QPoint(30, 35)) - brightness(other, QPoint(30, 35)))
                        + std::abs(brightness(picture, QPoint(110, 35)) - brightness(other, QPoint(110, 35))) > 20);
        }
        pictures.append(picture);

        stage.scene.environment.intensity = 0.f;
        VERIFY_PIXEL(stage.render().color, QPoint(120, 45), 0, 0, 0, 255);
    }
    // The sun is low on the right.
    const QColor sunset = pictures[2].pixelColor(145, 45);
    QVERIFY(sunset.red() > sunset.blue() + 30);
}

void TestProceduralRender::toonMaterial()
{
    for (const int bands : {2, 3, 5}) {
        Stage stage;
        play(stage, R"(
            scene:light{type = "directional", dir = {0.6, 0.6, 1}}
            scene:add(geo.sphere(40, 96, 48):transform(mat.translate(80, 45, 0)), "drift.toon",
                      {baseColor = {1, 0.45, 0}, highlight = 0, shade = 0.25, bands = )" + std::to_string(bands) + "})");
        const QImage picture = stage.render().color;
        QMap<QRgb, int> tones;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                if (qAlpha(picture.pixel(x, y)) == 255)
                    ++tones[picture.pixel(x, y)];
            }
        }
        // Edges between the tones are smooth; whole areas have exactly one. The green of 0.45 keeps every tone
        // away from the middle between two 8-bit steps, where 0.5 is (127.5) and rounding would split an area.
        QList<QRgb> flat;
        for (auto it = tones.cbegin(); it != tones.cend(); ++it) {
            if (it.value() > 60)
                flat.append(it.key());
        }
        QCOMPARE(flat.size(), bands);
        VERIFY_PIXEL(picture, QPoint(62, 27), 255, clampByte(0.45), 0, 255);
        VERIFY_PIXEL(picture, QPoint(107, 72), 64, clampByte(toSrgb(toLinear(0.25) * toLinear(0.45))), 0, 255);
    }
}

void TestProceduralRender::matcapMaterial_data()
{
    QTest::addColumn<QString>("mode");
    QTest::newRow("world") << QStringLiteral("world");
    QTest::newRow("own") << QStringLiteral("own");
}

void TestProceduralRender::matcapMaterial()
{
    QFETCH(QString, mode);
    const char *ball = "scene:add(geo.sphere(40, 64, 32):transform(mat.translate(80, 45, 0)), 'drift.matcap')";
    Stage stage(mode);
    play(stage, ball);
    const QImage made = stage.render().color;
    QVERIFY(brightness(made, QPoint(65, 28)) > brightness(made, QPoint(98, 66)) + 100);

    // One colour per corner of the picture ends up on that corner of the ball.
    QImage image(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x)
            image.setPixelColor(x, y, y < 32 ? (x < 32 ? Qt::red : Qt::green) : (x < 32 ? Qt::blue : Qt::white));
    }
    stage.request.textures.insert(QStringLiteral("ball.png"), image);
    stage.request.sourceHash = "tst_proceduralrender-matcap";
    stage.request.assetHash = stage.request.sourceHash;
    stage.scene.meshes[0].textures["matcap"] = "ball.png";
    const QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(65, 30), 255, 0, 0, 255);
    VERIFY_PIXEL(picture, QPoint(95, 30), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, QPoint(65, 60), 0, 0, 255, 255);
    VERIFY_PIXEL(picture, QPoint(95, 60), 255, 255, 255, 255);
}

void TestProceduralRender::wireframeMaterial()
{
    Stage stage;
    play(stage, R"(
        scene:add(geo.grid(100, 60):transform(mat.translate(80, 45, 0)), "drift.wireframe", {baseColor = {1, 0.5, 0}, width = 6})
    )");
    QImage picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(31, 45), 255, 128, 0, 255); // the left side
    VERIFY_PIXEL(picture, QPoint(80, 45), 255, 128, 0, 255); // the diagonal
    // Beside the diagonal, whichever way it runs.
    VERIFY_PIXEL(picture, QPoint(80, 30), 0, 0, 0, 0);
    VERIFY_PIXEL(picture, QPoint(80, 60), 0, 0, 0, 0);
    stage.scene.meshes[0].uniforms["fill"] = {0.f, 0.f, 1.f, 1.f};
    picture = stage.render().color;
    VERIFY_PIXEL(picture, QPoint(31, 45), 255, 128, 0, 255);
    VERIFY_PIXEL(picture, QPoint(80, 30), 0, 0, 255, 255);

    // The lines cover as much of the canvas in a half-size preview.
    const auto coverage = [](double scale) {
        Stage scaled(QStringLiteral("world"), QSize(640, 360), scale);
        play(scaled, "scene:add(geo.grid(500, 300, 4, 3):transform(mat.translate(320, 180, 0)), 'drift.wireframe', {width = 4})");
        const QImage image = scaled.render().color;
        double sum = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x)
                sum += image.pixelColor(x, y).alphaF();
        }
        return sum / (image.width() * image.height());
    };
    const double full = coverage(1.0);
    QVERIFY(full > 0.01);
    QVERIFY2(std::abs(coverage(0.5) / full - 1.0) < 0.05, qPrintable(QString::number(coverage(0.5) / full)));
}

void TestProceduralRender::outlineMaterial()
{
    // A ball, the same ball as two clones of which one is mirrored, and a pushed-back one that shrinks.
    const auto ballWith = [](const char *instances) {
        return std::string("local ball = geo.sphere(25, 64, 32)\n") + instances + R"(
            scene:add(ball, "drift.unlit", {baseColor = {1, 1, 1}})
            scene:add(ball, "drift.outline", {color = {1, 0, 0}, width = 6}))";
    };
    const auto ring = [](const QImage &picture, int centre) {
        // Ink from the edge of the ball out to the width, none inside and none beyond.
        for (const int way : {-1, 1}) {
            VERIFY_PIXEL(picture, QPoint(centre + way * 20, 45), 255, 255, 255, 255);
            VERIFY_PIXEL(picture, QPoint(centre + way * 28, 45), 255, 0, 0, 255);
            VERIFY_PIXEL(picture, QPoint(centre, 45 + way * 28), 255, 0, 0, 255);
            VERIFY_PIXEL(picture, QPoint(centre + way * 35, 45), 0, 0, 0, 0);
        }
        VERIFY_PIXEL(picture, QPoint(centre, 45), 255, 255, 255, 255);
    };
    Stage stage;
    play(stage, ballWith("ball:transform(mat.translate(80, 45, 0))"));
    ring(stage.render().color, 80);
    QVERIFY(!stage.scene.meshes[1].state.castShadow && stage.scene.meshes[0].state.castShadow);

    Stage clones;
    play(clones, ballWith("ball:instances(buf.from({mat.translate(40, 45, 0), mat.translate(120, 45, 0) * mat.scale(-1, 1, 1)}))"));
    const QImage both = clones.render().color;
    ring(both, 40);
    ring(both, 120);

    // The width is one on the canvas: the same for a ball far away, and as much of a half-size preview.
    const auto widthOf = [](double z, double scale) {
        Stage deep(QStringLiteral("world"), QSize(640, 360), scale);
        play(deep, "local ball = geo.sphere(80, 96, 48):transform(mat.translate(320, 180, " + std::to_string(z) + "))\n"
                   "scene:add(ball, 'drift.unlit', {baseColor = {0, 0, 1}})\n"
                   "scene:add(ball, 'drift.outline', {color = {1, 0, 0}, width = 12})");
        const QImage picture = deep.render().color;
        double red = 0;
        for (int x = 0; x < picture.width(); ++x)
            red += picture.pixelColor(x, picture.height() / 2).redF() * picture.pixelColor(x, picture.height() / 2).alphaF();
        return red / 2 / scale;
    };
    for (const auto &[z, scale] : {std::pair{0.0, 1.0}, std::pair{600.0, 1.0}, std::pair{0.0, 0.5}}) {
        const double width = widthOf(z, scale);
        QVERIFY2(std::abs(width - 12.0) < 1.5, qPrintable(QStringLiteral("%1 at %2, scale %3").arg(width).arg(z).arg(scale)));
    }
}

void TestProceduralRender::instancedMaterialNormals()
{
    // A slab squeezed out of a cube, and its mirror image: both are lit from the front like a flat wall.
    Stage stage;
    play(stage, R"(
        scene:environment{intensity = 0}
        scene:light{type = "directional", dir = {0, 0, 1}}
        local cube = geo.box(1, 1, 1)
        cube:instances(buf.from({mat.translate(40, 45, 0) * mat.scale(60, 70, 4), mat.translate(120, 45, 0) * mat.scale(-60, 70, 4)}))
        scene:add(cube, "drift.pbr", {roughness = 1})
    )");
    const QImage picture = stage.render().color;
    const int white = clampByte(toSrgb(0.96 + 0.04 / 4));
    // Off the axis the view turns a little, which the last bit of reflection follows.
    for (const int x : {40, 120}) {
        const QString why = pixelError(picture, QPoint(x, 45), {white, white, white, 255}, 4);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
}

void TestProceduralRender::clonesLandWhereTheyShould()
{
    // Three by two on the canvas, then the ones a falloff reaches go down by 10 and a ring of four.
    Stage stage;
    play(stage, R"(
        local tile = geo.box(8, 8, 2)
        local tiles = clone.grid({3, 2, 1}, {30, 30, 1})
        tiles = clone.plain(tiles, {position = {0, 10, 0}, weight = field.linear(tiles, {0, 0, 0}, {30, 0, 0})})
        scene:add(tile:copy():instances(tiles), "drift.unlit", {baseColor = {1, 0, 0}}, {transform = mat.translate(45, 45, 0)})
        -- Longer outward than across.
        local bar = geo.box(12, 4, 2)
        scene:add(bar:instances(clone.radial(4, 20)), "drift.unlit", {baseColor = {0, 0, 1}}, {transform = mat.translate(125, 45, 0)})
    )");
    const QImage picture = stage.render().color;
    for (const QPoint at : {QPoint(15, 30), QPoint(45, 30), QPoint(75, 40), QPoint(15, 60), QPoint(45, 60), QPoint(75, 70)})
        VERIFY_PIXEL(picture, at, 255, 0, 0, 255);
    for (const QPoint at : {QPoint(30, 30), QPoint(75, 30), QPoint(45, 45), QPoint(75, 60)})
        VERIFY_PIXEL(picture, at, 0, 0, 0, 0);
    for (const QPoint at : {QPoint(145, 45), QPoint(149, 45), QPoint(125, 65), QPoint(125, 69), QPoint(105, 45), QPoint(125, 21)})
        VERIFY_PIXEL(picture, at, 0, 0, 255, 255);
    for (const QPoint at : {QPoint(125, 45), QPoint(145, 49), QPoint(129, 65)})
        VERIFY_PIXEL(picture, at, 0, 0, 0, 0);
}

void TestProceduralRender::clonedGraph()
{
    // Tiles in three columns and two rows. The right one is moved down, as far as the field reaches, and red.
    const scenegraph::ParseResult parsed = scenegraph::parseScene(R"({"format": 1, "nodes": [
        {"id": "tile", "type": "box", "inputs": {"width": 8, "height": 8, "depth": 2}},
        {"id": "paint", "type": "unlit"},
        {"id": "painted", "type": "set_material"},
        {"id": "grid", "type": "clone_grid", "inputs": {"columns": 3, "rows": 2, "spacing": [30, 30, 1]}},
        {"id": "right", "type": "field_linear", "inputs": {"from": [0, 0, 0], "to": [30, 0, 0]}},
        {"id": "push", "type": "fx_plain", "inputs": {"position": [0, 10, 0]}},
        {"id": "red", "type": "fx_color", "inputs": {"color": "#ff0000"}},
        {"id": "many", "type": "cloner"},
        {"id": "place", "type": "transform", "inputs": {"translate": [10, 0, 0]}},
        {"id": "out", "type": "output", "options": {"tonemap": "none"}}], "links": [
        {"from": "tile.geometry", "to": "painted.geometry"}, {"from": "paint.material", "to": "painted.material"},
        {"from": "grid.clones", "to": "push.clones"}, {"from": "right.field", "to": "push.field"},
        {"from": "push.clones", "to": "red.clones"}, {"from": "right.field", "to": "red.field"},
        {"from": "painted.geometry", "to": "many.geometry"}, {"from": "red.clones", "to": "many.clones"},
        {"from": "many.geometry", "to": "place.geometry"}, {"from": "place.geometry", "to": "out.geometry"}]})");
    QVERIFY2(parsed.ok(), qPrintable(parsed.message));
    const scenegraph::CompileResult compiled = scenegraph::compile(parsed.doc, {});
    QVERIFY(compiled.ok());
    Stage stage;
    play(stage, compiled.lua.toStdString());
    const QImage picture = stage.render().color;
    for (const QPoint at : {QPoint(60, 30), QPoint(90, 30), QPoint(60, 60), QPoint(90, 60)})
        VERIFY_PIXEL(picture, at, 255, 255, 255, 255);
    for (const QPoint at : {QPoint(120, 40), QPoint(120, 70)})
        VERIFY_PIXEL(picture, at, 255, 0, 0, 255);
    for (const QPoint at : {QPoint(120, 30), QPoint(75, 30), QPoint(90, 45), QPoint(80, 45)})
        VERIFY_PIXEL(picture, at, 0, 0, 0, 0);
}

void TestProceduralRender::instanceColours_data()
{
    QTest::addColumn<QString>("shader");
    QTest::newRow("unlit") << "drift.unlit";
    QTest::newRow("wireframe") << "drift.wireframe";
}

void TestProceduralRender::instanceColours()
{
    QFETCH(QString, shader);
    // The colour of the clone, whether or not the vertices have their own, and theirs again without it.
    Stage stage;
    play(stage, QStringLiteral(R"(
        local function tile(green)
            local t = geo.grid(20, 20)
            return green and t:set("color", buf.new("vec4", 4):fill({0, 1, 0, 1})) or t
        end
        local places = clone.linear(2, {40, 0, 0})
        local colours = buf.from({{1, 0, 0, 1}, {0, 0, 1, 1}})
        local uniforms = "%1" == "drift.wireframe" and {width = 60} or {}
        for i, mesh in ipairs({tile(), tile(true)}) do
            scene:add(mesh:instances(places, colours), "%1", uniforms, {transform = mat.translate(i * 80 - 60, 25, 0)})
        end
        scene:add(tile(true):instances(places), "%1", uniforms, {transform = mat.translate(20, 65, 0)})
        scene:add(tile():instances(places), "%1", uniforms, {transform = mat.translate(100, 65, 0)})
    )").arg(shader).toStdString());
    const QImage picture = stage.render().color;
    for (const int x : {20, 100}) {
        VERIFY_PIXEL(picture, QPoint(x, 25), 255, 0, 0, 255);
        VERIFY_PIXEL(picture, QPoint(x + 40, 25), 0, 0, 255, 255);
    }
    VERIFY_PIXEL(picture, QPoint(20, 65), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, QPoint(60, 65), 0, 255, 0, 255);
    VERIFY_PIXEL(picture, QPoint(100, 65), 255, 255, 255, 255);
}

void TestProceduralRender::entryTransform_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("mesh");
    QTest::addColumn<QString>("matrix");
    QTest::addColumn<QString>("state");
    const QString turned = QStringLiteral("mat.rotate(0.5, 0.7, 0.3) * mat.scale(1.8, 0.7, 1.2)");
    const QString mirrored = QStringLiteral("mat.rotate(0.5, 0.7, 0.3) * mat.scale(-1.8, 0.7, 1.2)");
    const QString ball = QStringLiteral("geo.sphere(18, 24, 12)");
    for (const char *mode : {"world", "own", "orbit", "moved"})
        QTest::addRow("%s", mode) << QString(mode) << ball << turned << QString();
    QTest::newRow("box") << "world" << "geo.box(30, 30, 30)" << turned << "";
    QTest::newRow("mirrored") << "world" << ball << mirrored << "";
    QTest::newRow("mirrored, back faces culled") << "world" << ball << mirrored << "cull = 'back'";
    QTest::newRow("mirrored, front faces culled") << "world" << ball << mirrored << "cull = 'front'";
    QTest::newRow("turned, front faces culled") << "world" << ball << turned << "cull = 'front'";
    QTest::newRow("open, seen from behind") << "world" << "geo.grid(40, 40)" << "mat.rotate(0, 2.8, 0)" << "";
    QTest::newRow("flattened") << "world" << ball << "mat.scale(1.5, 1, 0)" << "";
    QTest::newRow("lines") << "world" << "geo.line({{-20, -20, 0}, {20, 0, 5}, {-10, 20, 0}})" << turned << "";
    const QString group = QStringLiteral("GROUP");
    QTest::newRow("instances") << "world" << group << turned << "";
    QTest::newRow("instances, mirrored") << "world" << group << mirrored << "";
}

void TestProceduralRender::entryTransform()
{
    QFETCH(QString, mode);
    QFETCH(QString, mesh);
    QFETCH(QString, matrix);
    QFETCH(QString, state);
    // Shadows on the wall and on itself, once with a map of its own size and once fitted to the bounds,
    // and a mirror that shows the other side.
    const auto draw = [&](bool baked, bool placed) {
        QString add;
        if (mesh == QLatin1String("GROUP")) {
            add = baked ? QStringLiteral("local mesh = geo.sphere(9, 16, 8):instances(buf.from({m * a, m * b}))")
                        : QStringLiteral("local mesh = geo.sphere(9, 16, 8):instances(buf.from({a, b}))");
        } else {
            add = QStringLiteral("local mesh = ") + mesh + (baked ? QStringLiteral(":transform(m)") : QString());
        }
        const QString extra = !baked && placed ? QStringLiteral("transform = m") : QString();
        Stage stage(mode, QSize(W, H) * 2);
        play(stage, QStringLiteral(R"(
            scene:environment{rig = "studio"}
            scene:light{type = "directional", dir = {0.5, 0.3, 1}, shadow = {size = 1024, center = {160, 90, 0}, extent = 160}}
            scene:light{type = "directional", dir = {-0.6, 0.2, 1}, intensity = 0.5, shadow = {size = 2048}}
            scene:target("m")
            scene:pass("m", {target = "m", mirror = {point = {160, 90, 60}, normal = {0, 0, 1}}})
            local m = mat.translate(110, 90, 0) * %1
            local a, b = mat.translate(-12, 0, 0) * mat.scale(1, 2, 1), mat.translate(14, 4, 0) * mat.rotate(0, 0, 1) * mat.scale(1, 1.5, 0.5)
            scene:add(geo.grid(320, 180):transform(mat.translate(160, 90, 60)), "drift.pbr", {roughness = 1}, {castShadow = false})
            %2
            scene:add(mesh, "drift.pbr", {baseColor = {1, 0.4, 0.2}, roughness = 0.4}, {pass = {"main", "m"}, %3; %4})
            scene:add(geo.grid(160, 90):transform(mat.translate(240, 90, 50)), "drift.matcap", nil, {castShadow = false})
        )").arg(matrix, add, state.isEmpty() ? QStringLiteral("blend = 'alpha'") : state, extra).toStdString());
        ProceduralMeshEntry &screen = stage.scene.meshes[2];
        screen.shader = "textured";
        screen.uniforms.clear();
        screen.textures["image"] = "@m";
        return stage.render().color;
    };
    const QImage baked = draw(true, true);
    const QImage moved = draw(false, true);
    QVERIFY(!baked.isNull() && baked.size() == moved.size());
    const int apart = differing(baked, moved, 3);
    QVERIFY2(apart <= baked.width() * baked.height() / 500, qPrintable(QStringLiteral("%1 pixels differ").arg(apart)));
    QVERIFY(differing(baked, draw(false, false), 3) > 30);
}

void TestProceduralRender::entryTransformUploadsNothing()
{
    dropGpuCaches();
    gl::GlRuntime &rt = gl::runtime();
    const auto uploaded = [&rt] {
        size_t count = 0;
        rt.exec([&] { count = rt.procedurals.lru.size(); });
        return count;
    };
    for (int i = 0; i < 5; ++i) {
        Stage stage;
        play(stage, "scene:light{type = 'directional', dir = {0, 0, 1}, shadow = true}\n"
                    "scene:add(geo.sphere(10), 'drift.pbr', nil, {transform = mat.translate(20 + 20 * " + std::to_string(i) + ", 45, 0)})");
        const QImage picture = stage.render().color;
        QVERIFY(picture.pixelColor(20 + 20 * i, 45).alpha() == 255);
        QVERIFY(picture.pixelColor(150, 10).alpha() == 0);
        QCOMPARE(uploaded(), size_t(1));
    }
}

void TestProceduralRender::traceIsNotDrawn()
{
    const auto scene = [](const char *state) {
        Stage stage;
        play(stage, std::string("scene:add(geo.box(9, 9, 9), 'drift.pbr', nil, {") + state + "})");
        ProceduralRequest r = stage.finished();
        auto hashed = std::make_shared<ProceduralScene>(*r.scene);
        hashed->meshHashes = {proceduralMeshHash(*hashed->meshes[0].mesh)};
        r.scene = std::move(hashed);
        return r;
    };
    QVERIFY(procedural3d::sameDrawing(scene("trace = {'a', false, false}"), scene("trace = {'b', mat.scale(2), false}")));
    QVERIFY(!procedural3d::sameDrawing(scene(""), scene("transform = mat.scale(2)")));
}

void TestProceduralRender::lightingInclude()
{
    const QString frag = QStringLiteral(R"(#version 330 core
#include <drift/lighting.glsl>
in vec3 v_world;
out vec4 fragColor;
void main()
{
    vec3 n = vec3(0.0, 0.0, -1.0);
    vec3 diffuse;
    vec3 specular;
    driftLights(v_world, n, n, vec3(0.0), 1.0, diffuse, specular);
    fragColor = vec4(driftStore(diffuse + driftEnvironmentDiffuse(n)), 1.0);
}
)");
    const auto expanded = ProceduralIncludes::expand(frag, QStringLiteral("own.frag"), {});
    QVERIFY(expanded.has_value());
    Stage stage;
    stage.request.shaders.insert(QStringLiteral("own"), {kWorldVert, expanded->source, {}, expanded->files});
    ProceduralLight light = sun({0, 0, 1});
    light.shadow.enabled = false;
    light.color = {0.5f, 0.25f, 0.f};
    stage.scene.lights = {light};
    stage.scene.meshes = {entry(rect(0, 0, 160, 90), "own")};
    const auto check = [&](double ambient) {
        VERIFY_PIXEL(stage.render().color, QPoint(80, 45), clampByte(toSrgb(toLinear(0.5) + ambient)),
                     clampByte(toSrgb(toLinear(0.25) + ambient)), clampByte(toSrgb(ambient)), 255);
    };
    check(0.15);
    stage.scene.environment.intensity = 2.f;
    check(0.3);
}

void TestProceduralRender::lightingIncludeIsUnchangedWithoutSceneLights()
{
    const auto expanded =
        ProceduralIncludes::expand(QStringLiteral("#include <drift/lighting.glsl>\n"), QStringLiteral("x.frag"), {});
    QVERIFY(expanded.has_value());
    QString source = expanded->source;
    static const QRegularExpression blocks(QStringLiteral("#ifdef DRIFT_SCENE_LIGHTS\n.*?#endif\n"),
                                           QRegularExpression::DotMatchesEverythingOption);
    QCOMPARE(source.count(blocks), 5);
    source.remove(blocks);
    // What the include was before scene lights existed, but for the clamp that keeps the highlight from
    // turning into NaN (lightsBehindTheViewerLeaveNoHoles). A clip no Light clip reaches must keep its picture
    // to the bit, so a change that alters this text is a change to every released 3D scene.
    QCOMPARE(QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256).toHex(),
             QByteArray("8e63b58a29841feef47222ef671a98f620c491b11ec16c8ff3f547b813af658d"));
}

void TestProceduralRender::sceneLightsShineAsTheScripts_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<float>("range");
    QTest::newRow("point") << int(ProceduralLight::Type::Point) << 0.f;
    QTest::newRow("point with a range") << int(ProceduralLight::Type::Point) << 140.f;
    QTest::newRow("directional") << int(ProceduralLight::Type::Directional) << 0.f;
    QTest::newRow("spot") << int(ProceduralLight::Type::Spot) << 0.f;
    QTest::newRow("spot with a range") << int(ProceduralLight::Type::Spot) << 160.f;
}

void TestProceduralRender::sceneLightsShineAsTheScripts()
{
    QFETCH(int, type);
    QFETCH(float, range);
    ProceduralLight light;
    light.type = ProceduralLight::Type(type);
    light.pos = {50, 20, -70};
    light.dir = {30, 25, 70};
    light.color = {1.f, 0.8f, 0.4f};
    light.intensity = 0.8f;
    light.range = range;
    light.cone = 0.5f;
    ProceduralLight own;
    own.type = ProceduralLight::Type::Directional;
    own.dir = {-1, 0, 1};
    own.color = {0.2f, 0.3f, 0.6f};
    SceneLights lights;
    lights.lights.append(sceneLight(light));

    for (const char *material : {"drift.pbr', {roughness = 0.4}", "drift.pbr', {roughness = 0.6, metallic = 1}", "drift.toon'"}) {
        Stage stage;
        play(stage, std::string("scene:add(geo.sphere(35, 48, 24):transform(mat.translate(80, 45, 0)), '") + material + ")");
        const auto withScript = [&](std::vector<ProceduralLight> scripted) {
            Stage s = stage;
            s.scene.lights = std::move(scripted);
            return s;
        };
        const QImage dark = stage.render().color;
        const QImage expected = withScript({light}).render().color;
        QVERIFY(differing(dark, expected, 8) > 500);
        // Two roundings of the same number, and a toon step may move by a pixel.
        const bool toon = QByteArrayView(material).startsWith("drift.toon");
        const int stray = toon ? 20 : 0;
        // The script's cone comes from the shader's cos(), whose precision GLSL leaves open, and the clip's from
        // the CPU's. A cosine off by 5e-4 (which would explain what macOS draws) moves the cone's fade by 1.7 %,
        // which the steep edge of a toon step turns into up to 5 levels.
        const int tolerance = toon && light.type == ProceduralLight::Type::Spot ? 5 : 2;
        const auto matches = [&](const QImage &got, const QImage &want) {
            const int count = differing(got, want, tolerance);
            if (count > stray)
                qWarning("%s: %s", material, qPrintable(difference(got, want, tolerance)));
            return count <= stray;
        };
        QVERIFY(matches(renderLit(stage, lights, SceneLighting::Add), expected));
        // Beside a light of the script's, or in its place.
        const QImage both = withScript({own, light}).render().color;
        QVERIFY(differing(both, expected, 8) > 200);
        QVERIFY(matches(renderLit(withScript({own}), lights, SceneLighting::Add), both));
        QVERIFY(matches(renderLit(withScript({own}), lights, SceneLighting::Replace), expected));
        // At intensity 0 the script's lights are all there is.
        SceneLights out = lights;
        out.lights[0].color = {};
        QVERIFY(matches(renderLit(withScript({own}), out, SceneLighting::Add), withScript({own}).render().color));
    }
}

// With a light where the viewer is, dot(v, h) is 1 but for rounding, and a little above it is a pixel of NaN.
void TestProceduralRender::lightsBehindTheViewerLeaveNoHoles()
{
    Stage stage;
    play(stage, "scene:environment{intensity = 0}\n"
                "scene:add(geo.grid(400, 400):transform(mat.translate(80, 45, 0)), 'drift.pbr', {roughness = 0.5})\n"
                "scene:add(geo.sphere(30, 48, 24):transform(mat.translate(80, 45, -40)), 'drift.pbr', {roughness = 0.5})");
    const QVector3D eye = stage.eye();
    ProceduralLight light;
    light.pos = {eye.x(), eye.y(), eye.z()};
    light.intensity = 0.5f;
    const auto holes = [](const QImage &image) {
        int count = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x)
                count += image.pixelColor(x, y).red() < 40;
        }
        return count;
    };
    SceneLights lights;
    lights.lights.append(sceneLight(light));
    QCOMPARE(holes(renderLit(stage, lights, SceneLighting::Replace)), 0);
    stage.scene.lights = {light};
    QCOMPARE(holes(stage.render().color), 0);
}

void TestProceduralRender::sceneLightVariantsAreCompiledOnDemand()
{
    gl::runtime().exec([] { gl::runtime().userPrograms.clear(); });
    Stage stage;
    play(stage, "scene:add(geo.sphere(30, 24, 12):transform(mat.translate(50, 45, 0)), 'drift.pbr')\n"
                "scene:add(geo.sphere(20, 24, 12):transform(mat.translate(120, 45, 0)), 'drift.unlit')");
    stage.request.sourceHash = "tst_proceduralrender-variants";
    const QString package = QString::fromStdString(stage.request.sourceHash);
    stage.scene.meshes.push_back(flat(rect(0, 0, 20, 20), {1, 0, 0, 1}));

    const QImage before = stage.render().color;
    QCOMPARE(programsOf(QStringLiteral("drift")), (QStringList{"drift.pbr", "drift.unlit"}));
    QCOMPARE(programsOf(package), QStringList{"flat"});

    ProceduralLight light;
    light.pos = {50, 45, -90};
    SceneLights lights;
    lights.lights.append(sceneLight(light));
    const QImage lit = renderLit(stage, lights, SceneLighting::Add);
    QVERIFY(differing(before, lit, 8) > 500);
    // The two that take no light are the programs they were.
    QCOMPARE(programsOf(QStringLiteral("drift")), (QStringList{"drift.pbr", "drift.pbr+scene", "drift.unlit"}));
    QCOMPARE(programsOf(package), QStringList{"flat"});
    VERIFY_PIXEL(lit, QPoint(10, 10), 255, 0, 0, 255);
    QCOMPARE(lit.pixel(120, 45), before.pixel(120, 45));
    // And the plain programs were left as they are.
    QCOMPARE(stage.render().color, before);

    // Lit from the first frame on, a shader costs one compile either way.
    gl::runtime().exec([] { gl::runtime().userPrograms.clear(); });
    QCOMPARE(renderLit(stage, lights, SceneLighting::Add), lit);
    QCOMPARE(programsOf(QStringLiteral("drift")), (QStringList{"drift.pbr+scene", "drift.unlit"}));
    QCOMPARE(programsOf(package), QStringList{"flat"});
}

void TestProceduralRender::environmentClipReplacesTheScripts()
{
    for (const char *material : {"drift.pbr', {roughness = 0.2, metallic = 1}", "drift.pbr', {roughness = 0.7}"}) {
        Stage stage;
        play(stage, std::string("scene:add(geo.sphere(35, 48, 24):transform(mat.translate(80, 45, 0)), '") + material + ")");
        stage.scene.lights = {lamp({40, 0, -120}, {0.3f, 0.3f, 1}, 1.f)};
        stage.scene.lights[0].intensity = 0.2f;
        const auto within = [&](ProceduralEnvironment::Rig rig, float intensity) {
            Stage s = stage;
            s.scene.environment = {rig, intensity};
            return s;
        };
        const QImage own = within(ProceduralEnvironment::Rig::Even, 1.f).render().color;
        for (const EnvironmentRig rig : {EnvironmentRig::Even, EnvironmentRig::Studio, EnvironmentRig::ThreePoint, EnvironmentRig::Sunset}) {
            SceneLights lights;
            lights.environment = {true, rig, 0.8f, {}};
            const QImage want = within(ProceduralEnvironment::Rig(int(rig)), 0.8f).render().color;
            // No Light clip is on, so the script's lights stay in either mode.
            for (const SceneLighting mode : {SceneLighting::Add, SceneLighting::Replace})
                QCOMPARE(differing(renderLit(within(ProceduralEnvironment::Rig::Even, 1.f), lights, mode), want, 1), 0);
            QVERIFY(rig == EnvironmentRig::Even || differing(own, want, 8) > 500);

            // Turned about the vertical axis, and by a transform layer the other way.
            QMatrix4x4 turn;
            turn.rotate(70.f, 0.f, 1.f, 0.f);
            lights.environment.turn = turn.transposed().toGenericMatrix<3, 3>();
            const QImage turned = renderLit(stage, lights, SceneLighting::Add);
            QVERIFY(rig == EnvironmentRig::Even || differing(turned, want, 8) > 300);
            QCOMPARE(differing(renderLit(stage, lights, SceneLighting::Add, turn), want, 2), 0);
        }
    }
}

void TestProceduralRender::environmentAverageMatchesTheRigs()
{
    // Every way a surface can face, unrolled over the canvas.
    const QString frag = QStringLiteral(R"(#version 330 core
#include <drift/lighting.glsl>
in vec3 v_world;
out vec4 fragColor;
void main()
{
    vec2 a = v_world.xy * vec2(6.28318531 / 160.0, 3.14159265 / 90.0);
    fragColor = vec4(driftEnvironmentDiffuse(vec3(sin(a.y) * cos(a.x), cos(a.y), sin(a.y) * sin(a.x))) * 0.5, 1.0);
}
)");
    const auto expanded = ProceduralIncludes::expand(frag, QStringLiteral("own.frag"), {});
    QVERIFY(expanded.has_value());
    Stage stage;
    stage.request.sourceHash = "tst_proceduralrender-average";
    stage.request.shaders.insert(QStringLiteral("own"), {kWorldVert, expanded->source, {}, expanded->files});
    stage.scene.meshes = {entry(rect(0, 0, 160, 90), "own")};
    for (const EnvironmentRig rig : {EnvironmentRig::Even, EnvironmentRig::Studio, EnvironmentRig::ThreePoint, EnvironmentRig::Sunset}) {
        SceneLights lights;
        lights.environment = {true, rig, 1.f, {}};
        const QImage image = renderLit(stage, lights, SceneLighting::Add);
        QVector3D sum;
        double weights = 0.0;
        for (int y = 0; y < image.height(); ++y) {
            const float weight = std::sin(float((y + 0.5) / image.height() * M_PI));
            for (int x = 0; x < image.width(); ++x) {
                const QColor c = image.pixelColor(x, y);
                sum += QVector3D(c.redF(), c.greenF(), c.blueF()) * 2.f * weight;
                weights += weight;
            }
        }
        const QVector3D got = sum / float(weights);
        const QVector3D want = lights.environment.average();
        QVERIFY2((got - want).length() < 0.006f,
                 qPrintable(QStringLiteral("rig %1: %2 %3 %4, not %5 %6 %7").arg(int(rig)).arg(got.x()).arg(got.y()).arg(got.z())
                                .arg(want.x()).arg(want.y()).arg(want.z())));
    }
}

void TestProceduralRender::brokenSceneLightVariantFallsBack()
{
    // Its own name for a function that only the variant brings along.
    const QString frag = QStringLiteral(R"(#version 330 core
#include <drift/lighting.glsl>
in vec3 v_world;
out vec4 fragColor;
vec3 driftSceneLightSum(vec3 p) { return p; }
void main()
{
    vec3 n = vec3(0.0, 0.0, -1.0);
    vec3 diffuse;
    vec3 specular;
    driftLights(v_world, n, n, vec3(0.0), 1.0, diffuse, specular);
    fragColor = vec4(driftStore(diffuse) + driftSceneLightSum(vec3(0.0)), 1.0);
}
)");
    const auto expanded = ProceduralIncludes::expand(frag, QStringLiteral("own.frag"), {});
    QVERIFY(expanded.has_value());
    Stage stage;
    stage.request.sourceHash = "tst_proceduralrender-broken";
    stage.request.shaders.insert(QStringLiteral("own"), {kWorldVert, expanded->source, {}, expanded->files});
    ProceduralLight light = sun({0, 0, 1});
    light.shadow.enabled = false;
    light.color = {0.5f, 0.25f, 0.f};
    stage.scene.lights = {light};
    stage.scene.meshes = {entry(rect(0, 0, 160, 90), "own")};
    const QImage plain = stage.render().color;
    VERIFY_PIXEL(plain, QPoint(80, 45), 128, 64, 0, 255);
    const ProceduralDiagnostics &diagnostics = ProceduralDiagnostics::shared();
    QVERIFY(diagnostics.sceneLightsWarning(stage.request.sourceHash).empty());

    light.color = {1, 1, 1};
    SceneLights lights;
    lights.lights.append(sceneLight(light));
    // With its own lights on, since none of the scene's can take their place.
    for (int frame = 0; frame < 2; ++frame) {
        gl::runtime().exec([] { gl::runtime().userPrograms.clear(); });
        QCOMPARE(renderLit(stage, lights, SceneLighting::Replace), plain);
    }
    const std::string warning = diagnostics.sceneLightsWarning(stage.request.sourceHash);
    QVERIFY2(QString::fromStdString(warning).contains(QLatin1String("driftSceneLightSum")), warning.c_str());
    // The shader itself is fine.
    const auto shaders = diagnostics.shaders(stage.request.sourceHash);
    QVERIFY(shaders.at("own").ok && shaders.at("own:sceneLights").ok);
    // Tried once: the failed variant stays in the cache beside the plain program.
    QCOMPARE(programsOf(QString::fromStdString(stage.request.sourceHash)), (QStringList{"own", "own+scene"}));
}

void TestProceduralRender::motionSamplesKeepTheirOwnLightSpace()
{
    // A wall that a transform layer carries past a spot, seen by a camera that goes with it: the wall holds
    // still in the picture and the light moves over it.
    Stage stage;
    play(stage, "scene:environment{intensity = 0}\n"
                "scene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 0)), 'drift.pbr', {roughness = 1})");
    ProceduralLight light = lamp({80, 45, -100}, {0, 0, 1}, 0.1f);
    SceneLights lights;
    lights.lights.append(sceneLight(light));
    std::vector<QMatrix4x4> spaces(4);
    for (int i = 0; i < 4; ++i)
        spaces[size_t(i)].translate(float(i) * 30.f - 45.f, 0.f);

    const ProceduralRequest request = stage.finished();
    std::vector<gl::ProceduralMotionSample> samples;
    for (const QMatrix4x4 &space : spaces)
        samples.push_back({&request, stage.viewProjection, {}, space});
    const QImage blurred = stage.render(false, [&](gl::GlRuntime &rt, QOpenGLExtraFunctions *f,
                                                   const ProceduralRequest &centre, const QSize &canvas,
                                                   const QMatrix4x4 &viewProjection, gl::GlTarget *depth,
                                                   const std::array<float, 3> &audio) {
        return gl::drawProceduralMotion(rt, f, centre, samples, canvas, viewProjection, depth, audio,
                                        {&lights, {}, SceneLighting::Add});
    }).color;
    std::vector<QImage> stills;
    for (const QMatrix4x4 &space : spaces)
        stills.push_back(renderLit(stage, lights, SceneLighting::Add, space));
    for (const int x : {35, 65, 80, 95, 125}) {
        double sum = 0.0;
        for (const QImage &still : stills)
            sum += still.pixelColor(x, 45).red() / 4.0;
        const int got = blurred.pixelColor(x, 45).red();
        QVERIFY2(std::abs(got - sum) <= 3.0, qPrintable(QStringLiteral("x %1: %2, samples %3").arg(x).arg(got).arg(sum)));
    }
    // Each sample lights one of the four spots, and none lights the middle.
    QVERIFY(blurred.pixelColor(35, 45).red() > 50 && blurred.pixelColor(80, 45).red() < 10);
}

void TestProceduralRender::packageWithoutShaders()
{
    QTemporaryDir root;
    const QDir dir(root.filePath(QStringLiteral("ball")));
    QVERIFY(QDir().mkpath(dir.path()));
    const auto write = [&dir](const char *name, const char *text) {
        QFile file(dir.filePath(QLatin1String(name)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    write("procedural.json", R"({"id": "test.ball", "displayName": "Ball"})");
    write("main.lua", R"(
        scene:environment{rig = "studio", intensity = 0.4}
        scene:light{type = "directional", dir = {1, 0, 1}, shadow = {size = 1024}}
        scene:add(geo.grid(160, 90):transform(mat.translate(80, 45, 40)), "drift.clay")
        scene:add(geo.sphere(8, 48, 24):transform(mat.translate(80, 45, 0)), "drift.gold")
    )");
    reloadProceduralCatalog({root.path()});
    const auto restore = qScopeGuard([] { reloadProceduralCatalog(); });

    Stage stage;
    procedural3d::BuildInput input;
    input.source.packageId = QStringLiteral("test.ball");
    input.projectSize = QSizeF(W, H);
    input.projectRect = QRectF(0, 0, W, H);
    input.camera = defaultSceneCamera(QSizeF(W, H));
    input.renderPose = stage.request.pose3d;
    input.projectPose = stage.request.pose3d;
    const auto request = procedural3d::makeProceduralRequest(input);
    QVERIFY(request);
    QCOMPARE(request->shaders.keys(), QStringList{QStringLiteral("drift.pbr")});
    stage.request = *request;
    stage.scene = *request->scene;
    const QImage picture = stage.render().color;
    const QColor ball = picture.pixelColor(77, 45);
    QVERIFY2(ball.red() > ball.blue() + 40, qPrintable(ball.name()));
    const int shade = brightness(picture, stage.pixel(kShade));
    const int lit = brightness(picture, stage.pixel(kLit));
    QVERIFY2(lit * 2 > shade * 3 && shade > 20, qPrintable(QStringLiteral("lit %1, shade %2").arg(lit).arg(shade)));
}

void TestProceduralRender::bloomOffChangesNothing()
{
    // A glow keyed down to nothing, and its threshold and radius, leave the picture as it was.
    const auto picture = [](const char *output) {
        Stage stage;
        play(stage, std::string(output) + " scene:add(geo.grid(60, 40):transform(mat.translate(80, 45, 0)), "
                                          "'drift.unlit', {baseColor = {3, 1, 0.5, 1}})");
        return stage.render().color;
    };
    const QImage plain = picture("scene:output{hdr = true, tonemap = 'aces'}");
    QVERIFY(qAlpha(plain.pixel(80, 45)) == 255);
    QVERIFY(picture("scene:output{tonemap = 'aces', bloom = {amount = 0, threshold = 0.1, radius = 1}}") == plain);

    // A cached picture is redrawn when the glow changes.
    const auto request = [](float amount, float threshold, float radius) {
        ProceduralRequest r = bloomStage(4, amount, threshold, radius).finished();
        auto hashed = std::make_shared<ProceduralScene>(*r.scene);
        hashed->meshHashes = {proceduralMeshHash(*hashed->meshes[0].mesh)};
        r.scene = std::move(hashed);
        return r;
    };
    QVERIFY(procedural3d::sameDrawing(request(1, 1, 0.5f), request(1, 1, 0.5f)));
    QVERIFY(!procedural3d::sameDrawing(request(1, 1, 0.5f), request(0.5f, 1, 0.5f)));
    QVERIFY(!procedural3d::sameDrawing(request(1, 1, 0.5f), request(1, 2, 0.5f)));
    QVERIFY(!procedural3d::sameDrawing(request(1, 1, 0.5f), request(1, 1, 0.25f)));
}

void TestProceduralRender::bloomGlows_data()
{
    QTest::addColumn<bool>("floats");
    QTest::newRow("float targets") << true;
    QTest::newRow("rgba8") << false;
}

void TestProceduralRender::bloomGlows()
{
    QFETCH(bool, floats);
    if (floats && !floatTargets())
        QSKIP("no float targets");
    gl::runtime().exec([&] { gl::runtime().setFloatTargetsDisabledForTest(!floats); });
    const auto restore = qScopeGuard([] { gl::runtime().exec([] { gl::runtime().setFloatTargetsDisabledForTest(false); }); });

    const QPoint inside(160, 90);
    const QPoint near(190, 90); // 10 px right of the square
    const QPoint wide(230, 90);
    const QImage plain = bloomStage(4, 0).render().color;
    QCOMPARE(qAlpha(plain.pixel(near)), 0);
    VERIFY_PIXEL(plain, inside, 255, 255, 255, 255);
    if (floats) {
        const QImage glow = bloomStage(4, 1).render().color;
        const QColor c = glow.pixelColor(near);
        QVERIFY2(c.alpha() > 60, qPrintable(QStringLiteral("alpha %1").arg(c.alpha())));
        // The colour of the square, which is brightest in red.
        QVERIFY2(c.red() > c.green() && c.green() > c.blue(), qPrintable(c.name(QColor::HexArgb)));
        QVERIFY(qAlpha(glow.pixel(5, 5)) <= 2);
        VERIFY_PIXEL(glow, inside, 255, 255, 255, 255);
        // Nothing above the threshold, nothing glows; a wider radius reaches further.
        const QImage below = bloomStage(4, 1, 8).render().color;
        QVERIFY2(differing(below, plain, 1) == 0, qPrintable(difference(below, plain, 1)));
        const int narrow = qAlpha(bloomStage(4, 1, 1, 0.1f).render().color.pixel(wide));
        const int broad = qAlpha(bloomStage(4, 1, 1, 1.f).render().color.pixel(wide));
        QVERIFY2(broad > narrow + 20, qPrintable(QStringLiteral("%1 %2").arg(narrow).arg(broad)));
        QVERIFY(qAlpha(bloomStage(4, 2).render().color.pixel(near)) > c.alpha());
    } else {
        // Eight bits clip the square at 1, which a threshold of 2 keeps out and one of 0.5 lets through.
        const QImage below = bloomStage(4, 1, 2).render().color;
        QVERIFY2(differing(below, plain, 1) == 0, qPrintable(difference(below, plain, 1)));
        const QImage glow = bloomStage(4, 1, 0.5f).render().color;
        QVERIFY2(qAlpha(glow.pixel(near)) > 40, qPrintable(QStringLiteral("alpha %1").arg(qAlpha(glow.pixel(near)))));
        QVERIFY(qAlpha(glow.pixel(5, 5)) <= 2);
    }
}

void TestProceduralRender::bloomFollowsTheMotionBlur()
{
    if (!floatTargets())
        QSKIP("no float targets");
    // A light of 8 for a quarter of the shutter is a steady 2: past a threshold of 1, but not of 4.
    const auto blurred = [](float threshold) {
        std::vector<Stage> samples;
        for (int i = 0; i < 4; ++i)
            samples.push_back(bloomStage(i == 1 ? 8.f : 0.f, 1, threshold));
        return renderMotion(samples[2], samples).color;
    };
    const QPoint near(190, 90);
    QVERIFY2(qAlpha(blurred(4).pixel(near)) <= 1, qPrintable(QString::number(qAlpha(blurred(4).pixel(near)))));
    QVERIFY2(qAlpha(blurred(1).pixel(near)) > 30, qPrintable(QString::number(qAlpha(blurred(1).pixel(near)))));
}

void TestProceduralRender::bloomAtHalfScale()
{
    if (!floatTargets())
        QSKIP("no float targets");
    // The preview draws at half the size. Its glow has to be the export's, scaled down.
    const auto shot = [](float radius, double scale) {
        Stage stage(QStringLiteral("world"), QSize(640, 360), scale);
        stage.scene.output.hdr = stage.scene.output.linear = true;
        stage.scene.output.bloom = {1.f, 1.f, radius};
        stage.scene.meshes = {flat(rect(280, 140, 360, 220), {4, 2, 1, 1}), flat(rect(60, 60, 70, 70), {2, 4, 8, 1})};
        return stage.render().color;
    };
    const QImage half = shot(0.5f, 0.5);
    QCOMPARE(half.size(), QSize(320, 180));
    const QImage full = shot(0.5f, 1.0).convertToFormat(QImage::Format_ARGB32_Premultiplied)
                            .scaled(half.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const auto [largest, count] = premultipliedDifference(full, half, 6);
    qInfo("half against full: largest %d, %d pixels over 6", largest, count);
    // What is left is mostly the edges of the shapes, drawn at another size.
    QVERIFY2(largest <= 32 && count < half.width() * half.height() / 200,
             qPrintable(QStringLiteral("largest %1, %2 pixels").arg(largest).arg(count)));
    // Not a tolerance that anything passes: another radius is far outside it.
    const auto [otherLargest, otherCount] = premultipliedDifference(shot(0.25f, 0.5), half, 6);
    QVERIFY2(otherLargest > 40 && otherCount > 50 * count,
             qPrintable(QStringLiteral("largest %1, %2 pixels").arg(otherLargest).arg(otherCount)));
}

void TestProceduralRender::bloomOnATransparentBackground()
{
    if (!floatTargets())
        QSKIP("no float targets");
    // Past the silhouette the glow covers as much as it is bright, so over black it is the scene on black.
    Stage clear = bloomStage(4, 1.5f);
    Stage onBlack = clear;
    onBlack.scene.meshes.insert(onBlack.scene.meshes.begin(), flat(rect(-200, -200, 520, 380, 50), {0, 0, 0, 1}));
    const QImage glow = clear.render().color;
    const QImage black = onBlack.render().color;
    QCOMPARE(qAlpha(black.pixel(5, 5)), 255);
    QVERIFY(qAlpha(glow.pixel(190, 90)) > 60 && qAlpha(glow.pixel(190, 90)) < 255);
    QVERIFY(qAlpha(glow.pixel(5, 5)) <= 2);
    QCOMPARE(qAlpha(glow.pixel(160, 90)), 255);
    QImage over(glow.size(), QImage::Format_ARGB32_Premultiplied);
    over.fill(Qt::black);
    QPainter(&over).drawImage(0, 0, glow);
    const auto [largest, count] = premultipliedDifference(over, black, 3);
    QVERIFY2(count == 0, qPrintable(QStringLiteral("largest %1, %2 pixels").arg(largest).arg(count)));
}

void TestProceduralRender::neonGlowsInAGraph()
{
    if (!floatTargets())
        QSKIP("no float targets");
    const auto drawn = [](double bloom) {
        const QByteArray json = QStringLiteral(R"({"format": 1, "nodes": [
            {"id": "ball", "type": "sphere", "inputs": {"radius": 20}},
            {"id": "tube", "type": "pbr", "options": {"preset": "drift.neon"}},
            {"id": "painted", "type": "set_material"},
            {"id": "out", "type": "output", "inputs": {"bloom": %1}}], "links": [
            {"from": "ball.geometry", "to": "painted.geometry"}, {"from": "tube.material", "to": "painted.material"},
            {"from": "painted.geometry", "to": "out.geometry"}]})")
                                    .arg(bloom)
                                    .toUtf8();
        const scenegraph::ParseResult parsed = scenegraph::parseScene(json);
        const scenegraph::CompileResult compiled = scenegraph::compile(parsed.doc, {});
        if (!parsed.ok() || !compiled.ok())
            return QImage();
        Stage stage;
        play(stage, compiled.lua.toStdString());
        return stage.render().color;
    };
    const QImage plain = drawn(0);
    const QImage glowing = drawn(1);
    QVERIFY(!plain.isNull() && !glowing.isNull());
    const QPoint past(108, 45); // 8 px beside the ball, which a graph puts in the middle
    QCOMPARE(qAlpha(plain.pixel(past)), 0);
    const QColor c = glowing.pixelColor(past);
    // drift.neon's pink.
    QVERIFY2(c.alpha() > 40 && c.red() > c.green() && c.blue() > c.green(), qPrintable(c.name(QColor::HexArgb)));
}


QTEST_MAIN(TestProceduralRender)
#include "tst_proceduralrender.moc"
