import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    readonly property var toolWindow: menu

    PreviewOptionsMenu {
        id: menu
        x: 40
        y: 20
    }

    // Blur is the tallest background mode, so the fixture starts there and the two blur rows
    // are instantiated during the preview and smoke load.
    Component.onCompleted: {
        EditorState.projectFile.setBackground(Object.assign({}, EditorState.projectFile.background,
                                                           { kind: "blur", blurScalePercent: 175 }))
        menu.open()
    }
}
