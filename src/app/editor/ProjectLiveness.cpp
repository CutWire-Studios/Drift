#include "app/editor/ProjectLiveness.h"

#include "core/base/ZipArchive.h"
#include "core/project/parts/PartTypes.h"
#include "engine/project/ProjectBundle.h"
#include "engine/project/ProjectDependencies.h"
#include "core/storage/StorageManager.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace drift {

namespace {

// Every string in a project document, without deserializing it. Used to work out what the
// recovery snapshot still points at: collecting all strings rather than the path-shaped ones
// deliberately errs wide, because every entry here only spares a file from being swept.
void collectJsonStrings(const QJsonValue &value, QSet<QString> *out)
{
    if (value.isString()) {
        out->insert(value.toString());
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue &item : array)
            collectJsonStrings(item, out);
    } else if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
            collectJsonStrings(it.value(), out);
    }
}

// Letters, digits and the punctuation Drift's own names use. The same rule cuts up the names looked for
// and the text searched, so a name with a space is found as its pieces.
bool isNameChar(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') || c == QLatin1Char('.');
}

template <typename Fn>
void forEachToken(const QString &text, Fn &&fn)
{
    qsizetype start = -1;
    for (qsizetype i = 0; i <= text.size(); ++i) {
        if (i < text.size() && isNameChar(text.at(i))) {
            if (start < 0)
                start = i;
            continue;
        }
        if (start >= 0 && i - start <= 255)
            fn(text.mid(start, i - start).toLower());
        start = -1;
    }
}

QStringList tokensOf(const QString &name)
{
    QStringList out;
    forEachToken(name, [&out](const QString &token) { out.append(token); });
    return out;
}

QString stemOf(const QString &fileName)
{
    const qsizetype dot = fileName.indexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName;
}

bool modifiedSince(const QFileInfo &info, const QDateTime &start)
{
    return info.lastModified() >= start || (info.birthTime().isValid() && info.birthTime() >= start);
}

} // namespace

std::optional<SessionContents> readSessionContents(const RecoveryStore &store, const QString &id)
{
    std::optional<SessionContents> out;
    store.read(id, [&out](const QByteArray &bytes) {
        SessionContents contents;
        QJsonObject recovery;
        if (zip::looksLikeZip(bytes)) {
            QByteArray copy = bytes;
            QBuffer buffer(&copy);
            buffer.open(QIODevice::ReadOnly);
            const auto stored = bundle::readStoredParts(buffer);
            if (!stored || (stored->parts.isEmpty() && stored->mirror.isEmpty()))
                return false;
            contents.projectId = stored->manifest.projectId;
            for (const parts::PartSet &set : {stored->parts, stored->mirror}) {
                for (auto it = set.cbegin(); it != set.cend(); ++it) {
                    const QJsonObject part = QJsonDocument::fromJson(it.value()).object();
                    collectJsonStrings(part, &contents.strings);
                    if (it.key() == QLatin1String("recovery.json"))
                        recovery = part;
                }
            }
        } else {
            QByteArray json = bytes;
            if (bundle::isCompressedText(bytes) && !bundle::decompressText(bytes, &json))
                return false;
            const QJsonObject root = QJsonDocument::fromJson(json).object();
            if (root.isEmpty())
                return false;
            collectJsonStrings(root, &contents.strings);
            contents.projectId = root.value(QStringLiteral("project")).toObject().value(QStringLiteral("id")).toString();
            recovery = root.value(QStringLiteral("__recovery")).toObject();
        }
        contents.meta.originalPath = recovery.value(QStringLiteral("originalPath")).toString();
        contents.meta.projectName = recovery.value(QStringLiteral("projectName")).toString();
        contents.meta.savedAt = recovery.value(QStringLiteral("savedAt")).toString();
        contents.meta.packagesDir = recovery.value(QStringLiteral("packagesDir")).toString();
        out = std::move(contents);
        return true;
    });
    return out;
}

