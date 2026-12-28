#include "app/procedural/ProceduralAuthoringService.h"

#include "core/base/Expected.h"
#include "core/project/Project.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/packages/procedurals/ProceduralAssets.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralTrust.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/procedural/ProceduralSceneCache.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace drift {
namespace {

QString failure(ProceduralAuthoringService::Result *r, const char *code, const QString &message)
{
    r->ok = false;
    r->code = QString::fromLatin1(code);
    r->message = message;
    return message;
}

bool bareName(const QString &name)
{
    static const QRegularExpression kName(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,63}$"));
    return kName.match(name).hasMatch();
}

bool validTextName(const QString &name)
{
    const QString suffix = QFileInfo(name).suffix().toLower();
    return bareName(name)
        && (name == QLatin1String("main.lua") || name == ProceduralSceneFile::fileName()
            || suffix == QLatin1String("vert") || suffix == QLatin1String("frag") || suffix == QLatin1String("glsl"));
}

bool validAssetName(const QString &name)
{
    static const QStringList kSuffixes{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                       QStringLiteral("webp"), QStringLiteral("glb")};
    return bareName(name) && kSuffixes.contains(QFileInfo(name).suffix().toLower());
}

// Everything is checked before the first byte is read, against the loader's own limits.
bool checkAssets(const QMap<QString, QString> &assets, ProceduralAuthoringService::Result *r)
{
    if (assets.size() > ProceduralPackageLoader::kMaxAssetFiles) {
        failure(r, "bad_args", QStringLiteral("assets: more than %1 files").arg(ProceduralPackageLoader::kMaxAssetFiles));
        return false;
    }
    qint64 total = 0;
    for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
        if (!validAssetName(it.key())) {
            failure(r, "bad_args",
                    QStringLiteral("assets: \"%1\" must be a bare .png / .jpg / .jpeg / .webp / .glb file name").arg(it.key()));
            return false;
        }
        const QFileInfo source(it.value());
        if (!source.isAbsolute() || !source.isFile()) {
            failure(r, "bad_args", QStringLiteral("assets: \"%1\" needs an absolute path to a file, got \"%2\"")
                                       .arg(it.key(), it.value()));
            return false;
        }
        total += source.size();
        if (total > ProceduralPackageLoader::kMaxAssetBytes) {
            failure(r, "bad_args", QStringLiteral("assets: %1 takes the files over the %2 MiB limit")
                                       .arg(it.key())
                                       .arg(ProceduralPackageLoader::kMaxAssetBytes / (1024 * 1024)));
            return false;
        }
    }
    return true;
}

// QJsonValue's own comparison tells 1 from 1.0 inside an array or object.
bool sameJson(const QJsonValue &a, const QJsonValue &b)
{
    if (a.isArray() && b.isArray()) {
        const QJsonArray x = a.toArray();
        const QJsonArray y = b.toArray();
        return std::equal(x.begin(), x.end(), y.begin(), y.end(), sameJson);
    }
    if (a.isObject() && b.isObject()) {
        const QJsonObject x = a.toObject();
        const QJsonObject y = b.toObject();
        return x.keys() == y.keys()
            && std::ranges::all_of(x.keys(), [&](const QString &key) { return sameJson(x.value(key), y.value(key)); });
    }
    return a == b;
}

// The part of the change that the scene graph of the package in `dir` owns; empty when there is none.
QString graphOwned(const QString &dir, const std::optional<QJsonObject> &manifest, const QMap<QString, QString> &files)
{
    if (files.contains(ProceduralSceneFile::fileName()))
        return ProceduralSceneFile::fileName();
    if (ProceduralSceneFile::state(dir) != ProceduralSceneFile::State::Graph)
        return {};
    if (files.contains(QStringLiteral("main.lua")))
        return QStringLiteral("main.lua");
    if (!manifest)
        return {};
    QFile file(QDir(dir).filePath(QStringLiteral("procedural.json")));
    const QJsonObject current = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    for (const QString &key : {QStringLiteral("parameters"), QStringLiteral("texts")}) {
        if (!sameJson(manifest->value(key), current.value(key)))
            return QStringLiteral("the manifest's ") + key;
    }
    return {};
}

[[nodiscard]] Expected<> writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(bytes) != bytes.size())
        return std::unexpected(QStringLiteral("cannot write %1: %2").arg(path, file.errorString()));
    return {};
}

QJsonArray vec3(const std::array<float, 3> &v)
{
    return {double(v[0]), double(v[1]), double(v[2])};
}

QJsonObject statsJson(const ProceduralScene &scene)
{
    return {{QStringLiteral("meshCount"), double(scene.stats.meshCount)},
            {QStringLiteral("vertexCount"), double(scene.stats.vertexCount)},
            {QStringLiteral("instanceCount"), double(scene.stats.instanceCount)},
            {QStringLiteral("triangleCount"), double(scene.stats.triangleCount)},
            {QStringLiteral("luaBytesPeak"), double(scene.stats.luaBytesPeak)},
            {QStringLiteral("elapsedMs"), scene.stats.elapsedMs}};
}

