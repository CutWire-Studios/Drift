import QtQuick
import Drift

Item {
    implicitWidth: 820
    implicitHeight: 320

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        Rectangle {
            width: 380
            height: 290
            color: Theme.c.previewViewport.background

            ManipOverlay {
                anchors.fill: parent
                hint: "Drag to move. Shift constrains, Alt works from the centre."
                snapLinesX: [190]
                snapLinesY: [145]
            }
        }

        Rectangle {
            width: 380
            height: 290
            color: Theme.c.previewViewport.background

            ManipOverlay {
                anchors.fill: parent
                hint: "Tap a handle to start."
                touchBar: Component {
                    TouchContextBar {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                }
            }
        }
    }
}
