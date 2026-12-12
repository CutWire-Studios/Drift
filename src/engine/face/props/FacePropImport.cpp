#include "engine/face/props/FacePropImport.h"

#include "core/base/Json.h"
#include "core/base/ZipArchive.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRandomGenerator>
#include <QSet>
#include <QRegularExpression>

#include <cmath>
#include <functional>
#include <optional>
#include <vector>

struct FacePropParamsJson
{
    std::optional<double> scale;
    std::optional<double> offsetX;
    std::optional<double> offsetY;
    std::optional<double> offsetZ;
    std::optional<double> rotX;
    std::optional<double> rotY;
    std::optional<double> rotZ;
    std::optional<double> occlusionSize;
    std::optional<double> occlusionOffset;
    std::optional<double> occlusionDepth;
    std::optional<bool> occlusion;
};

struct FacePropVariantJson
{
    QString id;
    QString model;
    QString file;
    QString thumbnail;
    QString name;
    QString description;
    std::optional<QStringList> tags;
    std::optional<FacePropParamsJson> params;
};

struct FacePropManifestJson
{
    QString type;
    int schema = 1;
    std::optional<QString> id;
    QString name;
    QString model;
    QString thumbnail;
    QString description;
    QString license;
    QStringList tags;
    FacePropParamsJson params;
    std::optional<std::vector<FacePropVariantJson>> variants;
};

struct FacePropManifestFile
{
    int schema = 1;
    QString type;
    QString id;
    QString name;
    QString model;
    std::optional<QString> thumbnail;
    std::optional<QString> description;
    std::optional<QString> license;
    std::optional<QStringList> tags;
    std::optional<QVariantMap> params;
};

// Explicit metas: glaze's aggregate probe builds each member from glz::detail::any_t, and Clang
// cannot construct std::optional<QStringList> that way (Qt's QList(const String&) then appends
// ambiguously). Member pointers skip the probe.
template <>
struct glz::meta<FacePropParamsJson>
{
    using T = FacePropParamsJson;
    static constexpr auto value = glz::object(
        "occlusion", &T::occlusion, "occlusionDepth", &T::occlusionDepth, "occlusionOffset", &T::occlusionOffset,
        "occlusionSize", &T::occlusionSize, "offsetX", &T::offsetX, "offsetY", &T::offsetY, "offsetZ", &T::offsetZ,
        "rotX", &T::rotX, "rotY", &T::rotY, "rotZ", &T::rotZ, "scale", &T::scale);
};

template <>
struct glz::meta<FacePropVariantJson>
{
    using T = FacePropVariantJson;
    static constexpr auto value = glz::object(
        "description", &T::description, "file", &T::file, "id", &T::id, "model", &T::model, "name", &T::name,
        "params", &T::params, "tags", &T::tags, "thumbnail", &T::thumbnail);
};

template <>
struct glz::meta<FacePropManifestJson>
{
    using T = FacePropManifestJson;
    static constexpr auto value = glz::object(
        "description", &T::description, "id", &T::id, "license", &T::license, "model", &T::model, "name", &T::name,
        "params", &T::params, "schema", &T::schema, "tags", &T::tags, "thumbnail", &T::thumbnail, "type", &T::type,
        "variants", &T::variants);
};

template <>
struct glz::meta<FacePropManifestFile>
{
    using T = FacePropManifestFile;
    static constexpr auto value = glz::object(
        "description", &T::description, "id", &T::id, "license", &T::license, "model", &T::model, "name", &T::name,
        "params", &T::params, "schema", &T::schema, "tags", &T::tags, "thumbnail", &T::thumbnail, "type", &T::type);
};

namespace {

constexpr qint64 kMaxManifestBytes = 64 * 1024;
constexpr qint64 kMaxModelBytes = 64LL * 1024 * 1024;
constexpr qint64 kMaxThumbnailBytes = 8LL * 1024 * 1024;
constexpr int kMaxProps = 500;
constexpr int kMaxZipEntries = 20000;
constexpr int kMaxDirDepth = 4;

const QString kManifestName = QStringLiteral("prop.json");

bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9_-]{0,63}$"));
    return re.match(id).hasMatch();
}

