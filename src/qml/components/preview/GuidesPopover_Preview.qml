import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 720

    readonly property var toolWindow: popover

    GuidesPopover {
        id: popover
        x: 20
        y: 20
    }

    Component.onCompleted: {
        const id = EditorState.createGuideSet("Preview set")
        EditorState.addGuideItem(id, "v")
        EditorState.addGuideItem(id, "rect")
        popover.selectedId = id
        popover.open()
    }
}