// Only what differs from the script's defaults, so a scene without any reads as before.
void addDrawState(const ProceduralMeshEntry &entry, QJsonObject *mesh)
{
    QJsonObject textures;
    for (const auto &[sampler, source] : entry.textures)
        textures.insert(QString::fromStdString(sampler), QString::fromStdString(source));
    if (!textures.isEmpty())
        mesh->insert(QStringLiteral("textures"), textures);

    const ProceduralDrawState &state = entry.state;
    if (!state.passes.empty() && state.passes != std::vector<std::string>{"main"}) {
        QJsonArray passes;
        for (const std::string &pass : state.passes)
            passes.append(QString::fromStdString(pass));
        mesh->insert(QStringLiteral("pass"), passes);
    }
    if (state.blend != ProceduralDrawState::Blend::Alpha) {
        mesh->insert(QStringLiteral("blend"),
                     state.blend == ProceduralDrawState::Blend::Add ? QStringLiteral("add") : QStringLiteral("none"));
    }
    if (!state.depthWrite)
        mesh->insert(QStringLiteral("depthWrite"), false);
    if (!state.depthTest)
        mesh->insert(QStringLiteral("depthTest"), false);
    if (state.cull != ProceduralDrawState::Cull::None) {
        mesh->insert(QStringLiteral("cull"),
                     state.cull == ProceduralDrawState::Cull::Back ? QStringLiteral("back") : QStringLiteral("front"));
    }
    if (state.castShadow != (state.blend != ProceduralDrawState::Blend::Add))
        mesh->insert(QStringLiteral("castShadow"), state.castShadow);
    if (entry.hasTransform()) {
        QJsonArray transform;
        for (const float v : entry.transform)
            transform.append(double(v));
        mesh->insert(QStringLiteral("transform"), transform);
    }
}

QJsonObject targetJson(const ProceduralTarget &target)
{
    static const char *const kFormats[] = {"rgba8", "rgba16f", "depth"};
    QJsonObject o{{QStringLiteral("name"), QString::fromStdString(target.name)},
                  {QStringLiteral("format"), QString::fromLatin1(kFormats[int(target.format)])},
                  {QStringLiteral("depth"), target.depth}};
    if (target.width > 0)
        o.insert(QStringLiteral("size"), QJsonArray{target.width, target.height});
    else
        o.insert(QStringLiteral("scale"), target.scale);
    return o;
}

QJsonObject passJson(const ProceduralPass &pass)
{
    static const char *const kCameras[] = {"main", "mirror", "lookAt", "ortho", "matrices"};
    QJsonObject o{{QStringLiteral("name"), QString::fromStdString(pass.name)},
                  {QStringLiteral("stage"),
                   pass.stage == ProceduralPass::Stage::Before ? QStringLiteral("before") : QStringLiteral("after")},
                  {QStringLiteral("camera"), QString::fromLatin1(kCameras[int(pass.camera.kind)])}};
    if (!pass.target.empty())
        o.insert(QStringLiteral("target"), QString::fromStdString(pass.target));
    return o;
}

QStringList toList(const std::vector<std::string> &lines)
{
    QStringList out;
    for (const std::string &line : lines)
        out.append(QString::fromStdString(line));
    return out;
}

