#include "core/project/folder/OldFolderLayout.h"

#include "core/project/parts/PartTypes.h"

#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cstring>

namespace drift::projdir {

namespace {

const QStringList &sidecarNames()
{
    static const QStringList names{QStringLiteral("keyframes"), QStringLiteral("masks"), QStringLiteral("effects"),
                                   QStringLiteral("payload")};
    return names;
}

void absolutize(QJsonObject &object, const QString &key, const QString &root)
{
    const QString value = object.value(key).toString();
    if (value.isEmpty() || root.isEmpty() || !QDir::isRelativePath(value)
        || value.contains(QLatin1String("://")))
        return;
    object.insert(key, QDir::cleanPath(root + QLatin1Char('/') + value));
}

// "07-video-intro.json" sorts by 7, then by the rest, so a hand-added "10-..." lands after "9-...".
bool naturalLess(const QString &a, const QString &b)
{
    const auto lead = [](const QString &s) {
        int n = 0;
        while (n < s.size() && s.at(n).isDigit())
            ++n;
        return n ? s.left(n).toLongLong() : -1;
    };
    const qint64 na = lead(a);
    const qint64 nb = lead(b);
    if (na != nb)
        return na < nb;
    return a < b;
}

QStringList filesUnder(const FileMap &files, const QString &prefix)
{
    QStringList out;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        if (it.key().startsWith(prefix) && it.key().endsWith(QLatin1String(".json"))
            && !it.key().mid(prefix.size()).contains(QLatin1Char('/')))
            out.append(it.key());
    }
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        return naturalLess(a.section(QLatin1Char('/'), -1), b.section(QLatin1Char('/'), -1));
    });
    return out;
}

struct Reader
{
    const FileMap &files;
    QList<Problem> &problems;
    bool ok = true;

    bool read(const QString &file, QJsonObject *out)
    {
        QJsonValue value;
        Problem problem;
        if (!parseJsonFile(file, files.value(file), &value, &problem)) {
            problems.append(problem);
            ok = false;
            return false;
        }
        if (!value.isObject()) {
            problems.append({file, 1, 1, QStringLiteral("Expected a JSON object")});
            ok = false;
            return false;
        }
        *out = value.toObject();
        // The new layout's too: a conversion that was cut short leaves some of its files behind.
        parts::removeReservedKeys(*out);
        return true;
    }
};

QJsonArray joinTracks(Reader &reader, const FileMap &files, const QString &dir, const QString &root,
                      QSet<QString> &claimedSidecars)
{
    QJsonArray tracks;
    for (const QString &file : filesUnder(files, dir + QLatin1Char('/'))) {
        QJsonObject track;
        if (!reader.read(file, &track))
            continue;
        QJsonArray clips;
        for (const QJsonValue &v : track.value(QStringLiteral("clips")).toArray()) {
            QJsonObject clip = v.toObject();
            const QString clipId = clip.value(QStringLiteral("id")).toString();
            const QString sidecar = safeId(clipId);
            const QStringList declared = [&] {
                QStringList l;
                for (const QJsonValue &g : clip.value(QStringLiteral("sidecars")).toArray())
                    l.append(g.toString());
                return l;
            }();
            clip.remove(QStringLiteral("sidecars"));
            if (!clipId.isEmpty()) {
                for (const QString &group : sidecarNames()) {
                    const QString path = QStringLiteral("sidecars/%1/%2.json").arg(sidecar, group);
                    if (!files.contains(path)) {
                        if (declared.contains(group))
                            reader.problems.append({file, 1, 1,
                                                    QStringLiteral("Clip %1 lists sidecar \"%2\" but %3 is missing")
                                                        .arg(clipId, group, path),
                                                    QStringLiteral("warning")});
                        continue;
                    }
                    QJsonObject payload;
                    if (!reader.read(path, &payload))
                        continue;
                    claimedSidecars.insert(path);
                    for (auto it = payload.constBegin(); it != payload.constEnd(); ++it)
                        clip.insert(it.key(), it.value());
                }
            }
            absolutize(clip, QStringLiteral("path"), root);
            clips.append(clip);
        }
        track.insert(QStringLiteral("clips"), clips);
        tracks.append(track);
    }
    return tracks;
}

} // namespace

