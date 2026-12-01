import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 280

    readonly property var toolWindow: menu

    TimelineBookmarkContextMenu {
        id: menu
        bookmarkIndex: 0
        bookmarkLabel: "Intro"
        bookmarkSeconds: 4
        bookmarkColor: ""
        Component.onCompleted: menu.popup(16, 16)
    }
}
