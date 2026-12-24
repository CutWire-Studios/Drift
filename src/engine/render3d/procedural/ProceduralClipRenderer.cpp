#include "engine/render3d/procedural/ProceduralClipRenderer.h"

#include "core/effects/Effect.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/procedurals/ProceduralAssets.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralMaterialShaders.h"
#include "engine/procedural/ProceduralCamera.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralSceneCache.h"

#include <QColor>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace drift::procedural3d {

namespace {

std::vector<double> colorComponents(const QString &hex, bool alpha)
{
    const QColor c = hex.size() == 9 ? QColor(hex.left(7)) : QColor(hex);
    std::vector<double> v{c.redF(), c.greenF(), c.blueF()};
    if (alpha)
        v.push_back(hex.size() == 9 ? double(hex.right(2).toInt(nullptr, 16)) / 255.0 : 1.0);
    return v;
}

// The script's `params`: one entry per manifest param, typed by what the param is.
ProceduralParams scriptParams(const ProceduralPackage &pkg, const QMap<QString, QVariant> &values)
{
    ProceduralParams out;
    for (const EffectParamSpec &spec : pkg.parameters) {
        const QString &key = spec.key;
        const std::string name = key.toStdString();
        const auto number = [&values](const QString &k) { return values.value(k).toDouble(); };
        if (spec.isBoolean()) {
            out[name] = ProceduralParam::fromBool(values.value(key).toBool());
        } else if (spec.isColor()) {
            out[name] = ProceduralParam::fromVector(colorComponents(values.value(key).toString(), spec.alpha));
        } else if (spec.isVec2()) {
            out[name] = ProceduralParam::fromVector({number(key + QLatin1String(".x")), number(key + QLatin1String(".y"))});
        } else if (spec.isRegion()) {
            out[name] = ProceduralParam::fromVector({number(key + QLatin1String(".x")), number(key + QLatin1String(".y")),
                                                     number(key + QLatin1String(".w")), number(key + QLatin1String(".h"))});
        } else if (values.value(key).typeId() == QMetaType::QString) {
            out[name] = ProceduralParam::fromString(values.value(key).toString().toStdString());
        } else {
            out[name] = ProceduralParam::fromNumber(number(key));
        }
    }
    return out;
}

void report(const QString &clipId, const QString &packageId, std::shared_ptr<const ProceduralScene> scene,
            const std::string &error)
{
    ProceduralClipReport r;
    r.packageId = packageId.toStdString();
    r.scene = std::move(scene);
    r.error = error;
    ProceduralDiagnostics::shared().setClip(clipId.toStdString(), std::move(r));
}

int frameAt(TimeUs sourceTimeUs, int frameRate)
{
    return int(std::llround(double(sourceTimeUs) / 1'000'000.0 * std::max(1, frameRate)));
}

// same(): field by field. The structured bindings stop compiling when a struct gains a field.
bool same(const ProceduralShadow &a, const ProceduralShadow &b)
{
    const auto fields = [](const ProceduralShadow &s) {
        const auto &[enabled, size, bias, hasBounds, center, extent] = s;
        return std::tie(enabled, size, bias, hasBounds, center, extent);
    };
    return fields(a) == fields(b);
}

bool same(const ProceduralLight &a, const ProceduralLight &b)
{
    const auto fields = [](const ProceduralLight &l) {
        const auto &[type, pos, dir, color, intensity, range, cone, shadow] = l;
        return std::tie(type, pos, dir, color, intensity, range, cone);
    };
    return fields(a) == fields(b) && same(a.shadow, b.shadow);
}

bool same(const ProceduralSceneCamera &a, const ProceduralSceneCamera &b)
{
    const auto fields = [](const ProceduralSceneCamera &c) {
        const auto &[eye, target, up, fov, nearPlane, farPlane] = c;
        return std::tie(eye, target, up, fov, nearPlane, farPlane);
    };
    return fields(a) == fields(b);
}

bool same(const ProceduralTarget &a, const ProceduralTarget &b)
{
    const auto fields = [](const ProceduralTarget &t) {
        const auto &[name, scale, width, height, format, depth] = t;
        return std::tie(name, scale, width, height, format, depth);
    };
    return fields(a) == fields(b);
}

bool same(const ProceduralPass &a, const ProceduralPass &b)
{
    const auto fields = [](const ProceduralPass &p) {
        const auto &[name, stage, target, camera, clear] = p;
        return std::tie(name, stage, target, clear);
    };
    const auto cameraFields = [](const ProceduralPassCamera &c) {
        const auto &[kind, point, normal, look, orthoWidth, orthoHeight, view, proj] = c;
        return std::tie(kind, point, normal, orthoWidth, orthoHeight, view, proj);
    };
    return fields(a) == fields(b) && cameraFields(a.camera) == cameraFields(b.camera)
           && same(a.camera.look, b.camera.look);
}

bool same(const ProceduralEnvironment &a, const ProceduralEnvironment &b)
{
    const auto fields = [](const ProceduralEnvironment &e) {
        const auto &[rig, intensity] = e;
        return std::tie(rig, intensity);
    };
    return fields(a) == fields(b);
}

bool same(const ProceduralOutput &a, const ProceduralOutput &b)
{
    const auto fields = [](const ProceduralOutput &o) {
        const auto &[hdr, linear, tonemap, exposure, bloom] = o;
        return std::tie(hdr, linear, tonemap, exposure, bloom.amount, bloom.threshold, bloom.radius);
    };
    return fields(a) == fields(b);
}

// All but the mesh, which ProceduralScene::meshHashes speaks for, and the trace, which is not drawn.
bool same(const ProceduralMeshEntry &a, const ProceduralMeshEntry &b)
{
    const auto fields = [](const ProceduralMeshEntry &e) {
        const auto &[mesh, shader, uniforms, textures, state, transform, trace] = e;
        return std::tie(shader, uniforms, textures, transform);
    };
    const auto stateFields = [](const ProceduralDrawState &s) {
        const auto &[passes, blend, depthWrite, depthTest, cull, castShadow] = s;
        return std::tie(passes, blend, depthWrite, depthTest, cull, castShadow);
    };
    return fields(a) == fields(b) && stateFields(a.state) == stateFields(b.state);
}

template <typename T>
bool same(const std::vector<T> &a, const std::vector<T> &b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const T &x, const T &y) { return same(x, y); });
}