QString sanitizeId(const QString &name)
{
    QString id;
    for (const QChar c : name.toLower()) {
        if ((c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
            || c == QLatin1Char('_') || c == QLatin1Char('-'))
            id.append(c);
        else if (!id.isEmpty() && !id.endsWith(QLatin1Char('-')))
            id.append(QLatin1Char('-'));
    }
    while (!id.isEmpty() && !id.front().isLetterOrNumber())
        id.remove(0, 1);
    return id.left(64);
}

// A file the manifest names must sit in the prop folder itself: no directories, no escape.
bool plainFileName(const QString &name)
{
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..")
           && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
           && !name.contains(QLatin1Char(':'));
}

// Reads one file of a prop folder by name, refusing it before reading when it is over `cap`.
using PropFileReader =
    std::function<Expected<>(const QString &name, qint64 cap, QByteArray *data)>;

// True when that file is in the folder. A missing variant model is skipped; a missing default
// model is still an error, reported by the reader.
using PropExists = std::function<bool(const QString &name)>;

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray manifestToJson(const FacePropManifest &manifest)
{
    FacePropManifestFile root;
    root.type = QStringLiteral("face-prop");
    root.id = manifest.id;
    root.name = manifest.name;
    root.model = manifest.model;
    if (!manifest.thumbnail.isEmpty())
        root.thumbnail = manifest.thumbnail;
    if (!manifest.description.isEmpty())
        root.description = manifest.description;
    if (!manifest.license.isEmpty())
        root.license = manifest.license;
    if (!manifest.tags.isEmpty())
        root.tags = manifest.tags;
    if (!manifest.params.isEmpty())
        root.params = manifest.params;
    return drift::json::write(root);
}

[[nodiscard]] Expected<> installOneDesign(const QString &destRoot, const FacePropManifest &manifest,
                                          const PropFileReader &read, QString *installedId)
{
    QByteArray model;
    if (const auto r = read(manifest.model, kMaxModelBytes, &model); !r)
        return std::unexpected(r.error());
    if (!model.startsWith("glTF")) {
        return std::unexpected(QCoreApplication::translate("FacePropImport", "%1 is not a binary glTF model")
                                   .arg(manifest.model));
    }
    // A prop without its thumbnail still works; the picker shows a placeholder tile.
    QByteArray thumbnail;
    FacePropManifest written = manifest;
    written.variants.clear();
    if (!written.thumbnail.isEmpty() && !read(written.thumbnail, kMaxThumbnailBytes, &thumbnail))
        written.thumbnail.clear();

    QDir root(destRoot);
    const QString failedWrite =
        QCoreApplication::translate("FacePropImport", "Could not write to %1").arg(destRoot);
    if (!root.mkpath(QStringLiteral(".")))
        return std::unexpected(failedWrite);
    const QString stagingName = QStringLiteral(".staging-%1-%2")
                                    .arg(manifest.id)
                                    .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
    QDir staging(root.filePath(stagingName));
    // Written without the variants list, so the installed folder is this one design.
    if (!root.mkdir(stagingName)
        || !writeFile(staging.filePath(kManifestName), manifestToJson(written))
        || !writeFile(staging.filePath(manifest.model), model)
        || (!written.thumbnail.isEmpty() && !writeFile(staging.filePath(written.thumbnail), thumbnail))) {
        staging.removeRecursively();
        return std::unexpected(failedWrite);
    }

    // Replace, not merge: files the new version no longer ships must not linger.
    QDir existing(root.filePath(manifest.id));
    if ((existing.exists() && !existing.removeRecursively()) || !root.rename(stagingName, manifest.id)) {
        staging.removeRecursively();
        return std::unexpected(failedWrite);
    }
    *installedId = manifest.id;
    return {};
}

void installInto(FacePropImportResult *result, const QString &destRoot, const QString &source,
                 const QString &fallbackId, const QByteArray &manifestJson, const PropFileReader &read,
                 const PropExists &exists)
{
    FacePropManifest manifest;
    if (const auto parsed = parseFacePropManifest(manifestJson, fallbackId, &manifest); !parsed) {
        result->errors.append(QStringLiteral("%1: %2").arg(source, parsed.error()));
        return;
    }
    const QList<FacePropManifest> designs = facePropDesigns(manifest);
    for (int i = 0; i < designs.size(); ++i) {
        const FacePropManifest &design = designs.at(i);
        // The default is required. Another design that was not shipped in this folder is skipped,
        // which is how a marketplace install of one style still succeeds.
        if (i > 0 && !exists(design.model))
            continue;
        QString id;
        if (const auto installed = installOneDesign(destRoot, design, read, &id))
            result->installedIds.append(id);
        else
            result->errors.append(QStringLiteral("%1: %2").arg(source, installed.error()));
    }
}

void collectPropDirs(const QDir &dir, int depth, QStringList *out)
{
    if (out->size() > kMaxProps)
        return;
    if (QFileInfo(dir.filePath(kManifestName)).isFile()) {
        out->append(dir.absolutePath());
        return;
    }
    if (depth >= kMaxDirDepth)
        return;
    for (const QFileInfo &sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name))
        collectPropDirs(QDir(sub.absoluteFilePath()), depth + 1, out);
}

} // namespace

