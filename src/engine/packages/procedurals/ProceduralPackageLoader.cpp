#include "engine/packages/procedurals/ProceduralPackageLoader.h"

#include "engine/addons/PackageSearchPaths.h"
#include "engine/packages/GpuPackageParse.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/procedural/ProceduralEvaluator.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

using drift::ProceduralPackage;

namespace {

ProceduralPackage fail(ProceduralPackage pkg, QString *errorOut, const QString &message)
{
    pkg.valid = false;
    pkg.errorMessage = message;
    if (errorOut)
        *errorOut = message;
    return pkg;
}

[[nodiscard]] Expected<QByteArray> readCapped(const QString &path, qint64 cap,
                                              const std::optional<QByteArray> &instead = std::nullopt)
{
    QFile file(path);
    if (!instead && !file.open(QIODevice::ReadOnly))
        return std::unexpected(QStringLiteral("cannot open %1").arg(QFileInfo(path).fileName()));
    if ((instead ? instead->size() : file.size()) > cap) {
        return std::unexpected(QStringLiteral("%1 exceeds the %2 KiB limit")
                                   .arg(QFileInfo(path).fileName())
                                   .arg(cap / 1024));
    }
    return instead ? *instead : file.readAll();
}

void feed(QCryptographicHash &hash, const QString &label, const QByteArray &bytes)
{
    hash.addData(label.toUtf8());
    hash.addData(QByteArray(1, '\0'));
    hash.addData(QByteArray::number(bytes.size()));
    hash.addData(QByteArray(1, '\0'));
    hash.addData(bytes);
}

std::size_t clampLimit(const QVariant &v, std::size_t platform)
{
    if (v.typeId() != QMetaType::Double && v.typeId() != QMetaType::LongLong)
        return platform;
    const double limit = v.toDouble();
    if (limit < 1.0)
        return platform;
    return std::min(static_cast<std::size_t>(limit), platform);
}

} // namespace

