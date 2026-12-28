#pragma once

#include "core/project/parts/PartTypes.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// A project document as parts and back, as JSON. SaveParts (.drift) and ProjectFolder (.driftproj) both go
// through here. The document is Project::toJson(true) plus optional `guides`, `session` and `recovery`
// objects.
namespace drift::parts {

// A part this build could not read, or read only in part, kept so that saving does not lose it.
struct PreservedPart
{
    QString path;
    QString type;
    QByteArray bytes;
    // Not read at all: written back on every save. Otherwise it is written back while our version of it is
    // still `baseline`.
    bool skipped = true;
    // What our version of this part is identified by, across a rename of its track (partSlot); empty for an
    // unknown type.
    QString slot;
    // For a part in a track directory: the track it goes with. Its entries under "clips" go with their clips.
    QString sequenceId;
    QString trackId;
    // Skipped, but an older part for the same slot was read ("text.v1.json"), so ours is not to be dropped.
    bool besideOurs = false;
    // Digest of the part we would have written for this slot right after loading; empty when none.
    QByteArray baseline;
};

struct PreservedParts
{
    QList<PreservedPart> parts;
    bool isEmpty() const { return parts.isEmpty(); }
};

// What a load could not take as it was. Entries are part paths, with "#<clip id>" when one clip of the
// part is meant.
struct LoadReport
{
    QStringList repaired; // read from the mirror
    QStringList lost;     // damaged, in both copies
    QStringList newer;    // of a newer Drift: skipped and preserved
    bool isEmpty() const { return repaired.isEmpty() && lost.isEmpty() && newer.isEmpty(); }
};

struct SplitOptions
{
    // Media paths inside it are written relative to it. Empty: paths are written as they are.
    QString rootDir;
    // Folder form: `$schema` references, clips sorted by start.
    bool forFolder = false;
    const PreservedParts *preserved = nullptr;
    // For tests of version changes.
    const PartTable *table = nullptr;
};

PartSet splitDocument(const QJsonObject &doc, const SplitOptions &options);

// Pieces of splitDocument, for the undo history, which has many nearly equal documents to split.
// File name -> bytes of one track's directory; `dir` only matters in folder form.
QMap<QString, QByteArray> splitTrack(QJsonObject track, const QString &dir, const SplitOptions &options);
QString trackDirName(int index, int count, const QString &type, const QString &name);
QStringList sequenceDirs(const QStringList &sequenceIds);

// Fills the baselines from `ours`, the parts of the project as it was loaded.
void recordBaseline(PreservedParts &preserved, const PartSet &ours);

struct JoinIssue
{
    enum class Kind {
        Damaged, // cannot be read; left out
        Newer,   // skipped and preserved
        Refused, // an essential part of a newer Drift: the project must not be opened
        Warning,
    };
    Kind kind = Kind::Damaged;
    QString path;
    QString clipId; // when only one clip of the part is meant
    QString message;
    int line = 1;
    int column = 1;
};

struct JoinedPart
{
    QString path;
    QJsonObject json;
};

struct JoinedTrack
{
    QString dir;
    QJsonObject settings;
    QList<QJsonObject> clips; // core and feature keys together
};

struct JoinedSequence
{
    QString id;
    QList<JoinedTrack> tracks;
};

struct JoinedDocument
{
    // The project object without what is listed apart below. Bin folders, markers and rhythm maps are in
    // `bin`, `markers` and `rhythm` under the project object's names for them.
    QJsonObject project;
    QJsonObject bin;
    QJsonObject markers;
    QJsonObject rhythm;
    std::optional<QJsonObject> guides;
    std::optional<QJsonObject> session;
    std::optional<QJsonObject> recovery;
    QList<JoinedPart> assets;      // in bin order
    QList<JoinedPart> transcripts; // the file name is the asset id
    QList<JoinedTrack> tracks;
    QList<JoinedSequence> sequences;

    bool hasProject = false;
    bool sawTrack = false; // a track part exists, readable or not
    PreservedParts preserved; // without baselines
    QList<JoinIssue> issues;

    bool refused() const;
    // The flat document splitDocument takes.
    QJsonObject toDoc() const;
};

struct JoinOptions
{
    QString rootDir;
    bool forFolder = false;
    const PartTable *table = nullptr;
};

// Never fails: what cannot be read is in `issues`. History parts are ignored.
JoinedDocument joinDocument(const PartSet &parts, const JoinOptions &options);

} // namespace drift::parts