Expected<> parseFacePropManifest(const QByteArray &json, const QString &fallbackId,
                                 FacePropManifest *out)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };

    const auto parsed = drift::json::readTolerant<FacePropManifestJson>(json);
    if (!parsed)
        return fail(QCoreApplication::translate("FacePropImport", "prop.json is not valid JSON: %1")
                        .arg(parsed.error()));
    const FacePropManifestJson &root = *parsed;

    if (root.type != QLatin1String("face-prop"))
        return fail(QCoreApplication::translate("FacePropImport", "prop.json is not a face prop"));
    if (root.schema > 1)
        return fail(QCoreApplication::translate("FacePropImport",
                                                "prop.json needs a newer version of Drift"));

    FacePropManifest m;
    m.id = root.id ? *root.id : sanitizeId(fallbackId);
    if (!validId(m.id))
        return fail(QCoreApplication::translate("FacePropImport", "invalid prop id “%1”").arg(m.id));
    m.name = root.name.trimmed();
    if (m.name.isEmpty())
        m.name = m.id;

    m.model = root.model;
    if (!plainFileName(m.model) || !m.model.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive))
        return fail(QCoreApplication::translate("FacePropImport",
                                                "prop.json must name a .glb model in the prop folder"));
    m.thumbnail = root.thumbnail;
    if (!m.thumbnail.isEmpty() && !plainFileName(m.thumbnail))
        return fail(QCoreApplication::translate("FacePropImport",
                                                "prop.json thumbnail must be a file in the prop folder"));
    if (m.thumbnail == m.model || m.thumbnail == kManifestName)
        return fail(QCoreApplication::translate("FacePropImport", "prop.json names the same file twice"));

    m.description = root.description;
    m.license = root.license;
    m.tags = root.tags;

    const auto readParams = [&](const FacePropParamsJson &params, QVariantMap *into) -> Expected<> {
        const std::pair<const char *, const std::optional<double> *> numeric[] = {
            {"scale", &params.scale},
            {"offsetX", &params.offsetX},
            {"offsetY", &params.offsetY},
            {"offsetZ", &params.offsetZ},
            {"rotX", &params.rotX},
            {"rotY", &params.rotY},
            {"rotZ", &params.rotZ},
            {"occlusionSize", &params.occlusionSize},
            {"occlusionOffset", &params.occlusionOffset},
            {"occlusionDepth", &params.occlusionDepth},
        };
        for (const auto &[key, value] : numeric) {
            if (!*value)
                continue;
            if (!std::isfinite(**value))
                return fail(QCoreApplication::translate("FacePropImport", "param “%1” must be a number")
                                .arg(QLatin1String(key)));
            into->insert(QLatin1String(key), **value);
        }
        if (params.occlusion)
            into->insert(QStringLiteral("occlusion"), *params.occlusion);
        return Expected<>();
    };
    if (const auto r = readParams(root.params, &m.params); !r)
        return r;

    if (root.variants) {
        QSet<QString> seen;
        for (const FacePropVariantJson &o : *root.variants) {
            FacePropVariant variant;
            variant.id = o.id;
            if (!validId(variant.id) || seen.contains(variant.id))
                return fail(QCoreApplication::translate("FacePropImport", "invalid variant id “%1”")
                                .arg(variant.id));
            seen.insert(variant.id);
            variant.model = o.model;
            if (variant.model.isEmpty())
                variant.model = o.file;
            if (!plainFileName(variant.model) || !variant.model.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive))
                return fail(QCoreApplication::translate("FacePropImport",
                                                        "a variant must name a .glb model in the prop folder"));
            variant.thumbnail = o.thumbnail;
            if (!variant.thumbnail.isEmpty() && !plainFileName(variant.thumbnail))
                return fail(QCoreApplication::translate("FacePropImport",
                                                        "a variant thumbnail must be a file in the prop folder"));
            if (variant.thumbnail == variant.model || variant.thumbnail == kManifestName)
                return fail(QCoreApplication::translate("FacePropImport", "a variant names the same file twice"));
            variant.name = o.name.trimmed();
            variant.description = o.description;
            if (o.tags) {
                variant.hasTags = true;
                variant.tags = *o.tags;
            }
            if (o.params) {
                if (const auto r = readParams(*o.params, &variant.params); !r)
                    return r;
                variant.hasParams = true;
            }
            m.variants.append(variant);
        }
    }

    *out = m;
    return {};
}