ProceduralPackage ProceduralPackageLoader::loadPackage(const QString &packageDir, QString *errorOut,
                                                       const Overrides &overrides, bool hashContent)
{
    ProceduralPackage pkg;
    pkg.packageDir = packageDir;
    if (errorOut)
        errorOut->clear();

    const QDir dir(packageDir);
    const auto manifestRead = readCapped(dir.filePath(QStringLiteral("procedural.json")), kMaxManifestBytes,
                                         overrides.manifest);
    if (!manifestRead)
        return fail(pkg, errorOut, manifestRead.error());
    const QByteArray manifestBytes = *manifestRead;

    const auto parsed = GpuPackageParse::parseManifest(manifestBytes);
    if (!parsed)
        return fail(pkg, errorOut, parsed.error());
    const GpuPackageParse::PackageDoc &root = *parsed;

    pkg.id = root.id;
    if (pkg.id.isEmpty())
        return fail(pkg, errorOut, QStringLiteral("procedural.json missing id"));
    pkg.displayName = root.displayName.isEmpty() ? pkg.id : root.displayName;
    pkg.description = root.description;
    pkg.category = GpuPackageParse::slugifyCategory(
        root.category.isEmpty() ? QStringLiteral("procedural") : root.category);
    pkg.order = root.order;

    if (const auto features = GpuPackageParse::checkNextFeatures(root); !features)
        return fail(pkg, errorOut, features.error());
    // Params become shader uniforms, so they get the same reserved-name check as GPU effects.
    if (const auto params = GpuPackageParse::parseParameters(root.parameters,
                                                             &pkg.parameters, /*gpuBackend=*/true, packageDir);
        !params)
        return fail(pkg, errorOut, params.error());

    const drift::ProceduralBudgets budgets = drift::ProceduralBudgets::forPlatform();
    pkg.maxVertices = clampLimit(root.maxVertices, budgets.maxVertices);
    pkg.maxInstances = clampLimit(root.maxInstances, budgets.maxInstances);

    if (!overrides.lua && !QFileInfo::exists(dir.filePath(QStringLiteral("main.lua"))))
        return fail(pkg, errorOut, QStringLiteral("missing main.lua"));
    const auto luaRead = readCapped(dir.filePath(QStringLiteral("main.lua")), kMaxLuaBytes, overrides.lua);
    if (!luaRead)
        return fail(pkg, errorOut, luaRead.error());
    const QByteArray luaBytes = *luaRead;
    pkg.luaSource = QString::fromUtf8(luaBytes);

    QSet<QString> names;
    const QFileInfoList shaderFiles = dir.entryInfoList(
        {QStringLiteral("*.vert"), QStringLiteral("*.frag")}, QDir::Files, QDir::Name);
    for (const QFileInfo &info : shaderFiles)
        names.insert(info.completeBaseName());
    if (names.size() > kMaxShaderPairs)
        return fail(pkg, errorOut, QStringLiteral("more than %1 shader pairs").arg(kMaxShaderPairs));

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QCryptographicHash contentHash(QCryptographicHash::Sha256);
    const auto feedBoth = [&](const QString &label, const QByteArray &bytes) {
        feed(hash, label, bytes);
        feed(contentHash, label, bytes);
    };
    feedBoth(QStringLiteral("procedural.json"), manifestBytes);
    feedBoth(QStringLiteral("main.lua"), luaBytes);

    const QFileInfoList includeFiles = dir.entryInfoList({QStringLiteral("*.glsl")}, QDir::Files, QDir::Name);
    if (includeFiles.size() > kMaxIncludeFiles)
        return fail(pkg, errorOut, QStringLiteral("more than %1 .glsl files").arg(kMaxIncludeFiles));
    QMap<QString, QString> includes;
    QList<std::pair<QString, QByteArray>> includeBytes;
    for (const QFileInfo &info : includeFiles) {
        const auto read = readCapped(info.absoluteFilePath(), kMaxShaderBytes);
        if (!read)
            return fail(pkg, errorOut, read.error());
        includes.insert(info.fileName(), QString::fromUtf8(*read));
        includeBytes.append({info.fileName(), *read});
    }

    QStringList sorted = names.values();
    std::sort(sorted.begin(), sorted.end());
    for (const QString &name : std::as_const(sorted)) {
        const QString vertName = name + QStringLiteral(".vert");
        const QString fragName = name + QStringLiteral(".frag");
        if (drift::isBuiltinShaderName(name.toStdString())) {
            return fail(pkg, errorOut, QStringLiteral("%1: shader names starting with \"drift.\" are reserved for the built-in materials")
                                           .arg(QFileInfo::exists(dir.filePath(vertName)) ? vertName : fragName));
        }
        if (!QFileInfo::exists(dir.filePath(vertName)))
            return fail(pkg, errorOut, QStringLiteral("%1 has no matching %2").arg(fragName, vertName));
        if (!QFileInfo::exists(dir.filePath(fragName)))
            return fail(pkg, errorOut, QStringLiteral("%1 has no matching %2").arg(vertName, fragName));
        const auto vertRead = readCapped(dir.filePath(vertName), kMaxShaderBytes);
        if (!vertRead)
            return fail(pkg, errorOut, vertRead.error());
        const auto fragRead = readCapped(dir.filePath(fragName), kMaxShaderBytes);
        if (!fragRead)
            return fail(pkg, errorOut, fragRead.error());
        const QByteArray &vert = *vertRead;
        const QByteArray &frag = *fragRead;
        feedBoth(vertName, vert);
        feedBoth(fragName, frag);
        const auto vertExpanded = ProceduralIncludes::expand(QString::fromUtf8(vert), vertName, includes);
        if (!vertExpanded)
            return fail(pkg, errorOut, vertExpanded.error());
        const auto fragExpanded = ProceduralIncludes::expand(QString::fromUtf8(frag), fragName, includes);
        if (!fragExpanded)
            return fail(pkg, errorOut, fragExpanded.error());
        pkg.shaders.insert(name, {vertExpanded->source, fragExpanded->source, vertExpanded->files,
                                  fragExpanded->files});
    }
    for (const auto &[name, bytes] : std::as_const(includeBytes))
        feedBoth(name, bytes);

    pkg.thumbnailPath = GpuPackageParse::resolvePackageAsset(
        packageDir, root.thumbnail.isEmpty() ? QStringLiteral("thumbnail.webp") : root.thumbnail);

    const QFileInfoList assetFiles = dir.entryInfoList(
        {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp"),
         QStringLiteral("*.glb")},
        QDir::Files, QDir::Name);
    const QString thumbnail = QFileInfo(pkg.thumbnailPath).canonicalFilePath();
    qint64 assetBytes = 0;
    // The folder too: packages from archives can agree on every name, size and time and still hold
    // different pictures.
    QCryptographicHash assetHash(QCryptographicHash::Sha256);
    feed(assetHash, QStringLiteral("dir"), packageDir.toUtf8());
    for (const QFileInfo &info : assetFiles) {
        if (!thumbnail.isEmpty() && info.canonicalFilePath() == thumbnail)
            continue;
        pkg.assetFiles.append({info.fileName(), info.absoluteFilePath(), info.size()});
        assetBytes += info.size();
        // Not the contents: the catalog scan runs at startup and would read every asset.
        const QByteArray stamp = QByteArray::number(info.size()) + ':'
                                 + QByteArray::number(info.lastModified().toMSecsSinceEpoch());
        feed(hash, info.fileName(), stamp);
        feed(assetHash, info.fileName(), stamp);
    }
    if (pkg.assetFiles.size() > kMaxAssetFiles)
        return fail(pkg, errorOut, QStringLiteral("more than %1 asset files").arg(kMaxAssetFiles));
    if (assetBytes > kMaxAssetBytes) {
        return fail(pkg, errorOut, QStringLiteral("asset files exceed the %1 MiB limit")
                                       .arg(kMaxAssetBytes / (1024 * 1024)));
    }
    pkg.sourceHash = QString::fromLatin1(hash.result().toHex());
    // Anything else in the manifest that makes an asset is fed to assetHash above, and counted here.
    if (!pkg.assetFiles.isEmpty())
        pkg.assetHash = QString::fromLatin1(assetHash.result().toHex());
    if (hashContent) {
        for (const drift::ProceduralAssetFile &asset : std::as_const(pkg.assetFiles)) {
            const auto bytes = readCapped(asset.path, kMaxAssetBytes);
            if (!bytes)
                return fail(pkg, errorOut, bytes.error());
            feed(contentHash, asset.name, *bytes);
        }
        // Opening the graph makes a new script from it. One that cannot be read is never used.
        if (const auto scene = readCapped(dir.filePath(ProceduralSceneFile::fileName()), ProceduralSceneFile::kMaxBytes))
            feed(contentHash, ProceduralSceneFile::fileName(), *scene);
        pkg.contentHash = QString::fromLatin1(contentHash.result().toHex());
    }

    pkg.valid = true;
    return pkg;
}

