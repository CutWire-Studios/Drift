#pragma once

#include "core/base/Expected.h"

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

} // namespace ProceduralIncludes
