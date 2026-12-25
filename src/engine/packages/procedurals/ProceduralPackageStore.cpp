#include "engine/packages/procedurals/ProceduralPackageStore.h"

#include "core/project/Project.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <limits>

namespace {

bool isInside(const QString &path, const QString &dir)
{
    return !dir.isEmpty() && QDir::cleanPath(path).startsWith(QDir::cleanPath(dir) + QLatin1Char('/'));
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString manifestId(const QString &packageDir)
{
    QFile file(QDir(packageDir).filePath(QStringLiteral("procedural.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > ProceduralPackageLoader::kMaxManifestBytes)
        return {};
    return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("id")).toString();
}

// Files the package can carry. Symlinks are followed only in the user's own library.
Expected<QFileInfoList> listFiles(const QString &packageDir, bool followLinks)
{
    QFileInfoList out;
    qint64 bytes = 0;
    const QFileInfoList entries =
        QDir(packageDir).entryInfoList(QDir::Files | QDir::Dirs | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        if (!followLinks && info.isSymLink())
            return std::unexpected(QCoreApplication::translate("ProceduralPackageStore", "%1 is a link").arg(info.fileName()));
        if (!info.isFile() || !ProceduralPackageStore::isPackageFileName(info.fileName()))
            continue;
        bytes += info.size();
        out.append(info);
        if (out.size() > ProceduralPackageStore::kMaxPackageFiles || bytes > ProceduralPackageStore::kMaxPackageBytes)
            return std::unexpected(QCoreApplication::translate("ProceduralPackageStore", "the package is too large"));
    }
    return out;
}

bool sameContents(const QFileInfoList &a, const QFileInfoList &b)
{
    if (a.size() != b.size())
        return false;
    for (qsizetype i = 0; i < a.size(); ++i) {
        if (a.at(i).fileName() != b.at(i).fileName() || a.at(i).size() != b.at(i).size())
            return false;
    }
    for (qsizetype i = 0; i < a.size(); ++i) {
        if (readFile(a.at(i).absoluteFilePath()) != readFile(b.at(i).absoluteFilePath()))
            return false;
    }
    return true;
}

} // namespace

QString ProceduralPackageStore::folderName()
{
    return QStringLiteral("procedurals");
}

QString ProceduralPackageStore::libraryRoot()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : QDir(base).filePath(folderName());
}

bool ProceduralPackageStore::isUserPackageDir(const QString &packageDir)
{
    if (isInside(packageDir, libraryRoot()))
        return true;
    const QStringList extra = qEnvironmentVariable("DRIFT_PROCEDURALS_DIR").split(QDir::listSeparator(), Qt::SkipEmptyParts);
    return std::any_of(extra.cbegin(), extra.cend(), [&](const QString &root) { return isInside(packageDir, root); });
}

bool ProceduralPackageStore::isSafeName(const QString &name)
{
    if (name.isEmpty() || name.size() > 128 || name.startsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char('.'))
        || name.endsWith(QLatin1Char(' ')))
        return false;
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || QStringLiteral("/\\:*?\"<>|").contains(c))
            return false;
    }
    // Windows opens the device for these whatever the suffix.
    static const QSet<QString> kReserved = {
        QStringLiteral("con"),  QStringLiteral("prn"),  QStringLiteral("aux"),  QStringLiteral("nul"),
        QStringLiteral("com1"), QStringLiteral("com2"), QStringLiteral("com3"), QStringLiteral("com4"),
        QStringLiteral("com5"), QStringLiteral("com6"), QStringLiteral("com7"), QStringLiteral("com8"),
        QStringLiteral("com9"), QStringLiteral("lpt1"), QStringLiteral("lpt2"), QStringLiteral("lpt3"),
        QStringLiteral("lpt4"), QStringLiteral("lpt5"), QStringLiteral("lpt6"), QStringLiteral("lpt7"),
        QStringLiteral("lpt8"), QStringLiteral("lpt9"),
    };
    return !kReserved.contains(name.section(QLatin1Char('.'), 0, 0).toLower());
}

bool ProceduralPackageStore::isPackageFileName(const QString &name)
{
    static const QSet<QString> kSuffixes = {
        QStringLiteral("json"), QStringLiteral("lua"),  QStringLiteral("vert"), QStringLiteral("frag"),
        QStringLiteral("glsl"), QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("glb"),  QStringLiteral("txt"),  QStringLiteral("md"),
    };
    return isSafeName(name) && kSuffixes.contains(QFileInfo(name).suffix().toLower());
}

