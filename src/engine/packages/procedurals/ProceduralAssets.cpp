#include "engine/packages/procedurals/ProceduralAssets.h"

#include "engine/packages/assets/FontCatalog.h"
#include "engine/render3d/models/ModelAsset.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render3d/text/TextMesh.h"
#endif

#include <QHash>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <cmath>
#include <list>

namespace drift {
namespace {

#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
constexpr qsizetype kMaxImageCacheBytes = 128 * 1024 * 1024;
#else
constexpr qsizetype kMaxImageCacheBytes = 512 * 1024 * 1024;
#endif
constexpr qsizetype kMaxSetCacheBytes = 192 * 1024 * 1024;

template <typename Value>
class ByteLru
{
public:
    explicit ByteLru(qsizetype maxBytes)
        : m_maxBytes(maxBytes)
    {
    }

    bool get(const QString &key, Value *out)
    {
        QMutexLocker lock(&m_mutex);
        const auto it = m_index.constFind(key);
        if (it == m_index.cend())
            return false;
        m_entries.splice(m_entries.begin(), m_entries, *it);
        *out = m_entries.front().value;
        return true;
    }

    // Keeps the newest entry even when it alone is over the cap, or it would be rebuilt every frame.
    void put(const QString &key, const Value &value, qsizetype bytes)
    {
        QMutexLocker lock(&m_mutex);
        if (m_index.contains(key))
            return;
        m_entries.push_front({key, value, bytes});
        m_index.insert(key, m_entries.begin());
        m_bytes += bytes;
        while (m_bytes > m_maxBytes && m_entries.size() > 1) {
            m_bytes -= m_entries.back().bytes;
            m_index.remove(m_entries.back().key);
            m_entries.pop_back();
        }
    }

private:
    struct Entry
    {
        QString key;
        Value value;
        qsizetype bytes;
    };
    QMutex m_mutex;
    std::list<Entry> m_entries; // most recent first
    QHash<QString, typename std::list<Entry>::iterator> m_index;
    qsizetype m_maxBytes;
    qsizetype m_bytes = 0;
};

struct BuiltSet
{
    std::shared_ptr<const ProceduralAssetSet> set;
    QStringList errors;
    QStringList warnings;
};

bool isModel(const QString &fileName)
{
    return fileName.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive);
}

// One primitive's own vertices, turned from glTF's axes into the scene's (see the header).
std::shared_ptr<ProceduralMesh> primitiveMesh(const ModelAsset &asset, const ModelPrimitive &prim)
{
    auto mesh = std::make_shared<ProceduralMesh>();
    QHash<std::uint32_t, std::uint32_t> remap;
    const int end = prim.firstIndex + prim.indexCount - prim.indexCount % 3;
    for (int i = prim.firstIndex; i < end; ++i) {
        const std::uint32_t source = asset.indices.at(i);
        auto it = remap.constFind(source);
        if (it == remap.cend()) {
            const float *v = asset.vertices.constData() + qsizetype(source) * 8;
            it = remap.insert(source, std::uint32_t(mesh->vertexCount()));
            mesh->position.insert(mesh->position.end(), {v[0], -v[1], -v[2]});
            mesh->normal.insert(mesh->normal.end(), {v[3], -v[4], -v[5]});
            mesh->uv.insert(mesh->uv.end(), {v[6], v[7]});
        }
        mesh->indices.push_back(*it);
    }

    std::vector<float> faceSums(prim.hasNormals ? 0 : mesh->position.size(), 0.f);
    for (std::size_t t = 0; t + 2 < mesh->indices.size(); t += 3) {
        const std::uint32_t corner[3] = {mesh->indices[t], mesh->indices[t + 1], mesh->indices[t + 2]};
        const float *p0 = &mesh->position[corner[0] * 3];
        const float *p1 = &mesh->position[corner[1] * 3];
        const float *p2 = &mesh->position[corner[2] * 3];
        const float a[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const float b[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        if (prim.hasNormals) {
            // A mirrored node turns its triangles inside out; the normals say which way is out.
            float agreement = 0.f;
            for (const std::uint32_t i : corner) {
                for (int axis = 0; axis < 3; ++axis)
                    agreement += n[axis] * mesh->normal[i * 3 + axis];
            }
            if (agreement < 0.f)
                std::swap(mesh->indices[t + 1], mesh->indices[t + 2]);
        } else {
            for (const std::uint32_t i : corner) {
                for (int axis = 0; axis < 3; ++axis)
                    faceSums[i * 3 + axis] += n[axis];
            }
        }
    }
    for (std::size_t i = 0; i + 2 < faceSums.size(); i += 3) {
        const float length = std::hypot(faceSums[i], faceSums[i + 1], faceSums[i + 2]);
        if (length <= 0.f)
            continue;
        for (std::size_t axis = 0; axis < 3; ++axis)
            mesh->normal[i + axis] = faceSums[i + axis] / length;
    }
    return mesh;
}

std::vector<ProceduralModelPart> modelParts(const ModelAsset &asset, const QString &fileName)
{
    const auto textureName = [&fileName](int image) {
        return image < 0 ? std::string() : QStringLiteral("%1#%2").arg(fileName).arg(image).toStdString();
    };

    std::vector<ProceduralModelPart> parts;
    for (const ModelPrimitive &prim : asset.primitives) {
        const ModelMaterial &material = asset.materials.at(prim.material);
        ProceduralModelPart part;
        part.mesh = primitiveMesh(asset, prim);
        const QVector4D &base = material.baseColorFactor;
        part.baseColor = {base.x(), base.y(), base.z(), base.w()};
        part.metallic = material.metallicFactor;
        part.roughness = material.roughnessFactor;
        part.emissive = {material.emissiveFactor.x(), material.emissiveFactor.y(), material.emissiveFactor.z()};
        switch (material.alphaMode) {
        case ModelMaterial::AlphaMode::Opaque:
            part.alpha = ProceduralModelPart::Alpha::Opaque;
            break;
        case ModelMaterial::AlphaMode::Mask:
            part.alpha = ProceduralModelPart::Alpha::Mask;
            break;
        case ModelMaterial::AlphaMode::Blend:
            part.alpha = ProceduralModelPart::Alpha::Blend;
            break;
        }
        part.alphaCutoff = material.alphaCutoff;
        part.doubleSided = material.doubleSided;
        part.baseColorTexture = textureName(material.baseColorTexture);
        part.normalTexture = textureName(material.normalTexture);
        part.metallicRoughnessTexture = textureName(material.metallicRoughnessTexture);
        part.occlusionTexture = textureName(material.occlusionTexture);
        part.emissiveTexture = textureName(material.emissiveTexture);
        parts.push_back(std::move(part));
    }
    return parts;
}

#ifdef DRIFT_WITH_SKIA
// The extruded solid of one text, in px around its own centre, on the axes of a .glb's parts. Empty
// with `why` set when there is none.
std::vector<ProceduralModelPart> textParts(const ProceduralText &spec, std::size_t maxVertices, QString *why)
{
    TextStyle style;
    style.fontFamily = spec.font;
    style.pixelSize = 1; // the render scale carries the size, which need not be whole
    style.fontWeight = spec.weight;
    style.italic = spec.italic;
    style.align = spec.align;
    style.valign = TextVAlign::Top;
    style.wordWrap = false;
    // Unwrapped lines are placed against this width, so one they all share aligns them with each other.
    const std::shared_ptr<const text::FragmentSet> set =
        text::fragmentsFor(spec.text, style, 1.0, 0.0, spec.size, text::WordSplit::Whole);

    text::TextSolidParams params;
    params.depth = spec.depth;
    params.bevelSize = spec.bevel;
    params.bevelSegments = spec.bevelSegments;
    params.bevelProfile = spec.bevelSegments > 1 ? text::BevelProfile::Round : text::BevelProfile::Chamfer;
    params.front = params.side = params.bevel = QColor(Qt::white);
    const std::shared_ptr<const text::TextMeshResult> mesh = text::buildTextMesh(*set, params, why);
    if (!mesh)
        return {};

    const ModelAsset &asset = *mesh->asset;
    const float scale = 1.f / asset.rig->restInvScale;
    std::vector<ProceduralModelPart> parts;
    std::size_t vertices = 0;
    for (const ModelPrimitive &prim : asset.primitives) {
        const std::shared_ptr<ProceduralMesh> solid = primitiveMesh(asset, prim);
        for (float &v : solid->position)
            v *= scale;
        vertices += solid->vertexCount();
        ProceduralModelPart part;
        part.mesh = solid;
        part.role = prim.material == text::kTextMeshFront ? "front" : prim.material == text::kTextMeshSide ? "side" : "bevel";
        part.metallic = 0.f;
        part.roughness = 0.5f;
        parts.push_back(std::move(part));
    }
    if (vertices > maxVertices) {
        *why = QStringLiteral("the texts exceed the vertex limit (%1)").arg(maxVertices);
        return {};
    }
    return parts;
}
#endif

// Returns the bytes of the meshes. A text in a font this machine lacks is drawn in another, which is only
// a warning; one without a mesh goes to textErrors and errors.
qsizetype buildTexts(const ProceduralPackage &pkg, ProceduralAssetSet &set, QStringList &errors,
                     QStringList &warnings)
{
    qsizetype bytes = 0;
    std::size_t vertices = 0;
    for (const ProceduralText &spec : pkg.texts) {
        const auto note = [&](QStringList &to, const QString &message) {
            to.append(QStringLiteral("text \"%1\": %2").arg(spec.name, message));
            qWarning("procedural package %s: %s", qPrintable(pkg.id), qPrintable(to.constLast()));
        };
        QString why;
#ifdef DRIFT_WITH_SKIA
        if (fontOrigin(spec.font) == FontOrigin::Missing)
            note(warnings, QStringLiteral("the font \"%1\" is not installed, so another one is drawn").arg(spec.font));
        std::vector<ProceduralModelPart> parts = textParts(spec, pkg.maxVertices - vertices, &why);
        if (!parts.empty()) {
            for (const ProceduralModelPart &part : parts) {
                vertices += part.mesh->vertexCount();
                bytes += qsizetype(part.mesh->byteSize());
            }
            set.texts.emplace(spec.name.toStdString(), std::move(parts));
            continue;
        }
#else
        why = QStringLiteral("text needs a build with Skia");
#endif
        set.textErrors.emplace(spec.name.toStdString(), why.toStdString());
        note(errors, why);
    }
    return bytes;
}

BuiltSet builtSet(const ProceduralPackage &pkg)
{
    static ByteLru<BuiltSet> cache(kMaxSetCacheBytes);
    BuiltSet built;
    if (pkg.assetFiles.isEmpty() && pkg.texts.isEmpty())
        return built;
    // A text looks different once its font arrives.
    const QString fonts = pkg.texts.isEmpty() ? QString() : QLatin1Char('@') + QString::number(fontRegistryGeneration());
    if (cache.get(pkg.assetHash + fonts, &built) || cache.get(pkg.sourceHash + fonts, &built))
        return built;

    auto set = std::make_shared<ProceduralAssetSet>();
    qsizetype bytes = 0;
    const auto fail = [&built, &pkg](const QString &message) {
        built.errors.append(message);
        qWarning("procedural package %s: %s", qPrintable(pkg.id), qPrintable(message));
    };
    for (const ProceduralAssetFile &file : pkg.assetFiles) {
        if (!isModel(file.name)) {
            QImageReader reader(file.path);
            if (reader.canRead() && reader.size().isValid())
                set->textures.insert(file.name.toStdString());
            else
                fail(QStringLiteral("%1: %2").arg(file.name, reader.errorString()));
            continue;
        }
        const std::shared_ptr<const ModelAsset> asset = loadModelAssetCached(file.path);
        if (!asset) {
            fail(QStringLiteral("%1: %2").arg(file.name, modelAssetWarning(file.path)));
            continue;
        }
        for (int i = 0; i < asset->images.size(); ++i)
            set->textures.insert(QStringLiteral("%1#%2").arg(file.name).arg(i).toStdString());
        std::vector<ProceduralModelPart> parts = modelParts(*asset, file.name);
        for (const ProceduralModelPart &part : parts)
            bytes += qsizetype(part.mesh->byteSize());
        set->models.emplace(file.name.toStdString(), std::move(parts));
    }
    // Only a failed file may be a passing state; what a text comes to follows from the manifest and fonts.
    const bool filesFailed = !built.errors.isEmpty();
    bytes += buildTexts(pkg, *set, built.errors, built.warnings);
    built.set = std::move(set);
    cache.put((filesFailed ? pkg.sourceHash : pkg.assetHash) + fonts, built, bytes);
    return built;
}

QImage decode(const ProceduralPackage &pkg, const QString &name)
{
    const qsizetype hash = name.lastIndexOf(QLatin1Char('#'));
    const QString fileName = hash > 0 && isModel(name.left(hash)) ? name.left(hash) : name;
    for (const ProceduralAssetFile &file : pkg.assetFiles) {
        if (file.name != fileName)
            continue;
        QImage image;
        if (isModel(fileName)) {
            const auto asset = loadModelAssetCached(file.path);
            bool ok = false;
            const int index = name.mid(hash + 1).toInt(&ok);
            if (asset && ok && index >= 0 && index < asset->images.size())
                image = asset->images.at(index);
        } else {
            QImageReader reader(file.path);
            reader.setAutoTransform(true);
            image = reader.read();
        }
        if (image.isNull())
            return {};
        if (std::max(image.width(), image.height()) > kMaxProceduralTextureEdge) {
            image = image.scaled(kMaxProceduralTextureEdge, kMaxProceduralTextureEdge, Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
        }
        return image.convertToFormat(QImage::Format_RGBA8888);
    }
    return {};
}

} // namespace

std::shared_ptr<const ProceduralAssetSet> proceduralAssetSet(const ProceduralPackage &pkg)
{
    return builtSet(pkg).set;
}

QStringList proceduralAssetErrors(const ProceduralPackage &pkg)
{
    return builtSet(pkg).errors;
}

QStringList proceduralAssetWarnings(const ProceduralPackage &pkg)
{
    return builtSet(pkg).warnings;
}

QImage proceduralTexture(const ProceduralPackage &pkg, const QString &name)
{
    static ByteLru<QImage> cache(kMaxImageCacheBytes);
    const QString key = pkg.assetHash + QLatin1Char('/') + name;
    const QString failedKey = pkg.sourceHash + QLatin1Char('/') + name;
    QImage image;
    if (cache.get(key, &image) || cache.get(failedKey, &image))
        return image;
    image = decode(pkg, name);
    if (image.isNull())
        qWarning("procedural package %s: cannot decode %s", qPrintable(pkg.id), qPrintable(name));
    // A failure is remembered too, so it is not retried every frame.
    cache.put(image.isNull() ? failedKey : key, image, std::max<qsizetype>(image.sizeInBytes(), 64));
    return image;
}

} // namespace drift