// Stages the package into `staging` (existing files first when `base` is a package folder, then the
// requested changes) and writes the manifest with `id` forced.
bool stage(const QString &staging, const QString &base, const QString &id, const std::optional<QJsonObject> &manifest,
           const QMap<QString, QString> &files, const QStringList &removeFiles,
           const QMap<QString, QString> &assets, ProceduralAuthoringService::Result *r)
{
    if (!checkAssets(assets, r))
        return false;
    QDir(staging).removeRecursively();
    if (!QDir().mkpath(staging)) {
        failure(r, "io_error", QStringLiteral("cannot create %1").arg(staging));
        return false;
    }
    QJsonObject body;
    if (!base.isEmpty()) {
        const QFileInfoList existing = QDir(base).entryInfoList(QDir::Files);
        for (const QFileInfo &info : existing) {
            if (info.fileName() == QLatin1String("procedural.json")) {
                QFile f(info.absoluteFilePath());
                if (f.open(QIODevice::ReadOnly))
                    body = QJsonDocument::fromJson(f.readAll()).object();
                continue;
            }
            const QString copy = QDir(staging).filePath(info.fileName());
            if (!QFile::copy(info.absoluteFilePath(), copy)) {
                failure(r, "io_error", QStringLiteral("cannot copy %1").arg(info.absoluteFilePath()));
                return false;
            }
            // An asset's modification time is part of sourceHash: an unchanged one keeps it.
            if (QFile file(copy); validAssetName(info.fileName()) && file.open(QIODevice::ReadWrite))
                file.setFileTime(info.lastModified(), QFileDevice::FileModificationTime);
        }
    }
    if (manifest)
        body = *manifest;
    if (body.isEmpty()) {
        failure(r, "bad_args", QStringLiteral("manifest required"));
        return false;
    }
    body.insert(QStringLiteral("id"), id);

    for (const QString &name : removeFiles) {
        if ((!validTextName(name) && !validAssetName(name)) || name == QLatin1String("main.lua")
            || name == ProceduralSceneFile::fileName()) {
            failure(r, "bad_args", QStringLiteral("remove_files: \"%1\" must be a shader, .glsl or asset file name").arg(name));
            return false;
        }
        QFile::remove(QDir(staging).filePath(name));
    }
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        if (!validTextName(it.key())) {
            failure(r, "bad_args",
                    QStringLiteral("files: \"%1\" must be main.lua or a bare .vert / .frag / .glsl file name").arg(it.key()));
            return false;
        }
        const QByteArray bytes = it.value().toUtf8();
        if (it.key() == ProceduralSceneFile::fileName() && bytes.size() > ProceduralSceneFile::kMaxBytes) {
            failure(r, "bad_args", QStringLiteral("files: scene.json exceeds the %1 KiB limit")
                                       .arg(ProceduralSceneFile::kMaxBytes / 1024));
            return false;
        }
        if (const auto written = writeFile(QDir(staging).filePath(it.key()), bytes); !written) {
            failure(r, "io_error", written.error());
            return false;
        }
    }
    for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
        // Written rather than QFile::copy'd, which keeps the source's time on some platforms: a
        // replaced asset of the same size would then not change sourceHash.
        QFile source(it.value());
        if (!source.open(QIODevice::ReadOnly)) {
            failure(r, "io_error", QStringLiteral("cannot read %1: %2").arg(it.value(), source.errorString()));
            return false;
        }
        if (const auto written = writeFile(QDir(staging).filePath(it.key()), source.readAll()); !written) {
            failure(r, "io_error", written.error());
            return false;
        }
    }
    if (const auto written = writeFile(QDir(staging).filePath(QStringLiteral("procedural.json")),
                                       QJsonDocument(body).toJson(QJsonDocument::Indented));
        !written) {
        failure(r, "io_error", written.error());
        return false;
    }
    return true;
}

QJsonObject modelJson(const std::string &file, const ProceduralModelRig &rig)
{
    QJsonArray animations;
    for (const ProceduralModelAnimation &animation : rig.animations) {
        animations.append(QJsonObject{{QStringLiteral("name"), QString::fromStdString(animation.name)},
                                      {QStringLiteral("duration"), animation.duration}});
    }
    QJsonArray nodes;
    for (const std::string &node : rig.nodes)
        nodes.append(QString::fromStdString(node));
    return {{QStringLiteral("file"), QString::fromStdString(file)},
            {QStringLiteral("animations"), animations},
            {QStringLiteral("nodes"), nodes}};
}

QString untrustedMessage(const QString &id)
{
    return QStringLiteral("%1 came with the project and its code has not been allowed to run on this device. "
                          "The user can allow it with “Run scene code”").arg(id);
}

// Checking or changing a project's package runs its code, and the result becomes the user's own.
// Looks at the files: they may have changed since the catalog read them.
bool mayRun(const QString &id, const QString &packageDir, ProceduralAuthoringService::Result *r)
{
    if (packageDir.isEmpty() || !ProceduralAuthoringService::isProjectDir(packageDir))
        return true;
    if (ProceduralTrust::isTrusted(ProceduralPackageLoader::loadPackage(packageDir, nullptr, {}, /*hashContent=*/true).contentHash))
        return true;
    // So that what the user is asked about is what is on disk now.
    if (!proceduralForId(id).codeWithheld)
        reloadProceduralCatalog();
    failure(r, "untrusted_scene_code", untrustedMessage(id));
    return false;
}

