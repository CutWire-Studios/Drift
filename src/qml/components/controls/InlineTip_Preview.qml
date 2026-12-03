import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        InlineTip {
            width: parent.width - 2 * Theme.spacingMd
            tipId: "preview-tip-a"
            dismissed: false
            text: "Hold Shift while dragging to constrain the movement."
        }
        InlineTip {
            width: parent.width - 2 * Theme.spacingMd
            tipId: "preview-tip-b"
            dismissed: false
            text: "Effects can be keyframed from the Keyframes panel."
            actionText: "Open panel"
        }
    }
}