bool same(const ProceduralScene &a, const ProceduralScene &b)
{
    return a.meshHashes == b.meshHashes && same(a.meshes, b.meshes) && same(a.lights, b.lights)
           && a.hasCamera == b.hasCamera && (!a.hasCamera || same(a.camera, b.camera))
           && same(a.targets, b.targets) && same(a.passes, b.passes) && same(a.output, b.output)
           && same(a.environment, b.environment);
}

// u_time or u_timeUs in a shader the scene draws with.
bool readsTime(const ProceduralRequest &request)
{
    return std::any_of(request.scene->meshes.begin(), request.scene->meshes.end(), [&](const ProceduralMeshEntry &entry) {
        const auto pair = request.shaders.constFind(QString::fromStdString(entry.shader));
        return pair != request.shaders.constEnd()
               && (pair->vert.contains(QLatin1String("u_time")) || pair->frag.contains(QLatin1String("u_time")));
    });
}

} // namespace

bool sameDrawing(const ProceduralRequest &a, const ProceduralRequest &b)
{
    return (a.scene == b.scene || same(*a.scene, *b.scene)) && a.uniforms == b.uniforms
           && (a.ownCamera() || (a.model == b.model && a.pose3d.perspective == b.pose3d.perspective))
           && (a.sourceTimeUs == b.sourceTimeUs || !readsTime(a));
}

ProceduralCameraInput cameraInputFor(const SceneCamera3d &camera, const QSizeF &projectSize)
{
    ProceduralCameraInput in;
    const QMatrix4x4 rotation = sceneCameraRotation(camera);
    const auto axis = [&rotation](float x, float y, float z) {
        const QVector3D v = rotation.mapVector(QVector3D(x, y, z));
        return std::array<float, 3>{v.x(), v.y(), v.z()};
    };
    const QVector3D eye = sceneCameraEye(camera);
    in.eye = {eye.x(), eye.y(), eye.z()};
    in.right = axis(1.f, 0.f, 0.f);
    in.up = axis(0.f, -1.f, 0.f); // the camera's +Y points down the image; scripts want world "up"
    in.forward = axis(0.f, 0.f, 1.f);
    in.fov = float(fovFromZoom(camera.zoom, projectSize.height()) * M_PI / 180.0);
    in.nearPlane = float(std::max(1.0, camera.zoom * kClipNearFraction));
    in.farPlane = 100000.f;
    const std::array<float, 3> target{in.eye[0] + in.forward[0], in.eye[1] + in.forward[1], in.eye[2] + in.forward[2]};
    in.view = proceduralcam::lookAt(in.eye, target, in.up);
    in.proj = proceduralcam::perspective(in.fov, float(projectSize.width() / std::max(1.0, projectSize.height())),
                                         in.nearPlane, in.farPlane);
    return in;
}

