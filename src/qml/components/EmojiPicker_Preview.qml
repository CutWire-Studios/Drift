import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 460

    readonly property var toolWindow: picker

    EmojiPicker {
        id: picker
        parent: Overlay.overlay
        x: 20
        y: 20
    }

    Component.onCompleted: picker.open()
}
