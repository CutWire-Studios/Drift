import QtQuick
import Drift

Item {
    implicitWidth: 420

    Column {
        anchors.fill: parent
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