QList<FacePropManifest> facePropDesigns(const FacePropManifest &manifest)
{
    FacePropManifest base = manifest;
    base.variants.clear();
    QList<FacePropManifest> out{base};
    for (const FacePropVariant &variant : manifest.variants) {
        if (variant.model.isEmpty() || variant.model == manifest.model)
            continue;
        FacePropManifest design = base;
        design.id = manifest.id + QStringLiteral("--") + variant.id;
        if (!validId(design.id))
            continue;
        design.model = variant.model;
        if (!variant.thumbnail.isEmpty())
            design.thumbnail = variant.thumbnail;
        if (!variant.name.isEmpty())
            design.name = manifest.name.isEmpty() ? variant.name
                                                   : manifest.name + QStringLiteral(" — ") + variant.name;
        if (!variant.description.isEmpty())
            design.description = variant.description;
        if (variant.hasTags) {
            for (const QString &tag : variant.tags) {
                if (!design.tags.contains(tag))
                    design.tags.append(tag);
            }
        }
        if (variant.hasParams)
            design.params = variant.params;
        out.append(design);
    }
    return out;
}

FacePropImportResult importFacePropsFromZip(const QString &zipPath, const QString &destRoot)
{
    FacePropImportResult result;
    const QString archiveName = QFileInfo(zipPath).fileName();

    QFile file(zipPath);
    if (!file.open(QIODevice::ReadOnly)) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "Could not open %1").arg(archiveName));
        return result;
    }
    if (!drift::zip::looksLikeZip(file.peek(4))) {
        result.errors.append(QCoreApplication::translate(
            "FacePropImport", "%1 is not a .zip archive. Other archive formats are not supported.")
                                 .arg(archiveName));
        return result;
    }
    const auto zipEntries = drift::zip::readEntries(file);
    const QList<drift::zip::Entry> entries = zipEntries.value_or(QList<drift::zip::Entry>());
    const QString zipError = zipEntries ? QString() : zipEntries.error();
    if (entries.size() > kMaxZipEntries) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "%1 has too many files")
                                 .arg(archiveName));
        return result;
    }

    QHash<QString, drift::zip::Entry> byPath;
    QStringList manifests;
    for (const drift::zip::Entry &entry : entries) {
        if (entry.isDir)
            continue;
        const QString path = QString(entry.path).replace(QLatin1Char('\\'), QLatin1Char('/'));
        byPath.insert(path, entry);
        if (path == kManifestName || path.endsWith(QLatin1Char('/') + kManifestName))
            manifests.append(path);
    }
    if (manifests.isEmpty()) {
        result.errors.append(zipError.isEmpty()
                                 ? QCoreApplication::translate("FacePropImport", "No face props (prop.json) found in %1")
                                       .arg(archiveName)
                                 : zipError);
        return result;
    }
    if (manifests.size() > kMaxProps) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "%1 has too many props")
                                 .arg(archiveName));
        return result;
    }

    const auto extract = [&](const QString &path, qint64 cap, QByteArray *data) -> Expected<> {
        const auto it = byPath.constFind(path);
        if (it == byPath.constEnd()) {
            return std::unexpected(QCoreApplication::translate("FacePropImport", "%1 is missing")
                                       .arg(path.section(QLatin1Char('/'), -1)));
        }
        // Checked before extracting so a hostile archive cannot make us inflate gigabytes; the
        // size after is checked too, since the header's size is only the archive's claim.
        if (it->uncompressedSize > cap || it->compressedSize > cap || !drift::zip::extractEntry(file, *it, *data)
            || data->size() > cap) {
            return std::unexpected(QCoreApplication::translate("FacePropImport", "%1 is too large or damaged")
                                       .arg(path.section(QLatin1Char('/'), -1)));
        }
        return {};
    };

    for (const QString &manifestPath : manifests) {
        const QString prefix = manifestPath.left(manifestPath.size() - kManifestName.size());
        const QString folder = prefix.isEmpty() ? QFileInfo(zipPath).completeBaseName()
                                                : prefix.section(QLatin1Char('/'), -2, -2);
        const QString source = prefix.isEmpty() ? archiveName : prefix.chopped(1);
        QByteArray manifestJson;
        if (const auto extracted = extract(manifestPath, kMaxManifestBytes, &manifestJson); !extracted) {
            result.errors.append(QStringLiteral("%1: %2").arg(source, extracted.error()));
            continue;
        }
        installInto(
            &result, destRoot, source, folder, manifestJson,
            [&](const QString &name, qint64 cap, QByteArray *data) {
                return extract(prefix + name, cap, data);
            },
            [&](const QString &name) { return byPath.contains(prefix + name); });
    }
    return result;
}