QList<ProceduralPackage> ProceduralPackageLoader::scanDirectories(const QStringList &rootDirs)
{
    QList<ProceduralPackage> loaded;
    QSet<QString> seenIds;

    for (const QString &root : rootDirs) {
        if (root.isEmpty())
            continue;
        const QDir dir(root);
        if (!dir.exists())
            continue;
        const QFileInfoList subdirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : subdirs) {
            const QString packageDir = info.absoluteFilePath();
            if (!QFileInfo::exists(QDir(packageDir).filePath(QStringLiteral("procedural.json"))))
                continue;
            QString error;
            ProceduralPackage pkg = loadPackage(packageDir, &error);
            if (!pkg.valid) {
                qWarning("ProceduralPackageLoader: skip %s: %s", qPrintable(packageDir), qPrintable(error));
                continue;
            }
            if (seenIds.contains(pkg.id))
                continue;
            seenIds.insert(pkg.id);
            loaded.append(pkg);
        }
    }

    std::sort(loaded.begin(), loaded.end(), [](const ProceduralPackage &a, const ProceduralPackage &b) {
        if (a.order != b.order)
            return a.order < b.order;
        return a.id < b.id;
    });
    return loaded;
}

QStringList ProceduralPackageLoader::defaultSearchPaths()
{
    return PackageSearchPaths::defaultSearchPaths(QStringLiteral("DRIFT_PROCEDURALS_DIR"),
                                                  QStringLiteral("procedurals"),
                                                  QStringLiteral("procedurals"));
}
