#pragma once

#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneGraphMapping.h"
#include "app/scenegraph/SceneViews.h"
#include "ui/nodes/NodeGraphController.h"

#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <optional>

class AppController;
class ProceduralEditorController;

namespace drift {
struct Clip;
}

namespace drift::scenegraph {
class SceneGraphService;
class SceneGraphSession;
struct EditOptions;
struct EditResult;
}

// The scene graph panels' side of SceneGraphService, reached from QML as SceneGraph. The document,
// its history and the way to the picture belong to the open session; this maps it to the node editor
// and turns gestures into ops.
class SceneGraphController : public NodeGraphController
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One instance, owned by main()")

    // "none" without an open scene, else "graph", "script", "changed", "unreadable" or "newer".
    Q_PROPERTY(QString sceneState READ sceneState NOTIFY sceneChanged FINAL)
    Q_PROPERTY(QString packageId READ packageId NOTIFY sceneChanged FINAL)
    Q_PROPERTY(QString sceneName READ sceneName NOTIFY sceneChanged FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY sceneChanged FINAL)
    Q_PROPERTY(bool editable READ editable NOTIFY sceneChanged FINAL)
    Q_PROPERTY(bool codeAllowed READ codeAllowed NOTIFY sceneChanged FINAL)
    // The package was copied from the library into the project by an edit.
    Q_PROPERTY(bool projectCopy READ projectCopy NOTIFY sceneChanged FINAL)
    Q_PROPERTY(int clipCount READ clipCount NOTIFY contentChanged FINAL)
    // The picture is an older version than the graph.
    Q_PROPERTY(bool behind READ behind NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString errorNode READ errorNode NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString lua READ lua NOTIFY luaChanged FINAL)
    // A question waiting for confirm() or cancelConfirm(); empty without one.
    Q_PROPERTY(QString confirmText READ confirmText NOTIFY confirmChanged FINAL)
    Q_PROPERTY(QString confirmAction READ confirmAction NOTIFY confirmChanged FINAL)
    // Counts everything that changes what nodeInfo() and exposedInputs() return.
    Q_PROPERTY(int revision READ revision NOTIFY contentChanged FINAL)

public:
    SceneGraphController(AppController *app, ProceduralEditorController *editor, QObject *parent = nullptr);

    QString sceneState() const;
    QString packageId() const;
    QString sceneName() const;
    QString problem() const;
    bool editable() const;
    bool codeAllowed() const;
    bool projectCopy() const { return m_projectCopy; }
    int clipCount() const;
    bool behind() const;
    QString errorText() const;
    QString errorNode() const;
    QString lua() const;
    QString confirmText() const { return m_confirm ? m_confirm->text : QString(); }
    QString confirmAction() const { return m_confirm ? m_confirm->action : QString(); }
    int revision() const { return m_revision; }

    // The scene of the selected 3D scene clip is opened while a panel watches.
    Q_INVOKABLE void watch(QObject *viewer);

    // NodeGraphController
    bool canUndo() const override;
    bool canRedo() const override;
    void undo() override;
    void redo() override;
    void moveNodes(const QStringList &ids, qreal dx, qreal dy) override;
    void endMove() override;
    void cancelMove() override;
    bool canConnect(const QString &fromNode, const QString &fromPort, const QString &toNode,
                    const QString &toPort) const override;
    bool connectPorts(const QString &fromNode, const QString &fromPort, const QString &toNode,
                      const QString &toPort) override;
    void disconnectInput(const QString &node, const QString &port) override;
    void deleteSelection() override;
    void duplicateSelection() override;
    void copySelection() override;
    void paste(const QPointF &at) override;
    QString addNode(const QString &type, const QPointF &at) override;
    QString addNodeConnected(const QString &type, const QPointF &at, const QString &fromNode, const QString &fromPort,
                             bool fromIsOutput) override;
    void setInputValue(const QString &node, const QString &input, const QVariant &value, bool coalesce) override;
    QList<NodeContextAction> nodeContextActions(const QString &id) const override;
    void triggerNodeAction(const QString &id, const QString &action) override;

    // --- inspector ---

    Q_INVOKABLE SceneNodeInfo nodeInfo(const QString &id) const;
    // One number of a vec3 input; `all` sets the three to it.
    Q_INVOKABLE void setComponent(const QString &node, const QString &input, int index, double value, bool all);
    Q_INVOKABLE void setTitle(const QString &node, const QString &title);
    Q_INVOKABLE void setOption(const QString &node, const QString &option, const QVariant &value);
    Q_INVOKABLE void importAsset(const QString &node, const QString &option, const QUrl &url);
    // `component` is "x", "y" or "z" for one number of a vec3, else empty.
    Q_INVOKABLE void exposeInput(const QString &node, const QString &input, const QString &component = {});
    Q_INVOKABLE void unexposeInput(const QString &node, const QString &input, const QString &component = {});
    // Exposes the input if needed and keys the clip's value at the playhead.
    Q_INVOKABLE void keyframeInput(const QString &node, const QString &input);

    Q_INVOKABLE QList<SceneExposedView> exposedInputs() const;
    Q_INVOKABLE void unexpose(const QString &key);
    Q_INVOKABLE void moveExposed(const QString &key, int offset);
    Q_INVOKABLE void setExposedLabel(const QString &key, const QString &label);
    Q_INVOKABLE void setExposedGroup(const QString &key, const QString &group);
    Q_INVOKABLE void setExposedRange(const QString &key, double min, double max);
    Q_INVOKABLE void setExposedDefault(const QString &key, const QVariant &value);

    Q_INVOKABLE void addScriptSocket(const QString &node, bool output);
    Q_INVOKABLE void removeScriptSocket(const QString &node, bool output, int index);
    Q_INVOKABLE void setScriptSocket(const QString &node, bool output, int index, const QString &id,
                                     const QString &type);
    Q_INVOKABLE void setCode(const QString &node, const QString &code);

    // --- the scene ---

    // Selects the clip and returns the panel that edits its scene, "sceneGraph" or "proceduralEditor";
    // empty when there is none.
    Q_INVOKABLE QString editScene(int track, int clip);
    // The panel that edits a package's scene.
    Q_INVOKABLE QString panelFor(const QString &packageId) const;
    // What a socket of a Script node can carry.
    Q_INVOKABLE QList<NodePortChoice> scriptSocketTypes() const;
    // A new package with a clip at the playhead.
    Q_INVOKABLE bool newScene();
    Q_INVOKABLE bool newScript();
    // Gives the selected clip its own copy of the package.
    Q_INVOKABLE bool makeCopy();
    Q_INVOKABLE void askConvert(const QString &packageId);
    Q_INVOKABLE void askRestore();
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void cancelConfirm();
    // The node whose Lua a console line names, or empty.
    Q_INVOKABLE QString nodeForErrorLine(const QString &text) const;

