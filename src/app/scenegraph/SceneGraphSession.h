#pragma once

#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneOps.h"
#include "core/base/Expected.h"
#include "engine/packages/procedurals/ProceduralPackageLoader.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUndoStack>

#include <array>
#include <memory>
#include <optional>

class AppController;

namespace drift {
struct ProceduralScene;
}

namespace drift::scenegraph {

class SceneGraphService;
struct EvaluationJob;
struct EvaluationOutcome;

struct EditOptions
{
    QString text; // what undo calls the step; a general name when empty
    // Edits with the same key become one step when each follows the last within 400 ms: a slider, the
    // arrow keys. Name the input ("ball.radius").
    QString mergeKey;
    // With a key that belongs to one mouse drag: one step however long the pointer rests.
    bool wholeDrag = false;
};

// How the clips of the open project use a parameter of the scene.
struct ParameterUse
{
    // Have keyframes or a value of their own for it. A new clip is given every default, so a value that
    // equals the default does not count.
    int clips = 0;
    int animated = 0; // have keyframes
};

struct TransformEdit
{
    using Vec3 = std::array<double, 3>;
    std::optional<Vec3> translate; // as the Transform node's inputs: px, degrees, factors
    std::optional<Vec3> rotate;
    std::optional<Vec3> scale;
};

// What a batch would do, tried on a copy.
struct TryResult
{
    EditResult edit;
    QList<NodeError> errors; // of compiling and of running it
    QList<NodeError> warnings;
    std::shared_ptr<const ProceduralScene> scene; // null when it was not run
    bool runs = false;                            // the edit would be shown
};

// One open 3D scene package: its graph, undo history, and the way of an edit to the picture and to
// disk. Made by SceneGraphService; GUI thread only.
//
//   apply() -> new document, undo step -> compile, once per event loop turn and at most every 33 ms
//     -> evaluate on a worker -> shown in the preview -> after 700 ms without edits, written to disk
//
// Every call returns at once except flush(), settle(), tryOut(), and the first edit of a library
// package, which copies its files into the project. An edit that does not run is kept in the document,
// with its error in errors(); the preview then goes on showing the last version that ran (behind()).
class SceneGraphSession : public QObject
{
    Q_OBJECT

public:
    enum class State {
        Graph,          // the graph is what makes main.lua
        Script,         // no graph: written by hand, or converted
        ChangedOutside, // the files are not what the graph wrote last; document() is the graph as it was
        Unreadable,     // scene.json is damaged or over a limit; document() is empty
        NewerFormat,    // scene.json is from a newer Drift; document() is empty
    };
    Q_ENUM(State)

    enum class Scope { Project, Library, Addon };
    Q_ENUM(Scope)

    ~SceneGraphSession() override;

    // --- what is open ---

    QString packageId() const { return m_id; }
    QString packageName() const;
    // Library and Addon: the first edit copies the package into the project under the same id, and
    // copiedToProject() is emitted.
    Scope scope() const { return m_scope; }
    State state() const { return m_state; }
    // Why the state is not Graph, for the user. Empty for Graph and Script.
    QString problem() const { return m_problem; }

    // False for a project's package whose files the user has not allowed to run on this device: it came
    // with the project, or its files were changed outside Drift, which is noticed at the next run or
    // write. Its graph can be looked at, but nothing here runs, shows or writes it and no edit is taken,
    // since an edit would make it the user's own. Edits from before stay in document() and go on once it
    // is allowed. ProjectFileController::showSceneCodeNotice() asks; stateChanged() follows the answer.
    bool codeAllowed() const;
    // Whether apply() takes edits: Graph, and allowed to run.
    bool editable() const { return m_state == State::Graph && codeAllowed(); }

    // The clip an edit is evaluated for: its values, its time at the playhead, the camera there. Empty
    // or a clip of another package: the default values at time 0. Changing it keeps the history.
    QString clipId() const { return m_clipId; }
    void setClip(const QString &clipId);

    // --- the document ---

    const SceneDoc &document() const { return m_doc; }
    // Counts the edits of this package, undo and redo included, in this run of Drift, by whoever made
    // them and in whatever session. Also rises when the files were found changed.
    int revision() const;
    // Package files the glTF model node and texture options can name.
    AssetNames assets() const { return m_assets; }

    // All of the ops or none. On success the document, revision and history have already changed; an
    // edit that changes nothing makes no step. Beside applyOps()'s, the codes are "script_scene",
    // "changed_outside" and "untrusted_scene_code" when editable() is false, and "io_error" when a
    // library package could not be copied into the project.
    //
    // Clips' values of a parameter are safe: taking one away that clips use is "in_use" until an op says
    // force. Ask the user with parameterUses().
    EditResult apply(const QList<SceneOp> &ops, const EditOptions &options = {});
    // The same without changing anything. Runs the scene on this thread, up to the preview time limit.
    TryResult tryOut(const QList<SceneOp> &ops) const;

    // For the viewport gizmo: moves the Transform node `node`. An exposed number goes to the clip
    // (setClip) as its own value, on the project's undo history; the rest is one apply(). Refused as
    // "type_mismatch" when a wire drives one of the inputs given.
    EditResult setTransform(const QString &node, const TransformEdit &transform, const EditOptions &options = {});

    // The graph's own history, apart from the project's. It ends with the session, with
    // convertToScript() and with reload().
    bool canUndo() const { return editable() && m_history.canUndo(); }
    bool canRedo() const { return editable() && m_history.canRedo(); }
    QString undoText() const { return m_history.undoText(); }
    QString redoText() const { return m_history.redoText(); }
    void undo();
    void redo();

    // Not part of the file and no edit. Nodes that go away leave it.
    QStringList selection() const { return m_selection; }
    void setSelection(const QStringList &nodes);

