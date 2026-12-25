pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// Shown while an autosave snapshot from an earlier session exists (typically a
// crash — a confirmed close clears the snapshot). Restore reloads it; New session
// throws it away, and starts a fresh project only when none is open. With several
// sessions the list picks which one both buttons act on.
ThemedDialog {
    id: root

    title: qsTr("Unsaved work from last session")
    acceptText: qsTr("Restore")
    rejectText: root.sessions.length > 1 ? qsTr("Discard") : qsTr("New session")
    rejectVariant: "secondary"
    preferredWidth: 440
    // Deliberately not dismissable by clicking away — the choice matters — but
    // Enter now commits Restore (see ThemedDialog), so there is a keyboard path
    // to at least one option. Previously both Enter and Escape were inert,
    // leaving this startup-blocking modal mouse-only.
    closePolicy: Popup.NoAutoClose

    // recoveryInfo values; a preview fixture sets plain objects with the same fields.
    property var sessions: EditorState.projectFile.recoverySessions
    // Restoring replaces the open project, so the window confirms unsaved work first. A signal
    // rather than a call: the dialog may be unloaded before the confirmation is answered.
    signal restoreRequested(string sessionId)
    property string selectedId: ""
    readonly property var chosen: {
        for (let i = 0; i < sessions.length; ++i) {
            if (sessions[i].sessionId === selectedId)
                return sessions[i]
        }
        return sessions.length > 0 ? sessions[0] : EditorState.projectFile.recoveryInfo
    }
    readonly property var info: chosen

    onSessionsChanged: selectedId = ""
    onAccepted: root.restoreRequested(chosen.sessionId)
    onRejected: EditorState.projectFile.discardAutosave(chosen.sessionId)

    contentItem: Column {
        spacing: Theme.spacingXl
        width: parent ? parent.width : 400

        ThemedLabel {
            width: parent.width
            size: "sm"
            wrapMode: Text.WordWrap
            text: root.sessions.length > 1
                ? qsTr("Earlier sessions had unsaved changes. Choose one to restore or discard.")
                : qsTr("Your last session had unsaved changes. You can restore them or start a new empty session.")
        }

        Column {
            width: parent.width
            spacing: Theme.spacingMd
            visible: root.sessions.length > 1

            Repeater {
                model: root.sessions

                ThemedCheckBox {
                    required property var modelData
                    width: parent.width
                    checked: modelData.sessionId === root.chosen.sessionId
                    text: (modelData.projectName !== "" ? modelData.projectName : qsTr("Untitled project"))
                          + (modelData.savedAt !== "" ? " — " + modelData.savedAt : "")
                    onClicked: root.selectedId = modelData.sessionId
                }
            }
        }

        Rectangle {
            width: parent.width
            radius: Theme.c.recoveryDialog.radius
            color: Theme.c.recoveryDialog.background
            border.width: Theme.c.recoveryDialog.borderWidth
            border.color: Theme.c.recoveryDialog.border
            height: infoColumn.implicitHeight + 20

            Column {
                id: infoColumn
                x: 12
                y: 10
                width: parent.width - 24
                spacing: 4

                ThemedLabel {
                    width: parent.width
                    tone: "default"
                    size: "base"
                    text: root.info.projectName !== "" ? root.info.projectName : qsTr("Untitled project")
                }

                ThemedLabel {
                    width: parent.width
                    size: "sm"
                    tone: "muted"
                    visible: root.info.savedAt.length > 0
                    text: qsTr("Auto-saved: %1").arg(root.info.savedAt)
                }

                ThemedLabel {
                    id: originalPathLabel
                    width: parent.width
                    size: "sm"
                    tone: "muted"
                    wrapMode: Text.WordWrap
                    // Capped so a deep path cannot grow the dialog off-screen.
                    maximumLineCount: 2
                    elide: Text.ElideMiddle
                    visible: root.info.originalPath.length > 0
                    text: root.info.originalPath

                    HoverHandler { id: pathHover }

                    ThemedToolTip {
                        text: originalPathLabel.text
                        visible: pathHover.hovered && originalPathLabel.truncated
                    }
                }
            }
        }
    }
}
