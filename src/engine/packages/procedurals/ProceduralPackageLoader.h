#pragma once

#include "core/effects/EffectPreset.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <cstddef>

// Procedural 3D packages: <slug>/procedural.json, main.lua and one or more <name>.vert + <name>.frag pairs.
namespace drift {

struct ProceduralShaderPair
{
    QString vert; // includes already expanded
    QString frag;
    // File name per GLSL source-string number, so "1:12" in a driver log can be named. [0] is the
    // shader itself; empty when the shader has no #include (and so no #line directives).
    QStringList vertFiles{};
    QStringList fragFiles{};
};

struct ProceduralAssetFile
{
    QString name; // file name, the name scripts use
    QString path;
    qint64 size = 0;
};

struct ProceduralPackage
{
    QString id;
    QString displayName;
    QString description;
    QString category;
    int order = 0;
    QList<EffectParamSpec> parameters;
    QString luaSource;
    QMap<QString, ProceduralShaderPair> shaders; // keyed by file basename, i.e. the name scene:add refers to
    // Hex SHA-256 over manifest, main.lua, every shader and .glsl file, and each asset file's name,
    // size and modification time.
    QString sourceHash;
    // Hex SHA-256 over the names and bytes of the same files, assets included, so it is the same
    // wherever and whenever the package was written. What ProceduralTrust remembers. Only set for
    // packages loaded with hashContent.
    QString contentHash;
    QList<ProceduralAssetFile> assetFiles;       // images and models, sorted by name
    std::size_t maxVertices = 0;                 // manifest value clamped to the platform budget
    std::size_t maxInstances = 0;
    QString packageDir;
    QString thumbnailPath;
    QString errorMessage;                        // empty when valid
    bool valid = false;
    // From a project, and not accepted on this device: luaSource and the shader texts are empty.
    bool codeWithheld = false;
};

} // namespace drift

namespace ProceduralPackageLoader {

constexpr qint64 kMaxManifestBytes = 256 * 1024;
constexpr qint64 kMaxLuaBytes = 1024 * 1024;
constexpr qint64 kMaxShaderBytes = 256 * 1024;
constexpr int kMaxShaderPairs = 32;
constexpr int kMaxIncludeFiles = 32;
constexpr int kMaxAssetFiles = 32;
constexpr qint64 kMaxAssetBytes = 64 * 1024 * 1024; // all asset files together

// On failure the returned package has valid == false and errorMessage set (also copied to errorOut).
// hashContent fills contentHash, which reads every asset file.
drift::ProceduralPackage loadPackage(const QString &packageDir, QString *errorOut = nullptr, bool hashContent = false);

// Immediate subdirectories of each root that contain procedural.json; first root wins on duplicate ids.
QList<drift::ProceduralPackage> scanDirectories(const QStringList &rootDirs);

// DRIFT_PROCEDURALS_DIR, installed "procedurals" addons, <appDir>/procedurals, <AppData>/procedurals.
QStringList defaultSearchPaths();

} // namespace ProceduralPackageLoader