    // By manifest parameter; a whole vec3 has three (parameterKeys() in SceneDoc.h).
    QHash<QString, ParameterUse> parameterUses() const;
    // Clips of the open project that show this package: an edit changes them all.
    int clipCount() const;

    // --- how it runs ---

    // Of the document as it is now, from compiling it and from the last run at the playhead. An entry
    // without a node is about the graph as a whole. They stay until the next result, so check busy().
    QList<NodeError> errors() const;
    QList<NodeError> warnings() const;
    // Errors of the clip's last frame, at whatever time that was: a scene can fail at one time only. Not
    // signalled; poll it as ProceduralEditorController::live is.
    QList<NodeError> liveErrors() const;
    // The picture shows an older version than the document: a bar says "Showing the last working version".
    // Also true for the moment between an edit and its result; combine it with !busy().
    bool behind() const;
    // Compiling or evaluating the newest edit.
    bool busy() const;
    // The last scene that was shown, with stats and traces. Null before the first edit. It is of the
    // moment it was evaluated for; what a clip shows now is in ProceduralDiagnostics.
    std::shared_ptr<const ProceduralScene> scene() const { return m_scene; }
    // main.lua as it is shown now.
    QByteArray lua() const { return m_shown.lua; }

    // --- files ---

    // Brings picture and files up to date with the document, waiting for the evaluation. False when the
    // files could not be written; the user has been told then.
    bool flush();
    // The first half: waits until the newest edit is shown or has failed. Writes nothing.
    void settle();

    // ChangedOutside: makes main.lua from the graph again, which loses the script changes; ask first.
    // Returns why it cannot start. Otherwise it goes on in the background: the state becomes Graph, or
    // stays with the reasons in errors(), and restoreFinished() is emitted.
    [[nodiscard]] Expected<> restoreFromGraph();
    // Any state but Script: main.lua stays as it is shown, and the graph is deleted for good; ask first.
    [[nodiscard]] Expected<> convertToScript();
    // Opens the files again as they are on disk. Drops the history and edits that are not written.
    void reload();

signals:
    // state(), scope(), problem(), codeAllowed(), editable() or packageName() changed.
    void stateChanged();
    // document() and revision(), after any edit, undo, redo or reload.
    void documentChanged();
    void historyChanged();
    void selectionChanged();
    // errors(), warnings(), behind(), busy() or scene().
    void statusChanged();
    // A new version is shown in the preview. `parameters`: the list of parameters is another one.
    void shown(bool parameters);
    void clipChanged();
    // clipCount() or parameterUses() may have changed.
    void usesChanged();
    void copiedToProject();
    void restoreFinished(bool ok);

private:
    friend class SceneGraphService;

    // A version of the generated files.
    struct Content
    {
        QByteArray lua;
        QByteArray manifest;
        bool operator==(const Content &) const = default;
    };
    struct Files
    {
        QByteArray scene; // null without the file
        QByteArray manifest;
        QByteArray lua;
        bool sceneTooLarge = false;
        bool operator==(const Files &) const = default;
    };

    SceneGraphSession(SceneGraphService *service, AppController *app, const QString &id);

    // False when the package is gone.
    bool load();
    // The package's folder or files may have changed under the session: another tool wrote it, the project
    // moved. Keeps the history when the graph is still the same. False when the package is gone.
    bool sync();
    static Files readFiles(const QString &dir);
    bool resolvePackage();
    void setState(State state, const QString &problem = {});
    void openDocument();

    EditContext editContext() const;
    EditResult refuseEdit() const;
    Expected<> ensureInProject();
    void setDocument(const SceneDoc &doc);
    void documentEdited();
    int burstId(const EditOptions &options);

    void scheduleCompile();
    void compileNow();
    QByteArray manifestFor(const CompileResult &compiled) const;
    EvaluationJob makeJob(const Content &content) const;
    void startEvaluation();
    void finishEvaluation();
    bool show(const Content &content, const CompileResult &compiled, const EvaluationOutcome &outcome);
    void showFiles();
    void withhold();
    // Without waiting for anything: the document as it is, with the last version that ran.
    bool write(bool restore = false);

    SceneGraphService *m_service = nullptr;
    AppController *m_app = nullptr;
    QString m_id;
    QString m_dir;
    QString m_clipId;
    Scope m_scope = Scope::Project;
    State m_state = State::Script;
    QString m_problem;
    AssetNames m_assets;

    SceneDoc m_doc;
    QUndoStack m_history;
    QElapsedTimer m_burstClock;
    QString m_burstKey;
    int m_burst = 0;
    QStringList m_selection;

    Files m_disk; // as last read or written: anything else there is someone's edit

    // The newest version, once compiled. `m_compiled` belongs to the document, whether it is valid or not.
    CompileResult m_compiled;
    std::optional<Content> m_wanted;
    bool m_wantsEvaluation = false;
    // The version in the preview, and the one an evaluation is running for.
    Content m_shown;
    CompileResult m_shownCompiled;
    int m_shownGenerator = kSceneGenerator;
    Content m_running;
    CompileResult m_runningCompiled;
    bool m_evaluating = false;
    bool m_checking = false; // opening a graph that is ahead of its script: only its errors are wanted
    QFutureWatcher<std::shared_ptr<EvaluationOutcome>> m_evaluation;

    QList<NodeError> m_runErrors;
    QList<NodeError> m_runWarnings;
    std::shared_ptr<const ProceduralScene> m_scene;

    QTimer m_compileTimer;
    QElapsedTimer m_compileClock;
    QTimer m_writeTimer;
    bool m_unwritten = false;
    bool m_restoring = false;
};

} // namespace drift::scenegraph