ProceduralEvalRequest makeEvalRequest(const ProceduralPackage &pkg, const QMap<QString, QVariant> &parameters,
                                      TimeUs sourceTimeUs, int frameRate, const QSizeF &projectSize,
                                      const SceneCamera3d &camera, int seed, bool exporting,
                                      QMap<QString, QVariant> *resolved)
{
    // The manifest's params follow the effect schema, so the effect resolver does the defaults and
    // the colour / bool / int clean-up for us.
    EffectPresetEntry def;
    def.meta.parameters = pkg.parameters;
    Effect holder;
    holder.parameters = parameters;
    const QMap<QString, QVariant> values = resolvedEffectParameters(holder, def);
    if (resolved)
        *resolved = values;

    ProceduralEvalRequest eval;
    eval.source = pkg.luaSource.toStdString();
    eval.sourceHash = pkg.sourceHash.toStdString();
    // The meshes of texts follow the installed fonts, which sourceHash knows nothing of.
    if (!pkg.texts.isEmpty())
        eval.sourceHash += '@' + std::to_string(fontRegistryGeneration());
    eval.assets = proceduralAssetSet(pkg);
    eval.shaders.emplace();
    for (auto it = pkg.shaders.keyBegin(); it != pkg.shaders.keyEnd(); ++it)
        eval.shaders->push_back(it->toStdString());
    eval.params = scriptParams(pkg, values);
    eval.time = double(sourceTimeUs) / 1'000'000.0;
    eval.frame = frameAt(sourceTimeUs, frameRate);
    eval.seed = seed;
    eval.canvas = {int(std::lround(projectSize.width())), int(std::lround(projectSize.height()))};
    eval.camera = cameraInputFor(camera, projectSize);
    eval.budgets = ProceduralBudgets::forPlatform(exporting);
    if (pkg.maxVertices > 0)
        eval.budgets.maxVertices = std::min(eval.budgets.maxVertices, pkg.maxVertices);
    if (pkg.maxInstances > 0)
        eval.budgets.maxInstances = std::min(eval.budgets.maxInstances, pkg.maxInstances);
    return eval;
}

std::shared_ptr<const ProceduralRequest> makeProceduralRequest(const BuildInput &input)
{
    const ProceduralPackage pkg = proceduralForId(input.source.packageId, input.projectId);
    if (!pkg.valid) {
        const QString why = pkg.id.isEmpty() ? QStringLiteral("procedural package '%1' is not installed")
                                                   .arg(input.source.packageId)
                                             : QStringLiteral("procedural package '%1' is invalid: %2")
                                                   .arg(input.source.packageId, pkg.errorMessage);
        report(input.clipId, input.source.packageId, nullptr, why.toStdString());
        return nullptr;
    }
    if (pkg.codeWithheld) {
        report(input.clipId, input.source.packageId, nullptr, "this 3D scene's code is waiting for permission to run");
        return nullptr;
    }

    QMap<QString, QVariant> values;
    ProceduralEvalRequest eval = makeEvalRequest(pkg, input.source.parameters, input.sourceTimeUs,
                                                 input.frameRate, input.projectSize, input.camera,
                                                 input.source.seed, input.exporting, &values);
    if (input.frameTimeUs)
        eval.frame = frameAt(*input.frameTimeUs, input.frameRate);

    const std::shared_ptr<const ProceduralScene> scene = ProceduralSceneCache::shared().evaluate(eval);
    if (!input.frameTimeUs) {
        report(input.clipId, input.source.packageId, scene,
               proceduralAssetErrors(pkg).join(QLatin1String("; ")).toStdString());
    }
    if (!scene->ok() || (scene->meshes.empty() && !input.frameTimeUs))
        return nullptr;

    auto request = std::make_shared<ProceduralRequest>();
    request->scene = scene;
    request->packageId = pkg.id;
    request->sourceHash = pkg.sourceHash.toStdString();
    request->assetHash = pkg.assetHash.toStdString();
    request->shaders = pkg.shaders;
    for (const ProceduralShaderPair &pair : pkg.shaders) {
        for (const QString *source : {&pair.vert, &pair.frag}) {
            if (source->contains(QLatin1String("u_audioLevel")) || source->contains(QLatin1String("u_audioBass"))
                || source->contains(QLatin1String("u_audioBeat"))) {
                request->usesGlobalAudio = true;
            }
        }
    }
    for (const ProceduralMeshEntry &entry : scene->meshes) {
        const QString shader = QString::fromStdString(entry.shader);
        if (!request->shaders.contains(shader)) {
            if (const ProceduralShaderPair *builtin = builtinProceduralShader(shader))
                request->shaders.insert(shader, *builtin);
        }
        for (const auto &[sampler, texture] : entry.textures) {
            if (texture.starts_with('@'))
                continue;
            const QString name = QString::fromStdString(texture);
            if (request->textures.contains(name))
                continue;
            const QImage image = proceduralTexture(pkg, name);
            if (!image.isNull())
                request->textures.insert(name, image);
        }
    }
    request->uniforms = values;
    for (const EffectParamSpec &spec : pkg.parameters) {
        if (spec.isRegion())
            request->regionParams.append(spec.key);
    }
    request->model = clipLocalToWorld(input.projectRect, input.rotation, input.projectPose, input.projectSize);
    request->pose3d = input.renderPose;
    request->renderScale = input.renderScale;
    request->projectSize = QSize(eval.canvas.width, eval.canvas.height);
    request->sourceTimeUs = input.sourceTimeUs;
    request->frameRate = input.frameRate;
    return request;
}

} // namespace drift::procedural3d