// Loader and assets, then the Lua at t = 0 with default params and camera, then every shader pair, as it is
// and as Light clips need it. Each stage reports into `r` even when an earlier one failed, so one round trip
// shows all the problems. Returns the package's contentHash.
QString validate(const QString &dir, QSize canvas, ProceduralAuthoringService::Result *r)
{
    QString error;
    const ProceduralPackage pkg = ProceduralPackageLoader::loadPackage(dir, &error, {}, /*hashContent=*/true);
    if (!pkg.valid) {
        failure(r, "bad_manifest", error.isEmpty() ? pkg.errorMessage : error);
        r->errors << r->message;
        return {};
    }

    const QStringList assetErrors = proceduralAssetErrors(pkg);
    if (!assetErrors.isEmpty()) {
        r->errors << assetErrors;
        failure(r, "bad_asset", assetErrors.join(QLatin1Char('\n')));
    }
    r->warnings << proceduralAssetWarnings(pkg);

    const QSizeF project(canvas.width(), canvas.height());
    const ProceduralEvalRequest eval = procedural3d::makeEvalRequest(pkg, {}, 0, 30, project, defaultSceneCamera(project), 0, false);
    const ProceduralScene scene = ProceduralEvaluator::evaluate(eval.source, eval.params, eval.time, eval.camera,
                                                                eval.canvas, eval.budgets, eval.frame, eval.seed,
                                                                eval.assets, eval.shaders);
    r->luaLog = toList(scene.log);
    r->stats = statsJson(scene);
    if (!scene.ok()) {
        r->errors << toList(scene.errors);
        if (r->code.isEmpty())
            failure(r, "lua_error", r->errors.join(QLatin1Char('\n')));
    } else {
        if (scene.meshes.empty())
            r->warnings << QStringLiteral("main.lua added no meshes at t = 0 with default params");
    }

    bool compileFailed = false;
    const bool glAvailable = drift::gl::runtime().available();
    for (auto it = pkg.shaders.cbegin(); it != pkg.shaders.cend(); ++it) {
        ProceduralAuthoringService::ShaderReport report;
        report.name = it.key();
        if (glAvailable) {
            QString log;
            bool built = false;
            bool plain = false;
            drift::gl::runtime().exec([&] {
                plain = drift::gl::runtime().compileUserProgram(pkg.sourceHash, it.key(), it.value().vert,
                                                                it.value().frag, &log) != nullptr;
                built = plain
                        && drift::gl::runtime().compileUserProgram(pkg.sourceHash, it.key(), it.value().vert,
                                                                   it.value().frag, &log, /*sceneLit=*/true)
                               != nullptr;
            });
            report.compiled = built;
            report.log = ProceduralAuthoringService::namedShaderLog(log, it.key(), it.value());
            if (!built) {
                compileFailed = true;
                const QString what = plain ? it.key() + QStringLiteral(" with scene lights") : it.key();
                r->errors << QStringLiteral("%1: %2").arg(what, report.log.trimmed());
            }
        }
        r->shaders.append(report);
    }
    r->shaderCheck = !glAvailable ? QStringLiteral("skipped") : compileFailed ? QStringLiteral("failed") : QStringLiteral("ok");
    if (compileFailed && r->code.isEmpty())
        failure(r, "shader_compile_failed", r->errors.join(QLatin1Char('\n')));
    if (r->code.isEmpty())
        r->ok = true;
    return pkg.contentHash;
}

ProceduralAuthoringService::Result install(const QString &id, const QString &folder, const QString &base,
                                           const std::optional<QJsonObject> &manifest,
                                           const QMap<QString, QString> &files, const QStringList &removeFiles,
                                           const QMap<QString, QString> &assets, QSize canvas, bool dryRun)
{
    ProceduralAuthoringService::Result r;
    r.id = id;
    const QString root = ProceduralAuthoringService::installRoot();
    const QString target = folder.isEmpty() ? QString() : QDir(root).filePath(folder);
    r.packageDir = target;
    if (!mayRun(id, base, &r))
        return r;

    const QString staging = QDir(root).filePath(QStringLiteral(".mcp-") + (folder.isEmpty() ? QStringLiteral("check") : folder));
    struct Cleanup
    {
        QString path;
        ~Cleanup() { QDir(path).removeRecursively(); }
    } cleanup{staging};

    if (!stage(staging, base, id.isEmpty() ? QStringLiteral("user.check") : id, manifest, files, removeFiles, assets, &r))
        return r;
    const QString contentHash = validate(staging, canvas, &r);
    if (!r.ok || dryRun)
        return r;
    ProceduralTrust::trust({contentHash});

    const QString previous = QDir(root).filePath(QStringLiteral(".mcp-old-") + folder);
    QDir(previous).removeRecursively();
    const bool replacing = QFileInfo::exists(target);
    if (replacing && !QDir().rename(target, previous)) {
        r.ok = false;
        failure(&r, "io_error", QStringLiteral("cannot move the old %1 aside").arg(target));
        return r;
    }
    if (!QDir().rename(staging, target)) {
        if (replacing)
            QDir().rename(previous, target);
        r.ok = false;
        failure(&r, "io_error", QStringLiteral("cannot move the package into %1").arg(target));
        return r;
    }
    QDir(previous).removeRecursively();

    reloadProceduralCatalog();
    const ProceduralPackage installed = proceduralForId(id);
    if (QDir::cleanPath(installed.packageDir) != QDir::cleanPath(target)) {
        r.warning = QStringLiteral("Installed, but %1 resolves to another package with the same id, which wins "
                                   "the catalog lookup").arg(id);
    }
    return r;
}

} // namespace