QStringList projectMediaPaths(const Project &project)
{
    QStringList list;
    for (const MediaAsset &asset : project.assets())
        list.append(asset.path);
    for (const bundle::MediaEntry &entry : bundle::collectMedia(project, false))
        list.append(entry.originalPath);
    list.removeDuplicates();
    return list;
}

ProjectLiveness projectLiveness(const QString &appData, const QStringList &recentPaths,
                                const Project &project, const QSet<QString> &historyMedia)
{
    ProjectLiveness out;
    QSet<QString> &live = out.live;
    QSet<QString> &liveFiles = out.liveFiles;

    // A project's own id is not the only directory it depends on: a Save As copy gets a fresh id
    // but inherits the original's freeze frames, captures and media edits, which stay where they
    // were written. Liveness therefore follows the references as well, or the first sweep after
    // the original left the recents list would take the copy's media with it.
    const QString projectsRoot = QDir::cleanPath(QDir(appData).filePath(storage::subfolder(storage::Location::Projects)));
    const auto keepOwnerOf = [&](const QString &path) {
        if (path.isEmpty())
            return;
        const QString clean = QDir::cleanPath(path);
        if (!clean.startsWith(projectsRoot + QLatin1Char('/')))
            return;
        const QString rest = clean.mid(projectsRoot.size() + 1);
        const int slash = rest.indexOf(QLatin1Char('/'));
        live.insert(slash < 0 ? rest : rest.left(slash));
    };

    for (const QString &path : recentPaths) {
        const auto info = bundle::readManifest(path);
        if (!info) {
            out.unreadableRecent = true;
            continue;
        }
        live.insert(info->projectId);
        live.insert(bundleMediaKey(info->projectId, path));
        for (const bundle::MediaEntry &media : info->media) {
            // Only referencing entries name a path on this machine; an embedded one records where
            // the file was on whatever machine packed it, and keepOwnerOf simply will not match.
            if (!media.embedded)
                keepOwnerOf(media.originalPath);
        }
        for (const bundle::MediaEntry &media : info->media)
            liveFiles.insert(media.originalPath);
    }

    // A recovery snapshot is the only record of a session that was never saved, and it is a
    // project document like any other: its id names an extraction dir that appears in no manifest
    // — freeze frames are written straight into it — and its paths name derived artifacts nothing
    // else refers to. Every session still on disk counts, this process's, a running peer's and a
    // crashed one's alike, and so does a save that was only made in the pending-saves folder.
    const RecoveryStore recoveryStore(appData);
    const QList<RecoverySession> sessions = recoveryStore.allSessions();
    for (const RecoverySession &session : sessions) {
        if (session.kind == RecoverySession::Kind::PendingSave) {
            const auto info = bundle::readManifest(session.files.constFirst());
            if (!info)
                continue;
            live.insert(info->projectId);
            live.insert(projectPathKey(info->projectId));
            for (const bundle::MediaEntry &media : info->media)
                liveFiles.insert(media.originalPath);
            continue;
        }
        const auto recovery = readSessionContents(recoveryStore, session.id);
        if (!recovery)
            continue;
        liveFiles.unite(recovery->strings);
        // Its procedural packages exist nowhere but in the folder its id names.
        if (!recovery->projectId.isEmpty()) {
            live.insert(recovery->projectId);
            live.insert(projectPathKey(recovery->projectId));
        }
    }
    live.insert(projectPathKey(project.id()));
    for (const MediaAsset &asset : project.assets())
        liveFiles.insert(asset.path);
    liveFiles.unite(historyMedia);
    return out;
}

LiveNames::LiveNames(const QList<ProjectDataItem> &candidates)
{
    for (const ProjectDataItem &item : candidates) {
        const QString name = QFileInfo(item.path).fileName();
        for (const QString &token : tokensOf(name) + tokensOf(stemOf(name)))
            m_wanted.insert(token);
    }
}

