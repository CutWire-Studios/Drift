import QtQuick
import Drift

Item {
    implicitWidth: 240
    implicitHeight: 120

    ThemeSlot {
        anchors.centerIn: parent
        width: 160
        height: 60
        slot: "PreviewSlot"
        fallback: Component {
            Rectangle {
                radius: Theme.radiusSm
                color: Theme.c.themedTextField.background
                border.color: Theme.c.themedTextField.border
            }
        }
    }
}