QJsonObject ProceduralAuthoringService::Result::toJson() const
{
    QJsonObject o{{QStringLiteral("ok"), ok}};
    if (!id.isEmpty())
        o.insert(QStringLiteral("id"), id);
    if (!ok) {
        o.insert(QStringLiteral("error"), code);
        o.insert(QStringLiteral("detail"), message);
    }
    if (!errors.isEmpty())
        o.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
    if (!warnings.isEmpty())
        o.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(warnings));
    if (!warning.isEmpty())
        o.insert(QStringLiteral("warning"), warning);
    if (!luaLog.isEmpty())
        o.insert(QStringLiteral("log"), QJsonArray::fromStringList(luaLog));
    if (!stats.isEmpty())
        o.insert(QStringLiteral("stats"), stats);
    if (!shaderCheck.isEmpty()) {
        o.insert(QStringLiteral("shaderCheck"), shaderCheck);
        QJsonObject compile;
        for (const ShaderReport &s : shaders)
            compile.insert(s.name, QJsonObject{{QStringLiteral("ok"), s.compiled}, {QStringLiteral("log"), s.log}});
        o.insert(QStringLiteral("shaders"), compile);
        if (shaderCheck == QLatin1String("skipped"))
            o.insert(QStringLiteral("shaderCheckReason"),
                     QStringLiteral("OpenGL is unavailable, so the shaders were not compiled"));
    }
    return o;
}

QJsonObject ProceduralAuthoringService::EvaluateResult::toJson() const
{
    QJsonObject o{{QStringLiteral("ok"), ok}};
    if (!ok && !code.isEmpty()) {
        o.insert(QStringLiteral("error"), code);
        o.insert(QStringLiteral("detail"), message);
    }
    o.insert(QStringLiteral("id"), packageId);
    if (!cameraMode.isEmpty())
        o.insert(QStringLiteral("cameraMode"), cameraMode);
    o.insert(QStringLiteral("cameraRead"), cameraRead);
    o.insert(QStringLiteral("timeRead"), timeRead);
    if (!stats.isEmpty())
        o.insert(QStringLiteral("stats"), stats);
    if (!bounds.isEmpty())
        o.insert(QStringLiteral("bounds"), bounds);
    o.insert(QStringLiteral("meshes"), meshes);
    o.insert(QStringLiteral("lights"), lights);
    if (!models.isEmpty())
        o.insert(QStringLiteral("models"), models);
    if (!targets.isEmpty())
        o.insert(QStringLiteral("targets"), targets);
    if (!passes.isEmpty())
        o.insert(QStringLiteral("passes"), passes);
    if (!output.isEmpty())
        o.insert(QStringLiteral("output"), output);
    if (!environment.isEmpty())
        o.insert(QStringLiteral("environment"), environment);
    if (!camera.isEmpty())
        o.insert(QStringLiteral("camera"), camera);
    o.insert(QStringLiteral("log"), QJsonArray::fromStringList(luaLog));
    o.insert(QStringLiteral("errors"), QJsonArray::fromStringList(errors));
    return o;
}

QString ProceduralAuthoringService::namedShaderLog(const QString &log, const QString &shader,
                                                   const ProceduralShaderPair &pair)
{
    if (pair.vertFiles.isEmpty() && pair.fragFiles.isEmpty())
        return log;
    // The source number of "1:12(3):" (Mesa), "1(12) :" (NVIDIA) and "ERROR: 1:12:" (ANGLE, Apple).
    static const QRegularExpression kSource(
        QStringLiteral(R"(^[ \t]*(?:(?=\d+(?::\d+\(\d+\):|\(\d+\) :))|(?:ERROR|WARNING): (?=\d+:\d+:))(\d+))"),
        QRegularExpression::MultilineOption);
    const auto fileName = [&shader](const QStringList &files, qsizetype number, QLatin1StringView suffix) {
        if (files.isEmpty())
            return number == 0 ? shader + suffix : QString();
        return files.value(number);
    };

    QString out;
    qsizetype copied = 0;
    for (auto it = kSource.globalMatch(log); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const qsizetype number = match.captured(1).toLongLong();
        QStringList names{fileName(pair.vertFiles, number, QLatin1StringView(".vert")),
                          fileName(pair.fragFiles, number, QLatin1StringView(".frag"))};
        names.removeAll(QString());
        names.removeDuplicates();
        if (names.isEmpty())
            continue;
        out += QStringView(log).mid(copied, match.capturedStart(1) - copied);
        out += names.join(QStringLiteral(" or "));
        copied = match.capturedEnd(1);
    }
    out += QStringView(log).mid(copied);
    return out;
}

