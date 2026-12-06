import QtQuick
import Drift

ThemedContextMenu {
    ThemedMenuItem {
        text: qsTr("Loop playback in region")
        checkable: true
        checked: EditorState.loopWorkAreaEnabled
        enabled: EditorState.workAreaActive
        onTriggered: EditorState.loopWorkAreaEnabled = checked
    }
    ThemedMenuItem {
        text: qsTr("Clear region")
        enabled: EditorState.workAreaActive
        onTriggered: EditorState.clearWorkArea()
    }
}