bool ProceduralPackageStore::isPackagePath(const QString &path)
{
    const QStringList parts = path.split(QLatin1Char('/'));
    return parts.size() == 3 && parts.at(0) == folderName() && isSafeName(parts.at(1)) && isPackageFileName(parts.at(2));
}

Expected<QFileInfoList> ProceduralPackageStore::packageFiles(const QString &packageDir)
{
    const QFileInfo dir(packageDir);
    if (dir.isSymLink())
        return std::unexpected(QCoreApplication::translate("ProceduralPackageStore", "the folder is a link"));
    if (!isSafeName(dir.fileName()))
        return std::unexpected(QCoreApplication::translate("ProceduralPackageStore", "the folder name isn’t usable"));
    return listFiles(packageDir, /*followLinks=*/false);
}

QStringList ProceduralPackageStore::packageDirs(const QString &root)
{
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return {};
    if (QFileInfo(root).isSymLink()) {
        qWarning("ProceduralPackageStore: skip %s: the folder is a link", qPrintable(root));
        return {};
    }
    QStringList out;
    for (const QFileInfo &info : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = info.absoluteFilePath();
        if (!QFileInfo::exists(QDir(dir).filePath(QStringLiteral("procedural.json"))))
            continue;
        if (const auto files = packageFiles(dir); !files) {
            qWarning("ProceduralPackageStore: skip %s: %s", qPrintable(dir), qPrintable(files.error()));
            continue;
        }
        if (out.size() == kMaxPackages) {
            qWarning("ProceduralPackageStore: %s has more than %d packages", qPrintable(root), kMaxPackages);
            break;
        }
        out.append(dir);
    }
    return out;
}

drift::ProceduralPackage ProceduralPackageStore::loadProjectPackage(const QString &packageDir, QString *errorOut,
                                                                    const ProceduralPackageLoader::Overrides &overrides,
                                                                    bool hashContent)
{
    drift::ProceduralPackage package = ProceduralPackageLoader::loadPackage(packageDir, errorOut, overrides, hashContent);
    if (!package.valid)
        return package;
    // Manifest paths may be absolute or climb out; opening one is a file read (a network one
    // for a UNC path on Windows) the author of the project would choose.
    const bool escapes = (!package.thumbnailPath.isEmpty() && !isInside(package.thumbnailPath, packageDir))
        || std::any_of(package.parameters.cbegin(), package.parameters.cend(), [&](const drift::EffectParamSpec &spec) {
               return (spec.isFilePath() || spec.isSampler()) && !spec.defaultString.isEmpty()
                   && (QDir::isAbsolutePath(spec.defaultString) || spec.defaultString.contains(QLatin1String("..")))
                   && !isInside(spec.defaultString, packageDir);
           });
    if (escapes) {
        package.valid = false;
        package.errorMessage = QStringLiteral("it names a file outside its folder");
        if (errorOut)
            *errorOut = package.errorMessage;
        return package;
    }
    if (!package.assetFiles.isEmpty()) {
        package.sourceHash = QString::fromLatin1(
            QCryptographicHash::hash((package.sourceHash + QLatin1Char('\n') + package.packageDir).toUtf8(),
                                     QCryptographicHash::Sha256).toHex());
    }
    return package;
}

QList<drift::ProceduralPackage> ProceduralPackageStore::loadProjectPackages(const QString &root)
{
    QList<drift::ProceduralPackage> out;
    QSet<QString> seen;
    for (const QString &dir : packageDirs(root)) {
        QString error;
        const drift::ProceduralPackage package = loadProjectPackage(dir, &error, {}, /*hashContent=*/true);
        if (!package.valid) {
            qWarning("ProceduralPackageStore: skip %s: %s", qPrintable(dir), qPrintable(error));
            continue;
        }
        if (seen.contains(package.id))
            continue;
        seen.insert(package.id);
        out.append(package);
    }
    return out;
}

bool ProceduralPackageStore::samePackage(const QString &dirA, const QString &dirB)
{
    const auto a = listFiles(dirA, true);
    const auto b = listFiles(dirB, true);
    return a && b && sameContents(*a, *b);
}

QString ProceduralPackageStore::folderFor(const QString &root, const QString &id, const QString &wanted)
{
    const QDir rootDir(root);
    const QStringList existing = rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &candidate : existing) {
        if (!id.isEmpty() && manifestId(rootDir.filePath(candidate)) == id)
            return candidate;
    }
    const QString stem = isSafeName(wanted) ? wanted : QStringLiteral("package");
    QString name = stem;
    for (int n = 2; existing.contains(name, Qt::CaseInsensitive); ++n)
        name = QStringLiteral("%1-%2").arg(stem).arg(n);
    return name;
}