QString ProceduralAuthoringService::userRoot()
{
    return ProceduralPackageStore::libraryRoot();
}

QString ProceduralAuthoringService::installRoot()
{
    const QString root = activeProceduralRoot();
    return root.isEmpty() ? userRoot() : root;
}

QString ProceduralAuthoringService::normalizeSlug(const QString &slug)
{
    static const QRegularExpression kSlug(QStringLiteral("^[a-z0-9_]{1,48}$"));
    QString s = slug.trimmed().toLower();
    if (s.startsWith(QLatin1String("user.")))
        s = s.mid(5);
    return kSlug.match(s).hasMatch() ? s : QString();
}

QString ProceduralAuthoringService::packageDirForId(const QString &id)
{
    return proceduralForId(id).packageDir;
}

bool ProceduralAuthoringService::isUserDir(const QString &packageDir)
{
    return isProjectDir(packageDir)
        || (!packageDir.isEmpty()
            && QDir::cleanPath(packageDir).startsWith(QDir::cleanPath(userRoot()) + QLatin1Char('/')));
}

bool ProceduralAuthoringService::isProjectDir(const QString &packageDir)
{
    const QString root = activeProceduralRoot();
    return !packageDir.isEmpty() && !root.isEmpty()
        && QDir::cleanPath(packageDir).startsWith(QDir::cleanPath(root) + QLatin1Char('/'));
}

ProceduralAuthoringService::Result ProceduralAuthoringService::create(const QString &slug, const QJsonObject &manifest,
                                                                      const QMap<QString, QString> &files, QSize canvas,
                                                                      const QMap<QString, QString> &assets)
{
    const QString clean = normalizeSlug(slug);
    if (clean.isEmpty()) {
        Result r;
        failure(&r, "bad_args", QStringLiteral("slug must be 1-48 of a-z, 0-9, _ (got \"%1\")").arg(slug));
        return r;
    }
    const QString id = QStringLiteral("user.") + clean;
    if (QFileInfo::exists(QDir(installRoot()).filePath(clean)) || hasProcedural(id)) {
        Result r;
        r.id = id;
        failure(&r, "exists", QStringLiteral("%1 already exists - use update_procedural, or pick another slug").arg(id));
        return r;
    }
    return install(id, clean, {}, manifest, files, {}, assets, canvas, false);
}

ProceduralAuthoringService::Result ProceduralAuthoringService::update(const QString &id,
                                                                      const std::optional<QJsonObject> &manifest,
                                                                      const QMap<QString, QString> &files,
                                                                      const QStringList &removeFiles, QSize canvas,
                                                                      const QMap<QString, QString> &assets)
{
    Result r;
    r.id = id;
    const QString dir = packageDirForId(id);
    if (dir.isEmpty()) {
        failure(&r, "not_found", QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id));
        return r;
    }
    if (!isUserDir(dir)) {
        failure(&r, "not_user_procedural",
                QStringLiteral("%1 ships with Drift or an add-on; fork it with create_procedural instead").arg(id));
        return r;
    }
    if (const QString owned = graphOwned(dir, manifest, files); !owned.isEmpty()) {
        failure(&r, "graph_scene",
                QStringLiteral("%1 of %2 comes from its scene graph: use scene_graph_update to change the graph, or "
                               "scene_to_script to turn it into a plain script first").arg(owned, id));
        return r;
    }
    // A library package is changed in the project alone: the library copy is other projects' too.
    const QString folder = ProceduralPackageStore::folderFor(installRoot(), id, QFileInfo(QDir::cleanPath(dir)).fileName());
    return install(id, folder, QDir::cleanPath(dir), manifest, files, removeFiles, assets, canvas, false);
}

ProceduralAuthoringService::Result ProceduralAuthoringService::check(const QString &id,
                                                                     const std::optional<QJsonObject> &manifest,
                                                                     const QMap<QString, QString> &files, QSize canvas,
                                                                     const QMap<QString, QString> &assets)
{
    const QString dir = id.isEmpty() ? QString() : packageDirForId(id);
    return install(id, dir.isEmpty() ? QString() : QFileInfo(QDir::cleanPath(dir)).fileName(), dir, manifest, files,
                   {}, assets, canvas, true);
}

ProceduralAuthoringService::Result ProceduralAuthoringService::checkAccepted(const QString &id)
{
    Result r;
    r.id = id;
    r.ok = mayRun(id, packageDirForId(id), &r);
    return r;
}