bool LiveNames::contains(const QString &fileName) const
{
    const auto allFound = [this](const QStringList &tokens) {
        return std::all_of(tokens.begin(), tokens.end(),
                           [this](const QString &token) { return m_found.contains(token); });
    };
    // Also by stem: a sidecar has the name of the file it belongs to.
    return allFound(tokensOf(fileName)) || allFound(tokensOf(stemOf(fileName)));
}

void LiveNames::addText(const QString &text)
{
    const auto add = [this](const QString &token) {
        if (m_wanted.contains(token))
            m_found.insert(token);
        if (const QString stem = stemOf(token); m_wanted.contains(stem))
            m_found.insert(stem);
    };
    forEachToken(text, add);
    if (text.contains(QLatin1Char('%')))
        forEachToken(QUrl::fromPercentEncoding(text.toUtf8()), add);
}

void LiveNames::addProjectId(const QString &id, const QString &path)
{
    if (!id.isEmpty()) {
        addText(id);
        addText(projectPathKey(id));
        m_projectKeys.insert(projectPathKey(id));
    }
    if (!path.isEmpty())
        addText(bundleMediaKey(id, path));
}

void LiveNames::addProject(const Project &project)
{
    addText(QJsonDocument(project.toJson(false)).toJson(QJsonDocument::Compact));
    for (const bundle::MediaEntry &media : bundle::collectMedia(project, false))
        addText(media.originalPath);
    addProjectId(project.id());
}

bool LiveNames::addProjectFile(const QString &path)
{
    if (QFileInfo(path).isDir())
        return addProjectFolder(path);

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.peek(64);
    const QByteArray start = head.trimmed();
    if (bundle::isCompressedText(head) || start.startsWith('{') || start.startsWith('[')) {
        QByteArray json = file.readAll();
        if (bundle::isCompressedText(head)) {
            const QByteArray stored = std::exchange(json, {});
            if (!bundle::decompressText(stored, &json))
                return false;
        }
        const QJsonDocument document = QJsonDocument::fromJson(json);
        if (document.isNull())
            return false;
        addText(json);
        const QJsonObject root = document.object();
        addProjectId(root.value(QStringLiteral("project")).toObject().value(QStringLiteral("id")).toString());
        addProjectId(root.value(QStringLiteral("id")).toString());
        return true;
    }

    if (zip::looksLikeZip(head)) {
        const auto stored = bundle::readStoredParts(file);
        if (!stored || stored->indexDamaged || (stored->parts.isEmpty() && stored->mirror.isEmpty()))
            return false;
        for (const QString &damaged : stored->damaged) {
            if (!stored->mirror.contains(damaged))
                return false;
        }
        for (const parts::PartSet &set : {stored->parts, stored->mirror}) {
            for (const QByteArray &part : set)
                addText(part);
        }
    }
    file.close();
    const auto info = bundle::readManifest(path);
    if (!info)
        return false;
    addText(info->document);
    for (const bundle::MediaEntry &media : info->media)
        addText(media.originalPath);
    addProjectId(info->projectId, path);
    return true;
}

// Read as text: composing one runs its scripts.
bool LiveNames::addProjectFolder(const QString &path)
{
    static const QSet<QString> kText{
        QStringLiteral("json"), QStringLiteral("jsonl"), QStringLiteral("js"),   QStringLiteral("mjs"),
        QStringLiteral("ts"),   QStringLiteral("csv"),   QStringLiteral("tsv"),  QStringLiteral("txt"),
        QStringLiteral("md"),   QStringLiteral("srt"),   QStringLiteral("vtt"),  QStringLiteral("svg"),
        QStringLiteral("xml"),  QStringLiteral("html"),  QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("driftproj")};
    bool any = false;
    QDirIterator it(path, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (!kText.contains(it.fileInfo().suffix().toLower()))
            continue;
        QFile file(it.filePath());
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const QByteArray text = file.readAll();
        addText(text);
        if (it.fileInfo().suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
            const QJsonDocument document = QJsonDocument::fromJson(text);
            any = any || document.isObject();
            addProjectId(document.object().value(QStringLiteral("id")).toString());
        }
    }
    return any;
}

