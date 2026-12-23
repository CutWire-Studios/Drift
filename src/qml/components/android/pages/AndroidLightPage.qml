import QtQuick
import QtQuick.Controls.Basic
import Drift

// Light tab of the properties sheet: where the light comes from in one tap, then the inspector.
Item {
    id: root

    property var scaffold: null
    property int trackIndex: -1
    property int clipIndex: -1

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.height + Theme.pagePadding * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: column
            x: Theme.pagePadding
            y: Theme.pagePadding
            width: scroll.width - Theme.pagePadding * 2
            spacing: Theme.spacingMd

            ThemedLabel { text: qsTr("Light from") }

            Grid {
                id: directions
                width: parent.width
                columns: 3
                spacing: Theme.spacingSm

                Repeater {
                    model: [
                        { id: "front", label: qsTr("Front") },
                        { id: "left", label: qsTr("Left") },
                        { id: "right", label: qsTr("Right") },
                        { id: "top", label: qsTr("Top") },
                        { id: "back", label: qsTr("Back") },
                        { id: "camera", label: qsTr("Camera") }
                    ]
                    delegate: ThemedButton {
                        required property var modelData
                        width: (directions.width - directions.spacing * 2) / 3
                        text: modelData.label
                        onClicked: EditorState.placeLight(EditorState.selectedTrack, EditorState.selectedClip, modelData.id)
                    }
                }
            }

            LightInspector { width: parent.width }
        }
    }
}
