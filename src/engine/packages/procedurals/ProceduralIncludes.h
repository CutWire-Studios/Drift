#pragma once

#include "core/base/Expected.h"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

// `#include` for procedural shaders, expanded at package load so everything downstream sees plain
// GLSL: "name.glsl" is a file in the package, <drift/name.glsl> a built-in.
namespace ProceduralIncludes {

struct Expanded
{
    // Byte-identical to the input when it includes nothing. Otherwise comments are gone and #line
    // directives give every line its own file's number.
    QString source;
    QStringList files; // by source-string number; [0] is `fileName`. Empty when nothing was included.
};

// Each file is included once per shader. Preprocessor conditionals are not evaluated, so an
// #include inside an inactive #if still counts as that one time. The error names file and line.
[[nodiscard]] Expected<Expanded> expand(const QString &source, const QString &fileName,
                          const QMap<QString, QString> &packageFiles);

// The text <drift/lighting.glsl> adds under DRIFT_SCENE_LIGHTS, with <drift/color.glsl> in front: the scene's
// Light clips for the engine's own model and splat shaders.
QByteArray sceneLights();
// What the engine's own shaders need behind sceneLights() to take the Environment clip as well.
QByteArray sceneEnvironment();

// Defined ahead of a shader's variant that reads the scene lights. A shader without this name in its
// expanded source has no such variant.
inline constexpr char kSceneLightsMarker[] = "DRIFT_SCENE_LIGHTS";

} // namespace ProceduralIncludes
