import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 80

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        ShortcutCaptureField {
            actionId: "preview"
            actionLabel: "Preview action"
        }

        ShortcutCaptureField {
            actionId: "preview"
            actionLabel: "Preview action"
            capturing: true
        }
    }
}
