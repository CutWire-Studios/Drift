import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 320
    implicitHeight: 160
    property string selectedId: "b"

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXs
        padding: Theme.spacingMd

        Repeater {
            model: [
                { id: "a", name: "Rule of thirds", builtIn: true, inLibrary: false, active: true },
                { id: "b", name: "My safe area", builtIn: false, inLibrary: true, active: true },
                { id: "c", name: "Imported set", builtIn: false, inLibrary: false, active: false }
            ]

            GuidesPopoverSetRow {
                selectedId: root.selectedId
                rowWidth: 288
                onPicked: id => root.selectedId = id
            }
        }
    }
}
