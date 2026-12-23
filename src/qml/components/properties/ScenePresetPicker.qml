pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// The material presets as swatches.
Flow {
    id: root

    property list<scenePresetView> presets
    property string current: ""
    signal picked(string value)

    spacing: Theme.spacingXs

    Repeater {
        model: root.presets

        AbstractButton {
            id: swatch
            required property scenePresetView modelData
            readonly property bool selected: root.current === modelData.value

            width: 68
            height: 96
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.label
            Accessible.checked: selected
            onClicked: root.picked(modelData.value)

            background: Rectangle {
                radius: Theme.c.sceneGraphPanel.radius
                color: swatch.selected || swatch.hovered ? Theme.c.sceneGraphPanel.rowBackground : "transparent"
                border.color: swatch.selected || swatch.visualFocus ? Theme.c.sceneGraphPanel.selection : "transparent"
                border.width: 2
            }

            contentItem: Item {
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: Theme.spacingXs
                    width: 56
                    height: 56
                    radius: width / 2
                    visible: swatch.modelData.picture.toString().length === 0
                    color: swatch.modelData.color
                    border.color: Theme.c.sceneGraphPanel.border
                    border.width: Theme.c.sceneGraphPanel.borderWidth
                }
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: Theme.spacingXs
                    width: 56
                    height: 56
                    source: swatch.modelData.picture
                    sourceSize: Qt.size(112, 112)
                    fillMode: Image.PreserveAspectFit
                }
                Text {
                    y: 56 + Theme.spacingSm
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: swatch.modelData.label
                    color: Theme.c.sceneGraphPanel.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                }
            }

            ThemedToolTip {
                text: swatch.modelData.label
                visible: swatch.hovered
            }
        }
    }
}