signals:
    void sceneChanged();
    void contentChanged();
    void statusChanged();
    void luaChanged();
    void confirmChanged();
    // Another scene was opened; the canvas frames it anew.
    void sceneOpened();

protected:
    QList<CatalogEntry> catalog() const override;
    bool socketsCompatible(const QString &outputType, const QString &inputType) const override;

private:
    struct Confirm
    {
        QString text;
        QString action;
        std::function<void()> run;
    };

    drift::scenegraph::SceneGraphSession *session() const;
    void attachSession();
    void follow();
    void scheduleRefresh();
    void rebuild();
    void bump();
    void pollLive();
    QList<drift::scenegraph::NodeError> shownErrors() const;

    bool apply(const QList<drift::scenegraph::SceneOp> &ops, const QString &text = {}, const QString &mergeKey = {},
               bool wholeDrag = false);
    // apply(), asking first when it takes away parameters that clips use.
    void applyAsking(QList<drift::scenegraph::SceneOp> ops, const QString &text, const QStringList &keys);
    void report(const drift::scenegraph::EditResult &result);
    void warn(const QString &message) const;
    void ask(const QString &text, const QString &action, std::function<void()> run);

    // The session's clip, when it shows the open package.
    const drift::Clip *clip(int *trackIndex = nullptr, int *clipIndex = nullptr) const;
    QVariant clipValue(const QString &key, const QVariant &fallback) const;
    bool writeClipValue(const QString &key, const QVariant &value);
    bool keyed(const QStringList &keys) const;
    QStringList keysOf(const QString &node) const;
    void setSocket(const QString &node, bool output, const std::function<void(QVariantList &)> &edit);
    QString uniqueSlug(const QString &base) const;
    bool addClip(const QString &packageId);

    AppController *m_app = nullptr;
    ProceduralEditorController *m_editor = nullptr;
    drift::scenegraph::SceneGraphService *m_service = nullptr;
    QPointer<drift::scenegraph::SceneGraphSession> m_session;
    QList<QPointer<QObject>> m_viewers;
    QTimer m_refresh;
    QTimer m_live;
    QList<drift::scenegraph::NodeError> m_liveErrors;
    bool m_rebuild = false;
    int m_revision = 0;
    bool m_projectCopy = false;
    std::optional<Confirm> m_confirm;

    // A drag of nodes: one undo step, and the positions Esc goes back to.
    int m_move = 0;
    QHash<QString, QPointF> m_moveStart;

    drift::scenegraph::Copied m_clipboard;
    mutable std::optional<drift::scenegraph::CompileResult> m_lines;
};
