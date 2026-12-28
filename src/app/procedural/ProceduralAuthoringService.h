#pragma once

#include "engine/packages/procedurals/ProceduralPackageLoader.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>

namespace drift {

class Project;

// Writing, validating and trying out procedural packages. They are written into the open project's
// procedurals/ folder; saveToLibrary copies one to <AppData>/procedurals, where every project can
// use it. Shared by the MCP tools and the Procedural workspace. Stateless; every call is synchronous.
//
// Threading: call from the GUI thread. Writes rescan the process-wide catalog, validation runs the
// Lua on the calling thread (up to the preview deadline, 250 ms) and blocks on the GL thread through
// GlRuntime::exec to compile the shaders, so never call it from the GL thread or from a compositor
// worker. Without OpenGL the shaders are not compiled and shaderCheck is "skipped".
class ProceduralAuthoringService
{
public:
    struct ShaderReport
    {
        QString name;
        bool compiled = false; // false: compile failed, or not attempted (see Result::shaderCheck)
        QString log;           // driver output; empty on a clean build
    };

    struct Result
    {
        bool ok = false;
        // Empty on success. Else one of: bad_args, exists, not_found, not_user_procedural, io_error,
        // bad_manifest, bad_asset, lua_error, shader_compile_failed, graph_scene (update: that part of
        // the package is made by its scene graph), untrusted_scene_code (the package came with the
        // project and its code has not been accepted on this device).
        QString code;
        QString message;
        QString id;         // user.<slug>
        QString packageDir; // where it was (or would have been) installed
        QStringList errors; // one entry per problem: Lua errors, then shader logs prefixed with the shader name
        QStringList warnings;
        QStringList luaLog; // print() output of the validation run
        QList<ShaderReport> shaders;
        QString shaderCheck; // "ok", "skipped" (no OpenGL) or "failed"
        QJsonObject stats;   // meshCount, vertexCount, instanceCount, triangleCount, luaBytesPeak, elapsedMs
        QString warning;     // set when another package with the same id wins the catalog lookup

        QJsonObject toJson() const;
    };

    struct Source
    {
        bool ok = false;
        QString code;
        QString message;
        QString id;
        bool user = false; // lives in the user-writable folder, so update/delete accept it
        QJsonObject manifest;
        QMap<QString, QString> files; // main.lua, scene.json, every shader and .glsl file, by file name
        ProceduralSceneFile::State state = ProceduralSceneFile::State::Script;
        QList<ProceduralAssetFile> assets; // images and models
    };

    struct EvaluateRequest
    {
        QString packageId;
        QMap<QString, QVariant> parameters; // overrides; the manifest defaults fill the rest
        double timeSeconds = 0.0;           // the script's `time`
        int frameRate = 30;
        QSize canvas = QSize(1920, 1080);
        std::optional<SceneCamera3d> camera; // the `camera` global; the default flat camera when unset
        int seed = 0;
    };

    struct EvaluateResult
    {
        bool ok = false;
        QString code;
        QString message;
        QString packageId;
        QString cameraMode; // "world" (draws through the shared scene camera) or "own" (script called scene:camera)
        bool cameraRead = false;
        bool timeRead = false;
        QStringList errors;
        QStringList luaLog;
        QJsonObject stats;
        QJsonObject bounds; // {min:[x,y,z], max:[x,y,z]}; empty when the scene has no geometry
        QJsonArray meshes;  // [{shader, vertices, instances, uniforms:[names], textures?, non-default draw state}]
        QJsonArray lights;
        QJsonArray models;  // [{file, animations:[{name, duration}], nodes:[names]}], of those geo.pose takes
        QJsonArray targets; // these are empty when the script leaves them at the default
        QJsonArray passes;
        QJsonObject output;
        QJsonObject environment;
        QJsonObject camera; // the script's own camera, own mode only

        QJsonObject toJson() const;
    };

    // The user's library.
    static QString userRoot();
    // Where create and update write: the open project's package folder, or the library without one.
    static QString installRoot();
    // Lower-cases, strips a leading "user." and enforces 1-48 of a-z 0-9 _; empty on a bad slug.
    static QString normalizeSlug(const QString &slug);
    static QString packageDirForId(const QString &id);
    // In the open project or the user's library, so it can be edited.
    static bool isUserDir(const QString &packageDir);
    static bool isProjectDir(const QString &packageDir);

    // Driver logs name sources by number once a shader has #includes; puts the file names back. Which
    // half of the pair a log came from is unknown, so an ambiguous number names both files.
    static QString namedShaderLog(const QString &log, const QString &shader, const ProceduralShaderPair &pair);

    // files maps a bare file name to its text: "main.lua", "<name>.vert", "<name>.frag",
    // "<name>.glsl", or "scene.json" for a copy of a graph package. assets maps a bare image or
    // .glb name to the absolute path it is copied from.
    // The id is forced to user.<slug>. Nothing is installed unless the package validates.
    static Result create(const QString &slug, const QJsonObject &manifest, const QMap<QString, QString> &files,
                         QSize canvas = QSize(1920, 1080), const QMap<QString, QString> &assets = {});

    // Updating a library package leaves it alone and gives the project its own changed copy.
    //
    // Partial updates: a null manifest keeps the current one, `files` and `assets` overwrite or add
    // files, and `removeFiles` drops others. The id and folder stay, so clips using it pick the change up.
    //
    // Refused with graph_scene: scene.json in any package, and in a graph package (ProceduralSceneFile::
    // State::Graph) main.lua and the manifest's parameters and texts, which the graph would overwrite.
    static Result update(const QString &id, const std::optional<QJsonObject> &manifest,
                         const QMap<QString, QString> &files, const QStringList &removeFiles = {},
                         QSize canvas = QSize(1920, 1080), const QMap<QString, QString> &assets = {});

    // The same staging and validation as create/update, but nothing is installed. For an editor
    // that wants live feedback; `id` may be empty for a package that has no slug yet.
    static Result check(const QString &id, const std::optional<QJsonObject> &manifest,
                        const QMap<QString, QString> &files, QSize canvas = QSize(1920, 1080),
                        const QMap<QString, QString> &assets = {});

    static Source getSource(const QString &id);

    // Whether the package's files, as they are on disk now, may run here; else untrusted_scene_code. For a
    // copy made with create(), which takes whatever it is given for the user's own.
    static Result checkAccepted(const QString &id);

    // Removes the project's copy of a user package, or the library's when the project has none, and
    // rescans. Without a library copy left, clips using it keep their data and render nothing.
    static Result remove(const QString &id);

    // Copies a project's package into the library. "exists" when the library holds another version of
    // it and `overwrite` is false; nothing is written then.
    static Result saveToLibrary(const QString &id, bool overwrite);

    // How many procedural clips in the project use the package.
    static int usesInProject(const Project &project, const QString &id);

    static EvaluateResult evaluate(const EvaluateRequest &request);
};

} // namespace drift
