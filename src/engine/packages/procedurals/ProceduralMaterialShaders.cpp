#include "engine/packages/procedurals/ProceduralMaterialShaders.h"

#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/procedural/ProceduralMaterials.h"

namespace drift {

const ProceduralShaderPair *builtinProceduralShader(const QString &name)
{
    static const QMap<QString, ProceduralShaderPair> shaders = [] {
        QMap<QString, ProceduralShaderPair> out;
        for (const ProceduralMaterial &material : proceduralMaterials()) {
            const QString key = QString::fromLatin1(material.name);
            const auto vert = ProceduralIncludes::expand(QString::fromStdString(material.vert), key + QLatin1String(".vert"), {});
            const auto frag = ProceduralIncludes::expand(QString::fromStdString(material.frag), key + QLatin1String(".frag"), {});
            Q_ASSERT(vert && frag);
            out.insert(key, {vert->source, frag->source, vert->files, frag->files});
        }
        return out;
    }();
    const auto it = shaders.constFind(name);
    return it == shaders.constEnd() ? nullptr : &*it;
}

} // namespace drift