bool isOldLayout(const FileMap &files)
{
    QJsonValue project;
    if (parseJsonFile(QStringLiteral("project.json"), files.value(QStringLiteral("project.json")), &project, nullptr)) {
        const QJsonObject object = project.toObject();
        return object.contains(QStringLiteral("version")) && !object.contains(QStringLiteral("$version"));
    }
    return false;
}

bool isOldLayoutFile(const QString &path)
{
    static const QRegularExpression pattern(
        QStringLiteral("^((timeline|sequences/[^/]+)/tracks/[^/]+|sidecars/[^/]+/(keyframes|masks|effects|payload))\\.json$"));
    return pattern.match(path).hasMatch();
}

JoinResult joinOldLayout(const FileMap &files, const QString &rootDir)
{
    JoinResult result;
    Reader reader{files, result.problems};

    QJsonObject doc;
    if (!files.contains(QStringLiteral("project.json"))) {
        result.problems.append({QStringLiteral("project.json"), 1, 1, QStringLiteral("project.json is missing")});
        result.ok = false;
        return result;
    }
    reader.read(QStringLiteral("project.json"), &doc);

    QJsonObject bin;
    if (files.contains(QStringLiteral("bin.json")))
        reader.read(QStringLiteral("bin.json"), &bin);
    doc.insert(QStringLiteral("binFolders"), bin.value(QStringLiteral("folders")).toArray());

    QJsonObject markers;
    if (files.contains(QStringLiteral("markers.json")))
        reader.read(QStringLiteral("markers.json"), &markers);
    doc.insert(QStringLiteral("bookmarks"), markers.value(QStringLiteral("markers")).toArray());

    if (files.contains(QStringLiteral("guides.json"))) {
        QJsonObject guides;
        if (reader.read(QStringLiteral("guides.json"), &guides))
            doc.insert(QStringLiteral("guides"), guides);
    }

    // Order from bin.json; files it does not list (added by hand) follow in file-name order.
    QHash<QString, QJsonObject> byId;
    QStringList fileOrder;
    for (const QString &file : filesUnder(files, QStringLiteral("assets/"))) {
        QJsonObject asset;
        if (!reader.read(file, &asset))
            continue;
        const QString id = asset.value(QStringLiteral("id")).toString();
        const QString transcript = QStringLiteral("transcripts/%1.json").arg(safeId(id));
        if (files.contains(transcript)) {
            QJsonObject body;
            if (reader.read(transcript, &body))
                asset.insert(QStringLiteral("transcript"), body);
        }
        absolutize(asset, QStringLiteral("path"), rootDir);
        byId.insert(id, asset);
        fileOrder.append(id);
    }
    QJsonArray assets;
    QSet<QString> placed;
    for (const QJsonValue &v : bin.value(QStringLiteral("assetOrder")).toArray()) {
        const QString id = v.toString();
        if (byId.contains(id) && !placed.contains(id)) {
            assets.append(byId.value(id));
            placed.insert(id);
        }
    }
    for (const QString &id : fileOrder) {
        if (!placed.contains(id)) {
            assets.append(byId.value(id));
            placed.insert(id);
        }
    }
    doc.insert(QStringLiteral("assets"), assets);

    QSet<QString> claimed;
    doc.insert(QStringLiteral("tracks"),
               joinTracks(reader, files, QStringLiteral("timeline/tracks"), rootDir, claimed));

    QJsonArray sequences;
    QStringList seqFiles;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1String("sequences/")) && it.key().endsWith(QLatin1String("/sequence.json")))
            seqFiles.append(it.key());
    }
    QList<QJsonObject> sequenceDocs;
    for (const QString &file : seqFiles) {
        QJsonObject sequence;
        if (!reader.read(file, &sequence))
            continue;
        const QString dir = file.left(file.size() - int(strlen("/sequence.json")));
        sequence.insert(QStringLiteral("tracks"),
                        joinTracks(reader, files, dir + QStringLiteral("/tracks"), rootDir, claimed));
        sequenceDocs.append(sequence);
    }
    std::sort(sequenceDocs.begin(), sequenceDocs.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(QStringLiteral("id")).toString() < b.value(QStringLiteral("id")).toString();
    });
    for (const QJsonObject &sequence : std::as_const(sequenceDocs))
        sequences.append(sequence);
    if (!sequences.isEmpty())
        doc.insert(QStringLiteral("sequences"), sequences);

    result.ok = reader.ok;
    if (result.ok)
        result.doc = doc;
    return result;
}

} // namespace drift::projdir