FacePropImportResult importFacePropsFromDirectory(const QString &dirPath, const QString &destRoot)
{
    FacePropImportResult result;
    const QDir base(dirPath);
    if (!base.exists()) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "Could not open %1").arg(dirPath));
        return result;
    }

    QStringList propDirs;
    collectPropDirs(base, 0, &propDirs);
    if (propDirs.isEmpty()) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "No face props (prop.json) found in %1")
                                 .arg(base.dirName()));
        return result;
    }
    if (propDirs.size() > kMaxProps) {
        result.errors.append(QCoreApplication::translate("FacePropImport", "%1 has too many props")
                                 .arg(base.dirName()));
        return result;
    }

    for (const QString &propDir : propDirs) {
        const QDir dir(propDir);
        const auto read = [&](const QString &name, qint64 cap, QByteArray *data) -> Expected<> {
            const QFileInfo info(dir.filePath(name));
            if (!info.isFile() || info.isSymLink())
                return std::unexpected(QCoreApplication::translate("FacePropImport", "%1 is missing").arg(name));
            QFile file(info.absoluteFilePath());
            if (info.size() > cap || !file.open(QIODevice::ReadOnly)) {
                return std::unexpected(QCoreApplication::translate("FacePropImport", "%1 is too large or unreadable").arg(name));
            }
            *data = file.readAll();
            return {};
        };
        QByteArray manifestJson;
        if (const auto readResult = read(kManifestName, kMaxManifestBytes, &manifestJson); !readResult) {
            result.errors.append(QStringLiteral("%1: %2").arg(dir.dirName(), readResult.error()));
            continue;
        }
        installInto(&result, destRoot, dir.dirName(), dir.dirName(), manifestJson, read,
                    [&](const QString &name) {
                        const QFileInfo info(dir.filePath(name));
                        return info.isFile() && !info.isSymLink();
                    });
    }
    return result;
}

Expected<> removeUserFaceProp(const QString &id, const QString &destRoot)
{
    // Canonical on both sides, so neither ".." in the id nor a symlink can reach outside the root.
    const QString root = QFileInfo(destRoot).canonicalFilePath();
    const QString target = QFileInfo(QDir(destRoot).filePath(id)).canonicalFilePath();
    if (root.isEmpty() || target.isEmpty() || QFileInfo(target).absolutePath() != root
        || !QFileInfo(target).isDir()) {
        return std::unexpected(QCoreApplication::translate("FacePropImport", "“%1” is not an imported face prop").arg(id));
    }
    if (!QDir(target).removeRecursively())
        return std::unexpected(QCoreApplication::translate("FacePropImport", "Could not delete “%1”").arg(id));
    return {};
}
