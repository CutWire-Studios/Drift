#include "core/project/folder/ProjectFolder.h"

#include "core/project/Project.h"
#include "core/project/folder/OldFolderLayout.h"
#include "core/project/folder/ProjectLint.h"
#include "core/project/folder/ProjectSchema.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace drift::projdir {

namespace {

const QString kProjectFile = QStringLiteral("project.json");

bool keyBefore(const QString &a, const QString &b)
{
    static const QStringList priority{QStringLiteral("$schema"), QStringLiteral("$type"),
                                      QStringLiteral("$version"), QStringLiteral("$minReader"),
                                      QStringLiteral("id"),
                                      QStringLiteral("type"), QStringLiteral("kind"),
                                      QStringLiteral("name")};
    const qsizetype pa = priority.indexOf(a);
    const qsizetype pb = priority.indexOf(b);
    if (pa >= 0 || pb >= 0) {
        if (pa < 0)
            return false;
        if (pb < 0)
            return true;
        return pa < pb;
    }
    return a < b;
}

void appendString(QByteArray &out, const QString &s)
{
    out += '"';
    const QByteArray utf8 = s.toUtf8();
    for (const char c : utf8) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static const char hex[] = "0123456789abcdef";
                out += "\\u00";
                out += hex[(c >> 4) & 0xF];
                out += hex[c & 0xF];
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

void appendNumber(QByteArray &out, double d)
{
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        out += QByteArray::number(static_cast<qint64>(d));
        return;
    }
    out += QByteArray::number(d, 'g', QLocale::FloatingPointShortest);
}

bool isScalar(const QJsonValue &v)
{
    return !v.isObject() && !v.isArray();
}

void appendValue(QByteArray &out, const QJsonValue &v, int depth, bool oneLine);

// Arrays of scalars that fit in 80 columns stay on one line, so keyframe times and vertex lists
// don't run to a line per number.
bool fitsOnOneLine(const QJsonArray &array, int depth)
{
    if (array.size() > 16)
        return false;
    for (const QJsonValue &v : array) {
        if (!isScalar(v))
            return false;
    }
    QByteArray line;
    appendValue(line, array, depth, true);
    return line.size() + depth * 2 <= 80;
}

void appendValue(QByteArray &out, const QJsonValue &v, int depth, bool oneLine)
{
    switch (v.type()) {
    case QJsonValue::Null:
    case QJsonValue::Undefined:
        out += "null";
        return;
    case QJsonValue::Bool:
        out += v.toBool() ? "true" : "false";
        return;
    case QJsonValue::Double:
        // An integer past 2^53 would lose digits as a double.
        if (const QVariant number = v.toVariant(); number.typeId() == QMetaType::LongLong)
            out += QByteArray::number(number.toLongLong());
        else
            appendNumber(out, v.toDouble());
        return;
    case QJsonValue::String:
        appendString(out, v.toString());
        return;
    case QJsonValue::Array: {
        const QJsonArray array = v.toArray();
        if (array.isEmpty()) {
            out += "[]";
            return;
        }
        const bool flat = oneLine || fitsOnOneLine(array, depth);
        out += '[';
        for (int i = 0; i < array.size(); ++i) {
            if (flat) {
                if (i)
                    out += ", ";
            } else {
                out += i ? ",\n" : "\n";
                out += QByteArray((depth + 1) * 2, ' ');
            }
            appendValue(out, array.at(i), depth + 1, flat);
        }
        if (!flat) {
            out += '\n';
            out += QByteArray(depth * 2, ' ');
        }
        out += ']';
        return;
    }
    case QJsonValue::Object: {
        const QJsonObject object = v.toObject();
        if (object.isEmpty()) {
            out += "{}";
            return;
        }
        QStringList keys = object.keys();
        std::sort(keys.begin(), keys.end(), keyBefore);
        out += '{';
        for (int i = 0; i < keys.size(); ++i) {
            if (oneLine) {
                if (i)
                    out += ", ";
            } else {
                out += i ? ",\n" : "\n";
                out += QByteArray((depth + 1) * 2, ' ');
            }
            appendString(out, keys.at(i));
            out += ": ";
            appendValue(out, object.value(keys.at(i)), depth + 1, oneLine);
        }
        if (!oneLine) {
            out += '\n';
            out += QByteArray(depth * 2, ' ');
        }
        out += '}';
        return;
    }
    }
}

} // namespace

QByteArray canonicalJson(const QJsonValue &value)
{
    QByteArray out;
    appendValue(out, value, 0, false);
    out += '\n';
    return out;
}

