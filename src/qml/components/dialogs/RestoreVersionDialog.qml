pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// File > Restore previous version: the earlier saves of the open project. The window restores the
// chosen one, after its unsaved-changes confirmation.
ThemedDialog {
    id: root

    title: qsTr("Restore previous version")
    acceptText: qsTr("Restore")
    showAccept: root.backups.length > 0
    rejectText: root.backups.length > 0 ? qsTr("Cancel") : qsTr("Close")
    preferredWidth: 440

    // backupInfo values, newest first; a preview fixture sets plain objects with the same fields.
    property var backups: []
    property string selectedId: ""
    readonly property string chosenId: selectedId !== "" ? selectedId
                                       : backups.length > 0 ? backups[0].id : ""

    // A signal rather than a call: the dialog may be unloaded before the confirmation is answered.
    signal restoreRequested(string id)

    function openDialog() {
        backups = EditorState.projectFile.projectBackups()
        selectedId = ""
        open()
    }

    onAccepted: root.restoreRequested(root.chosenId)

    contentItem: Column {
        spacing: Theme.spacingXl
        width: parent ? parent.width : 400

        ThemedLabel {
            id: hint
            width: parent.width
            size: "sm"
            wrapMode: Text.WordWrap
            text: root.backups.length > 0
                ? qsTr("The chosen version opens as unsaved work. The project file is not changed.")
                : qsTr("There are no earlier versions of this project yet. One is kept each time you save over it.")
        }

        ListView {
            width: parent.width
            height: Math.min(contentHeight, root.availableContentHeight - hint.height - Theme.spacingXl)
            visible: root.backups.length > 0
            clip: true
            spacing: Theme.spacingMd
            boundsBehavior: Flickable.StopAtBounds
            model: root.backups

            ScrollBar.vertical: AppScrollBar { }

            delegate: ThemedCheckBox {
                required property var modelData
                width: ListView.view.width
                checked: modelData.id === root.chosenId
                text: qsTr("%1 — %2").arg(Qt.formatDateTime(modelData.savedAt, Locale.ShortFormat))
                                     .arg(Qt.locale().formattedDataSize(modelData.size))
                onClicked: root.selectedId = modelData.id
            }
        }
    }
}