QStringList projectDataFolders(const QString &appData, const QString &cacheRoot)
{
    QStringList out;
    for (const storage::LocationInfo &row : storage::locations()) {
        if (row.category != storage::Category::ProjectData)
            continue;
        // Only the app data and the cache hold project data.
        const QString folder = QDir(row.root == storage::Root::Cache ? cacheRoot : appData)
                                   .filePath(QLatin1String(row.subfolder));
        // projects/ comes first: unusedProjectData reads it as a folder per project.
        if (row.location == storage::Location::Projects)
            out.prepend(folder);
        else
            out.append(folder);
    }
    return out;
}

UnusedData unusedProjectData(const UnusedDataInput &input)
{
    const QDir base(input.appData);
    QList<ProjectDataItem> candidates;
    const QStringList folders = projectDataFolders(input.appData, input.cacheRoot);
    for (qsizetype i = 0; i < folders.size(); ++i) {
        const bool wantDirs = i == 0; // projects/ holds a folder per project, the others loose files
        const QString folder = QFileInfo(folders.at(i)).canonicalFilePath();
        if (folder.isEmpty())
            continue;
        const QFileInfoList entries = QDir(folder).entryInfoList(
            (wantDirs ? QDir::Dirs : QDir::Files) | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const QFileInfo &entry : entries) {
            // A job running now may not have put its output into the project yet.
            if (modifiedSince(entry, input.sessionStart))
                continue;
            ProjectDataItem item{.path = entry.absoluteFilePath(), .isDir = wantDirs,
                                 .bytes = wantDirs ? 0 : entry.size()};
            bool recent = false;
            if (wantDirs) {
                QDirIterator it(item.path, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot,
                                QDirIterator::Subdirectories);
                while (it.hasNext() && !recent) {
                    it.next();
                    const QFileInfo info = it.fileInfo();
                    if (info.isSymLink())
                        continue;
                    recent = modifiedSince(info, input.sessionStart);
                    if (info.isFile())
                        item.bytes += info.size();
                }
            }
            if (!recent)
                candidates.append(item);
        }
    }
    if (candidates.isEmpty())
        return {};

    LiveNames names(candidates);
    names.addProject(input.project);
    names.addProject(input.clipboard);
    for (const QString &path : input.extraNames)
        names.addText(path);
    QSet<QString> historyMedia;
    for (const HistoryCapture::Step &step : input.history.steps) {
        for (const HistoryStatePtr &state : {step.before, step.after}) {
            const QStringList paths = state->mediaPaths(projectMediaPaths);
            for (const QString &path : paths)
                historyMedia.insert(path);
        }
    }
    const ProjectLiveness liveness =
        projectLiveness(input.appData, input.recentPaths, input.project, historyMedia);
    for (const QSet<QString> &set : {liveness.live, liveness.liveFiles}) {
        for (const QString &text : set)
            names.addText(text);
    }

    const auto blocked = [](const QString &reason) { return UnusedData{.items = {}, .blocked = reason}; };

    for (const QString &path : input.recentPaths) {
        if (!names.addProjectFile(path))
            return blocked(QCoreApplication::translate("StorageController",
                                                       "The recent project “%1” can’t be read, so Drift can’t tell "
                                                       "which project data is unused. Reconnect its drive or remove "
                                                       "it from the recent projects.")
                               .arg(QFileInfo(path).fileName()));
    }

    const QString badSession = QCoreApplication::translate("StorageController",
                                                           "A recovered session or unfinished save can’t be read, "
                                                           "so Drift can’t tell which project data is unused.");
    const QList<RecoverySession> sessions = RecoveryStore(input.appData).allSessions();
    for (const RecoverySession &session : sessions) {
        bool readable = session.files.isEmpty();
        for (const QString &file : session.files)
            readable = names.addProjectFile(file) || readable;
        if (!readable)
            return blocked(badSession);
    }
    const QFileInfoList pending = QDir(base.filePath(storage::subfolder(storage::Location::PendingSaves)))
                                      .entryInfoList({QStringLiteral("*.drift")}, QDir::Files);
    for (const QFileInfo &file : pending) {
        if (!names.addProjectFile(file.absoluteFilePath()))
            return blocked(badSession);
    }

    const QFileInfoList snapshots =
        QDir(base.filePath(storage::subfolder(storage::Location::History)))
            .entryInfoList({QStringLiteral("*.drift"), QStringLiteral("*.json")}, QDir::Files);
    for (const QFileInfo &file : snapshots) {
        if (!names.addProjectFile(file.absoluteFilePath()))
            return blocked(QCoreApplication::translate("StorageController",
                                                       "The history snapshot “%1” can’t be read, so Drift can’t "
                                                       "tell which project data is unused.")
                               .arg(file.fileName()));
    }

    QDirIterator jobs(base.filePath(storage::subfolder(storage::Location::RenderQueue)),
                      {QStringLiteral("*.drift"), QStringLiteral("*.json")}, QDir::Files,
                      QDirIterator::Subdirectories);
    while (jobs.hasNext()) {
        const QString file = jobs.next();
        // A staging file is a job that was never queued; a crash can leave half of one.
        if (!names.addProjectFile(file) && !jobs.fileName().startsWith(QLatin1String("staging-")))
            return blocked(QCoreApplication::translate("StorageController",
                                                       "A render job can’t be read, so Drift can’t tell which "
                                                       "project data is unused. Remove finished jobs from the "
                                                       "render queue."));
    }

    // Backups of projects that are still around. The rest are of projects Drift no longer lists.
    const QSet<QString> projectKeys = names.projectKeys();
    for (const QString &key : projectKeys) {
        const QFileInfoList files =
            QDir(base.filePath(storage::subfolder(storage::Location::Backups) + QLatin1Char('/') + key)).entryInfoList(QDir::Files);
        for (const QFileInfo &file : files)
            (void)names.addProjectFile(file.absoluteFilePath());
    }

    // Libraries and other documents of Drift's own that may name a file made in a project.
    static const QSet<QString> kSearched = [] {
        QSet<QString> names;
        for (const storage::Location location :
             {storage::Location::Addons, storage::Location::Backups, storage::Location::Denoised,
              storage::Location::FaceTracks, storage::Location::GeneratedAudio, storage::Location::History,
              storage::Location::Imports, storage::Location::Mattes, storage::Location::PendingSaves,
              storage::Location::Projects, storage::Location::Recovery, storage::Location::RenderQueue,
              storage::Location::Reversed, storage::Location::Stabilization, storage::Location::Stems})
            names.insert(storage::subfolder(location));
        return names;
    }();
    const QFileInfoList others = base.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
    const auto addDocument = [&names](const QString &path) {
        QFile file(path);
        if (file.size() <= 16 * 1024 * 1024 && file.open(QIODevice::ReadOnly))
            names.addText(file.readAll());
    };
    for (const QFileInfo &entry : others) {
        if (entry.isFile() && entry.suffix() == QLatin1String("json"))
            addDocument(entry.absoluteFilePath());
        if (!entry.isDir() || kSearched.contains(entry.fileName()))
            continue;
        QDirIterator it(entry.absoluteFilePath(), {QStringLiteral("*.json")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
            addDocument(it.next());
    }

    UnusedData out;
    for (const ProjectDataItem &item : std::as_const(candidates)) {
        if (!names.contains(QFileInfo(item.path).fileName()))
            out.items.append(item);
    }
    return out;
}

} // namespace drift
