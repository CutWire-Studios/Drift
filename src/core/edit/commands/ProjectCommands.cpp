#include "core/edit/commands/ProjectCommands.h"

#include "core/project/SaveFileJson.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace drift {

QString HistoryState::hash() const
{
    const QMutexLocker lock(&m_mutex);
    if (m_hash.isEmpty())
        m_hash = m_project.contentHash();
    return m_hash;
}

QStringList HistoryState::mediaPaths(const std::function<QStringList(const Project &)> &compute) const
{
    const QMutexLocker lock(&m_mutex);
    if (!m_media)
        m_media = compute(m_project);
    return *m_media;
}

qint64 HistoryState::bytes() const
{
    const QMutexLocker lock(&m_mutex);
    if (!m_bytes)
        m_bytes = m_project.estimatedBytes();
    return *m_bytes;
}

ProjectSnapshotCommand::ProjectSnapshotCommand(Project *project, Project before, Project after,
                                               const QString &text)
    : ProjectSnapshotCommand(project, std::make_shared<const HistoryState>(std::move(before)),
                             std::make_shared<const HistoryState>(std::move(after)), text)
{
}

ProjectSnapshotCommand::ProjectSnapshotCommand(Project *project, HistoryStatePtr before,
                                               HistoryStatePtr after, const QString &text)
    : QUndoCommand(text)
    , m_project(project)
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void ProjectSnapshotCommand::undo()
{
    restore(m_before->project());
}

void ProjectSnapshotCommand::redo()
{
    if (m_skipRedo) {
        m_skipRedo = false;
        return;
    }
    restore(m_after->project());
}

void ProjectSnapshotCommand::restore(const Project &snapshot)
{
    if (!m_project)
        return;
    // Which project this is does not change with an edit: after a Save As, undoing to a state from
    // before it must not turn the copy back into the original.
    const QString id = m_project->id();
    // Transcripts and the teleprompter script are not part of the undoable state (see Project::transcript).
    const QHash<QString, TranscriptPtr> transcripts = m_project->transcripts();
    const QString teleprompterScript = m_project->teleprompterScript();
    *m_project = snapshot;
    m_project->setId(id);
    m_project->setTranscripts(transcripts);
    m_project->setTeleprompterScript(teleprompterScript);
}

namespace {

const ProjectSnapshotCommand *snapshotAt(const QUndoCommand *command, bool first)
{
    while (command) {
        if (const auto *snapshot = dynamic_cast<const ProjectSnapshotCommand *>(command))
            return snapshot;
        const int children = command->childCount();
        if (children == 0)
            return nullptr;
        command = command->child(first ? 0 : children - 1);
    }
    return nullptr;
}

} // namespace

HistoryCapture captureHistory(const QUndoStack &stack)
{
    HistoryCapture capture;
    for (int i = 0; i < stack.count(); ++i) {
        const auto *first = snapshotAt(stack.command(i), true);
        const auto *last = snapshotAt(stack.command(i), false);
        if (!first || !last)
            continue;
        capture.steps.append({first->beforeState(), last->afterState(), stack.text(i)});
    }
    capture.index = qMin(stack.index(), static_cast<int>(capture.steps.size()));
    return capture;
}

HistoryDocument historyToJson(const HistoryCapture &capture)
{
    HistoryDocument document;
    if (capture.steps.isEmpty())
        return document;

    QJsonArray states;
    QHash<QString, int> stateIndex;
    const auto stateFor = [&](const HistoryStatePtr &state) {
        const QString hash = state->hash();
        const auto it = stateIndex.constFind(hash);
        if (it != stateIndex.constEnd())
            return it.value();
        const int index = static_cast<int>(states.size());
        states.append(state->project().toJson(false));
        stateIndex.insert(hash, index);
        document.states.append(state);
        return index;
    };

    QJsonArray steps;
    for (const HistoryCapture::Step &step : capture.steps) {
        steps.append(QJsonObject{
            {QStringLiteral("before"), stateFor(step.before)},
            {QStringLiteral("after"), stateFor(step.after)},
            {QStringLiteral("text"), step.text},
        });
    }
    document.json = QJsonObject{
        {QStringLiteral("index"), capture.index},
        {QStringLiteral("states"), states},
        {QStringLiteral("steps"), steps},
    };
    return document;
}

std::optional<json::wire::HistoryDoc> historyDocForSave(const HistoryCapture &capture)
{
    const HistoryDocument document = historyToJson(capture);
    if (document.json.isEmpty())
        return std::nullopt;
    json::wire::HistoryDoc history;
    history.index = document.json.value(QStringLiteral("index")).toInt();
    history.states.reserve(size_t(document.states.size()));
    for (const HistoryStatePtr &state : document.states)
        history.states.push_back(state->project().toDoc(false));
    const QJsonArray steps = document.json.value(QStringLiteral("steps")).toArray();
    history.steps.reserve(size_t(steps.size()));
    for (const QJsonValue &value : steps) {
        const QJsonObject step = value.toObject();
        json::wire::HistoryStep item;
        item.before = step.value(QStringLiteral("before")).toInt();
        item.after = step.value(QStringLiteral("after")).toInt();
        item.text = step.value(QStringLiteral("text")).toString();
        history.steps.push_back(std::move(item));
    }
    if (history.steps.empty())
        return std::nullopt;
    return history;
}

std::optional<StoredHistory> historyFromJson(const QJsonObject &object)
{
    const QJsonArray stored = object.value(QStringLiteral("states")).toArray();
    const QJsonArray steps = object.value(QStringLiteral("steps")).toArray();
    if (steps.isEmpty())
        return std::nullopt;

    StoredHistory history;
    history.states.reserve(stored.size());
    for (const QJsonValue &value : stored) {
        if (!value.isObject())
            return std::nullopt;
        const QByteArray bytes = QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
        const auto loaded = readProjectFile(bytes);
        if (!loaded)
            return std::nullopt;
        history.states.append(std::move(loaded->project));
    }

    for (const QJsonValue &value : steps) {
        const QJsonObject step = value.toObject();
        const int before = step.value(QStringLiteral("before")).toInt(-1);
        const int after = step.value(QStringLiteral("after")).toInt(-1);
        if (before < 0 || before >= history.states.size() || after < 0
            || after >= history.states.size())
            return std::nullopt;
        history.steps.append({before, after, step.value(QStringLiteral("text")).toString()});
    }
    history.index = qBound(0, object.value(QStringLiteral("index")).toInt(static_cast<int>(history.steps.size())),
                           static_cast<int>(history.steps.size()));
    return history;
}

} // namespace drift