Expected<QString> ProceduralPackageStore::copyPackage(const QString &packageDir, const QString &root)
{
    const auto files = listFiles(packageDir, /*followLinks=*/isUserPackageDir(packageDir));
    if (!files)
        return std::unexpected(QCoreApplication::translate("ProceduralPackageStore", "Couldn’t copy %1: %2").arg(QFileInfo(packageDir).fileName(), files.error()));

    const QDir rootDir(root);
    const QString target = rootDir.filePath(folderFor(root, manifestId(packageDir), QFileInfo(packageDir).fileName()));
    if (const auto current = listFiles(target, false); current && !current->isEmpty() && sameContents(*files, *current))
        return target;

    const QString error = QCoreApplication::translate("ProceduralPackageStore", "Couldn’t write %1").arg(QDir::toNativeSeparators(target));
    const QString staging = rootDir.filePath(QStringLiteral(".copy-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!QDir().mkpath(staging))
        return std::unexpected(error);
    for (const QFileInfo &info : *files) {
        if (!QFile::copy(info.absoluteFilePath(), QDir(staging).filePath(info.fileName()))) {
            QDir(staging).removeRecursively();
            return std::unexpected(error);
        }
    }
    // The old folder steps aside first, so a rename that fails can put it back.
    const QString aside = staging + QStringLiteral("-old");
    const bool replacing = QFileInfo::exists(target);
    if ((replacing && !QDir().rename(target, aside)) || !QDir().rename(staging, target)) {
        if (replacing && !QFileInfo::exists(target))
            QDir().rename(aside, target);
        QDir(staging).removeRecursively();
        return std::unexpected(error);
    }
    QDir(aside).removeRecursively();
    return target;
}

Expected<> ProceduralPackageStore::copyAll(const QString &from, const QString &root)
{
    Expected<> status;
    for (const QString &dir : packageDirs(from)) {
        if (const auto copied = copyPackage(dir, root); !copied && status)
            status = std::unexpected(copied.error());
    }
    return status;
}

namespace {

// `visited`: composite timelines already searched. One is searched whole, whatever part of it shows.
bool drawsWithheldCode(const drift::Project &project, const QList<drift::Track> &tracks, drift::TimeUs startUs,
                       drift::TimeUs endUs, QSet<QString> *visited)
{
    for (const drift::Track &track : tracks) {
        if (track.hidden)
            continue;
        // A transition draws its clips past their ends.
        drift::TimeUs pad = 0;
        for (const drift::Transition &transition : track.transitions)
            pad = std::max(pad, transition.durationUs);
        for (const drift::Clip &clip : track.clips) {
            if (!clip.enabled || clip.timelineStart - pad >= endUs || clip.timelineEnd() + pad <= startUs)
                continue;
            if (clip.type == drift::ClipType::Procedural
                && proceduralForId(clip.procedural.packageId, project.id()).codeWithheld)
                return true;
            if (clip.type == drift::ClipType::Composite && !visited->contains(clip.sequenceId)) {
                visited->insert(clip.sequenceId);
                if (drawsWithheldCode(project, project.sequenceTracks(clip.sequenceId), 0,
                                      std::numeric_limits<drift::TimeUs>::max(), visited))
                    return true;
            }
        }
    }
    return false;
}

} // namespace

bool ProceduralPackageStore::drawsWithheldCode(const drift::Project &project, drift::TimeUs startUs, drift::TimeUs endUs)
{
    if (withheldProcedurals(project.id()).isEmpty())
        return false;
    QSet<QString> visited{project.activeSequenceId()};
    return ::drawsWithheldCode(project, project.tracks(), startUs, endUs, &visited);
}

Expected<bool> ProceduralPackageStore::adoptUsedPackages(const drift::Project &project, const QString &root)
{
    QSet<QString> used;
    project.forEachTrackList([&](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.type == drift::ClipType::Procedural)
                    used.insert(clip.procedural.packageId);
            }
        }
    });
    if (used.isEmpty() || root.isEmpty())
        return false;
    for (const QString &dir : packageDirs(root))
        used.remove(manifestId(dir));

    bool added = false;
    Expected<bool> status = false;
    for (const QString &id : std::as_const(used)) {
        const drift::ProceduralPackage package = libraryProceduralForId(id);
        if (!package.valid || !isUserPackageDir(package.packageDir))
            continue;
        if (const auto copied = copyPackage(package.packageDir, root); copied)
            added = true;
        else
            status = std::unexpected(copied.error());
    }
    if (status)
        return added;
    return status;
}