void lineColumnAt(const QByteArray &bytes, int offset, int *line, int *column)
{
    int l = 1;
    int lastBreak = -1;
    const int end = qMin(offset, int(bytes.size()));
    for (int i = 0; i < end; ++i) {
        if (bytes.at(i) == '\n') {
            ++l;
            lastBreak = i;
        }
    }
    *line = l;
    *column = end - lastBreak;
}

bool parseJsonFile(const QString &file, const QByteArray &bytes, QJsonValue *out, Problem *problem)
{
    QByteArray body = bytes;
    if (body.startsWith("\xEF\xBB\xBF"))
        body.remove(0, 3);
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError) {
        if (problem) {
            problem->file = file;
            problem->message = error.errorString();
            lineColumnAt(body, error.offset, &problem->line, &problem->column);
        }
        return false;
    }
    *out = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array());
    return true;
}

QString slugify(const QString &text, int maxLength)
{
    QString out;
    bool dash = false;
    for (const QChar c : text.normalized(QString::NormalizationForm_D)) {
        if (c.unicode() < 128 && c.isLetterOrNumber()) {
            out += c.toLower();
            dash = false;
        } else if (c.category() == QChar::Mark_NonSpacing) {
            continue;
        } else if (!dash && !out.isEmpty()) {
            out += QLatin1Char('-');
            dash = true;
        }
    }
    while (out.endsWith(QLatin1Char('-')))
        out.chop(1);
    if (out.size() > maxLength) {
        out.truncate(maxLength);
        while (out.endsWith(QLatin1Char('-')))
            out.chop(1);
    }
    return out;
}

QString safeId(const QString &id)
{
    QString out;
    for (const QChar c : id) {
        if (c.unicode() < 128 && (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')
                                  || c == QLatin1Char('.')))
            out += c;
        else
            out += QLatin1Char('%') + QStringLiteral("%1").arg(int(c.unicode()), 2, 16, QLatin1Char('0'));
    }
    if (out.isEmpty() || out.startsWith(QLatin1Char('.')))
        out.prepend(QLatin1Char('_'));
    return out;
}

FileMap splitProject(const QJsonObject &doc, const QString &rootDir, const parts::PreservedParts &preserved)
{
    parts::SplitOptions options;
    options.rootDir = rootDir;
    options.forFolder = true;
    options.preserved = &preserved;
    return parts::splitDocument(doc, options);
}

JoinResult joinProject(const FileMap &files, const QString &rootDir)
{
    if (isOldLayout(files))
        return joinOldLayout(files, rootDir);

    JoinResult result;
    if (!files.contains(kProjectFile)) {
        result.problems.append({kProjectFile, 1, 1, QStringLiteral("project.json is missing")});
        result.ok = false;
        return result;
    }
    const parts::JoinedDocument joined =
        parts::joinDocument(files, {.rootDir = rootDir, .forFolder = true, .table = nullptr});
    for (const parts::JoinIssue &issue : joined.issues) {
        using Kind = parts::JoinIssue::Kind;
        const bool fatal = issue.kind == Kind::Damaged || issue.kind == Kind::Refused;
        result.ok = result.ok && !fatal;
        Problem problem{issue.path, issue.line, issue.column, issue.message,
                        fatal ? QStringLiteral("error") : QStringLiteral("warning")};
        if (!issue.clipId.isEmpty())
            locateKey(files.value(issue.path), issue.clipId, {}, &problem.line, &problem.column);
        result.problems.append(problem);
    }
    if (!result.ok)
        return result;
    result.doc = joined.toDoc();
    result.doc.insert(QStringLiteral("version"), Project::kCurrentVersion);
    result.preserved = joined.preserved;
    if (!result.preserved.isEmpty()) {
        if (const auto project = Project::fromJson(result.doc)) {
            QJsonObject doc = project->toJson(true);
            if (joined.guides)
                doc.insert(QStringLiteral("guides"), *joined.guides);
            parts::recordBaseline(result.preserved, splitProject(doc, rootDir));
        }
    }
    return result;
}