ProceduralAuthoringService::Source ProceduralAuthoringService::getSource(const QString &id)
{
    Source s;
    s.id = id;
    const QString dir = packageDirForId(id);
    if (dir.isEmpty()) {
        s.code = QStringLiteral("not_found");
        s.message = QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id);
        return s;
    }
    QFile manifestFile(QDir(dir).filePath(QStringLiteral("procedural.json")));
    if (!manifestFile.open(QIODevice::ReadOnly)) {
        s.code = QStringLiteral("io_error");
        s.message = QStringLiteral("cannot read %1").arg(manifestFile.fileName());
        return s;
    }
    s.manifest = QJsonDocument::fromJson(manifestFile.readAll()).object();
    const QFileInfoList entries = QDir(dir).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo &info : entries) {
        if (!validTextName(info.fileName()))
            continue;
        QFile f(info.absoluteFilePath());
        if (info.fileName() == ProceduralSceneFile::fileName() && info.size() > ProceduralSceneFile::kMaxBytes)
            continue;
        if (f.open(QIODevice::ReadOnly))
            s.files.insert(info.fileName(), QString::fromUtf8(f.readAll()));
    }
    s.assets = proceduralForId(id).assetFiles;
    s.user = isUserDir(dir);
    s.state = ProceduralSceneFile::state(dir);
    s.ok = true;
    return s;
}

ProceduralAuthoringService::Result ProceduralAuthoringService::remove(const QString &id)
{
    Result r;
    r.id = id;
    const QString dir = packageDirForId(id);
    if (dir.isEmpty()) {
        failure(&r, "not_found", QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id));
        return r;
    }
    if (!isUserDir(dir)) {
        failure(&r, "not_user_procedural", QStringLiteral("%1 ships with Drift or an add-on and cannot be deleted").arg(id));
        return r;
    }
    if (!QDir(dir).removeRecursively()) {
        failure(&r, "io_error", QStringLiteral("cannot remove %1").arg(dir));
        return r;
    }
    reloadProceduralCatalog();
    r.ok = true;
    return r;
}

ProceduralAuthoringService::Result ProceduralAuthoringService::saveToLibrary(const QString &id, bool overwrite)
{
    Result r;
    r.id = id;
    const QString dir = packageDirForId(id);
    if (dir.isEmpty()) {
        failure(&r, "not_found", QStringLiteral("No procedural with id %1 - call list_procedurals").arg(id));
        return r;
    }
    if (!isUserDir(dir)) {
        failure(&r, "not_user_procedural", QStringLiteral("%1 ships with Drift or an add-on").arg(id));
        return r;
    }
    if (!isProjectDir(dir)) {
        r.packageDir = dir; // already the library's
        r.ok = true;
        return r;
    }
    // The library is trusted as a whole.
    if (!mayRun(id, dir, &r))
        return r;
    const QString target = QDir(userRoot()).filePath(
        ProceduralPackageStore::folderFor(userRoot(), id, QFileInfo(dir).fileName()));
    if (!overwrite && QFileInfo::exists(target) && !ProceduralPackageStore::samePackage(dir, target)) {
        failure(&r, "exists", QStringLiteral("the library has a different version of %1; pass overwrite:true to replace it").arg(id));
        return r;
    }
    const auto copied = ProceduralPackageStore::copyPackage(dir, userRoot());
    if (!copied) {
        failure(&r, "io_error", copied.error());
        return r;
    }
    r.packageDir = *copied;
    reloadProceduralCatalog();
    r.ok = true;
    return r;
}

int ProceduralAuthoringService::usesInProject(const Project &project, const QString &id)
{
    int count = 0;
    project.forEachTrackList([&](const QList<Track> &tracks) {
        for (const Track &track : tracks) {
            for (const Clip &clip : track.clips)
                count += clip.type == ClipType::Procedural && clip.procedural.packageId == id ? 1 : 0;
        }
    });
    return count;
}

