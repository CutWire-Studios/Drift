import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 160

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        Rectangle {
            width: 130
            height: 90
            radius: Theme.radiusMd
            color: Theme.c.panelFrame.background

            AssetDragSource {
                id: drag
                anchors.fill: parent
                kind: "effect"
                payload: "blur"
                label: "Blur"
                glyph: Theme.icons.sparkles
            }
        }
        Rectangle {
            width: 130
            height: 90
            radius: Theme.radiusMd
            color: Theme.c.panelFrame.background

            AssetDragSource {
                anchors.fill: parent
                kind: "effect"
                payload: "glow"
                label: "Glow"
                glyph: Theme.icons.sparkles
                hasContextMenu: true
                pickerMode: true
            }
        }
    }
}
