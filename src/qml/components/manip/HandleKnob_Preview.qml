import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 220

    Rectangle {
        anchors.fill: parent
        color: Theme.c.previewViewport.background
    }

    Row {
        x: Theme.spacingLg
        y: Theme.spacingLg
        spacing: Theme.spacingLg

        Repeater {
            model: ["dot", "square", "diamond", "bracket", "bar"]

            Column {
                required property string modelData
                spacing: Theme.spacingMd

                HandleKnob {
                    shape: parent.modelData
                    mouseHitSize: 24
                    touchHitSize: 24
                }
                HandleKnob {
                    shape: parent.modelData
                    selected: true
                    mouseHitSize: 24
                    touchHitSize: 24
                }
                HandleKnob {
                    shape: parent.modelData
                    highlighted: true
                    mouseHitSize: 24
                    touchHitSize: 24
                }
                Text {
                    text: parent.modelData
                    color: Theme.c.previewViewport.border
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                }
            }
        }
    }
}