ProceduralAuthoringService::EvaluateResult ProceduralAuthoringService::evaluate(const EvaluateRequest &request)
{
    EvaluateResult out;
    out.packageId = request.packageId;
    const ProceduralPackage pkg = proceduralForId(request.packageId);
    if (!pkg.valid) {
        out.code = QStringLiteral("not_found");
        out.message = pkg.id.isEmpty() ? QStringLiteral("No procedural with id %1 - call list_procedurals").arg(request.packageId)
                                       : QStringLiteral("%1 is invalid: %2").arg(request.packageId, pkg.errorMessage);
        out.errors << out.message;
        return out;
    }
    if (pkg.codeWithheld) {
        out.code = QStringLiteral("untrusted_scene_code");
        out.message = untrustedMessage(request.packageId);
        out.errors << out.message;
        return out;
    }
    const QSizeF project(request.canvas.width(), request.canvas.height());
    const ProceduralEvalRequest eval = procedural3d::makeEvalRequest(
        pkg, request.parameters, secondsToUs(request.timeSeconds), request.frameRate, project,
        request.camera.value_or(defaultSceneCamera(project)), request.seed, false);
    const ProceduralScene scene = ProceduralEvaluator::evaluate(eval.source, eval.params, eval.time, eval.camera,
                                                                eval.canvas, eval.budgets, eval.frame, eval.seed,
                                                                eval.assets, eval.shaders);
    out.luaLog = toList(scene.log);
    out.errors = toList(scene.errors);
    out.stats = statsJson(scene);
    out.cameraRead = scene.cameraRead;
    out.timeRead = scene.timeRead;
    if (eval.assets) {
        for (const auto &[file, rig] : eval.assets->rigs)
            out.models.append(modelJson(file, *rig));
    }
    out.cameraMode = scene.hasCamera ? QStringLiteral("own") : QStringLiteral("world");
    if (!scene.ok()) {
        out.code = QStringLiteral("lua_error");
        out.message = out.errors.join(QLatin1Char('\n'));
        return out;
    }
    if (scene.aabbValid)
        out.bounds = {{QStringLiteral("min"), vec3(scene.aabbMin)}, {QStringLiteral("max"), vec3(scene.aabbMax)}};
    for (const ProceduralMeshEntry &entry : scene.meshes) {
        QJsonArray uniforms;
        for (const auto &[name, values] : entry.uniforms)
            uniforms.append(QString::fromStdString(name));
        QJsonObject mesh{{QStringLiteral("shader"), QString::fromStdString(entry.shader)},
                         {QStringLiteral("vertices"), double(entry.mesh ? entry.mesh->vertexCount() : 0)},
                         {QStringLiteral("instances"), double(entry.instanceCount())},
                         {QStringLiteral("uniforms"), uniforms}};
        addDrawState(entry, &mesh);
        out.meshes.append(mesh);
    }
    static const char *const kTypes[] = {"point", "directional", "spot"};
    for (const ProceduralLight &light : scene.lights) {
        QJsonObject row{{QStringLiteral("type"), QString::fromLatin1(kTypes[int(light.type)])},
                        {QStringLiteral("pos"), vec3(light.pos)},
                        {QStringLiteral("dir"), vec3(light.dir)},
                        {QStringLiteral("color"), vec3(light.color)},
                        {QStringLiteral("intensity"), double(light.intensity)},
                        {QStringLiteral("range"), double(light.range)},
                        {QStringLiteral("cone"), double(light.cone)}};
        if (light.shadow.enabled) {
            QJsonObject shadow{{QStringLiteral("size"), light.shadow.size},
                               {QStringLiteral("bias"), double(light.shadow.bias)}};
            if (light.shadow.hasBounds) {
                shadow.insert(QStringLiteral("center"), vec3(light.shadow.center));
                shadow.insert(QStringLiteral("extent"), double(light.shadow.extent));
            }
            row.insert(QStringLiteral("shadow"), shadow);
        }
        out.lights.append(row);
    }
    for (const ProceduralTarget &target : scene.targets)
        out.targets.append(targetJson(target));
    for (const ProceduralPass &pass : scene.passes)
        out.passes.append(passJson(pass));
    static const char *const kTonemaps[] = {"none", "aces", "agx"};
    if (scene.output.hdr || scene.output.tonemap != ProceduralOutput::Tonemap::None || scene.output.exposure != 1.f) {
        out.output = {{QStringLiteral("hdr"), scene.output.hdr},
                      {QStringLiteral("linear"), scene.output.linear},
                      {QStringLiteral("tonemap"),
                       QString::fromLatin1(kTonemaps[int(scene.output.tonemap)])},
                      {QStringLiteral("exposure"), double(scene.output.exposure)}};
        if (scene.output.bloom.amount > 0.f) {
            out.output.insert(QStringLiteral("bloom"), QJsonObject{{QStringLiteral("amount"), double(scene.output.bloom.amount)},
                                                                  {QStringLiteral("threshold"), double(scene.output.bloom.threshold)},
                                                                  {QStringLiteral("radius"), double(scene.output.bloom.radius)}});
        }
    }
    if (scene.environment.rig != ProceduralEnvironment::Rig::Even) {
        static const char *const kRigs[] = {"", "studio", "three-point", "sunset"};
        out.environment = {{QStringLiteral("rig"), QString::fromLatin1(kRigs[int(scene.environment.rig)])},
                           {QStringLiteral("intensity"), double(scene.environment.intensity)}};
    }
    if (scene.hasCamera) {
        const ProceduralSceneCamera &c = scene.camera;
        out.camera = {{QStringLiteral("eye"), vec3(c.eye)},         {QStringLiteral("target"), vec3(c.target)},
                      {QStringLiteral("up"), vec3(c.up)},           {QStringLiteral("fov"), double(c.fov)},
                      {QStringLiteral("near"), double(c.nearPlane)}, {QStringLiteral("far"), double(c.farPlane)}};
    }
    out.ok = true;
    return out;
}

} // namespace drift