namespace {

// The top-level files and directories a project owns. sidecars/ is the old layout's.
bool isProjectPath(const QString &rel)
{
    if (!rel.endsWith(QLatin1String(".json")))
        return false;
    for (const char *dir : {"assets/", "timeline/", "sequences/", "sidecars/", "transcripts/"}) {
        if (rel.startsWith(QLatin1String(dir)))
            return true;
    }
    return !kindForPath(rel).isEmpty() && rel != QLatin1String("template.json");
}

// A file of a newer Drift, or one that has nothing to do with Drift. Not ours to overwrite or delete.
bool isForeign(const QString &rel, const QByteArray &bytes)
{
    QJsonValue value;
    if (!parseJsonFile(rel, bytes, &value, nullptr) || !value.isObject())
        return kindForPath(rel).isEmpty();
    const parts::PartHeader::State state = parts::partHeader(parts::partTable(), rel, value.toObject()).state;
    return state == parts::PartHeader::State::Newer || state == parts::PartHeader::State::Unknown;
}

} // namespace

FileMap readProjectFolder(const QString &dir)
{
    FileMap files;
    if (!isProjectFolder(dir))
        return files;
    QDirIterator it(dir, {QStringLiteral("*.json")}, QDir::Files, QDirIterator::Subdirectories);
    const QDir base(dir);
    while (it.hasNext()) {
        const QString rel = base.relativeFilePath(it.next());
        if (!isProjectPath(rel))
            continue;
        QFile file(base.filePath(rel));
        if (file.open(QIODevice::ReadOnly))
            files.insert(rel, file.readAll());
    }
    return files;
}

bool isProjectFolder(const QString &dir)
{
    return QFileInfo(QDir(dir).filePath(QStringLiteral("project.json"))).isFile();
}

namespace {

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}

QByteArray readFile(const QString &path, bool *exists)
{
    QFile file(path);
    *exists = file.open(QIODevice::ReadOnly);
    return *exists ? file.readAll() : QByteArray();
}

} // namespace

WriteReport writeProjectFolder(const QString &dir, const FileMap &files, const FileMap *known,
                               const QString &conflictDir, const parts::PreservedParts &preserved)
{
    WriteReport report;
    const QDir base(dir);
    if (!base.mkpath(QStringLiteral("."))) {
        report.error = QStringLiteral("Couldn't create %1").arg(dir);
        return report;
    }
    const auto conflict = [&](const QString &rel, const QByteArray &ours) {
        report.conflicts.append(rel);
        if (!conflictDir.isEmpty() && !ours.isNull())
            writeFile(QDir(conflictDir).filePath(rel), ours);
    };
    // The part of a newer Drift a file holds goes on in this set, moved or without deleted clips.
    QSet<QString> carried;
    for (const parts::PreservedPart &part : preserved.parts)
        carried.insert(part.path);

    // project.json last: until it is replaced, a folder in the old layout is still read as one.
    QStringList order = files.keys();
    if (order.removeOne(kProjectFile))
        order.append(kProjectFile);
    for (const QString &rel : std::as_const(order)) {
        const QByteArray &bytes = *files.constFind(rel);
        const QString path = base.filePath(rel);
        bool exists = false;
        const QByteArray disk = readFile(path, &exists);
        if (exists && disk == bytes)
            continue;
        if (known) {
            const bool knew = known->contains(rel);
            const bool untouched = knew ? (exists && disk == known->value(rel)) : !exists;
            if (!untouched) {
                conflict(rel, bytes);
                continue;
            }
        }
        if (exists && rel.endsWith(QLatin1String(".json")) && !carried.contains(rel) && isForeign(rel, disk)
            && rel != kProjectFile) {
            conflict(rel, bytes);
            continue;
        }
        if (!writeFile(path, bytes)) {
            report.error = QStringLiteral("Couldn't write %1").arg(path);
            return report;
        }
        report.written.append(rel);
    }

    // Files that dropped out of the set: those of a deleted track or asset, a feature no clip uses any
    // more, and the files of the old layout when that is what `known` was. Any other file is left alone.
    const bool converted = known && isOldLayout(*known);
    const FileMap existing = readProjectFolder(dir);
    for (auto it = existing.constBegin(); it != existing.constEnd(); ++it) {
        if (files.contains(it.key()))
            continue;
        const bool old = isOldLayoutFile(it.key());
        if (old ? !converted : (!carried.contains(it.key()) && isForeign(it.key(), it.value())))
            continue;
        if (known && !known->contains(it.key()))
            continue;
        if (known && known->value(it.key()) != it.value()) {
            conflict(it.key(), QByteArray());
            continue;
        }
        if (QFile::remove(base.filePath(it.key()))) {
            report.deleted.append(it.key());
            QDir parent = QFileInfo(base.filePath(it.key())).dir();
            for (int i = 0; i < 3 && parent != base && QDir().rmdir(parent.path()); ++i)
                parent.cdUp();
        }
    }
    return report;
}

} // namespace drift::projdir
