import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 220

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        PanelFrame {
            width: 240
            height: parent.height

            ThemedLabel {
                anchors.centerIn: parent
                text: qsTr("Panel content")
            }
        }

        PanelFrame {
            width: 240
            height: parent.height
            border.width: 0

            EmptyState {
                anchors.centerIn: parent
                glyph: Theme.icons.layers
                title: "Empty panel"
                hint: "Without a border"
            }
        }
    }
}
