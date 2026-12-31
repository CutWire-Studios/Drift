import QtQuick
import Drift

// Which listening mode the export bakes in, shown when a clip uses 3D sound. The mode is the
// project's, so changing it here changes it everywhere (and can be undone).
Row {
    id: row

    // False where the export has no sound (GIF).
    property bool available: true

    visible: available && EditorState.projectFile.spatialClipCount > 0
    width: parent ? parent.width : implicitWidth
    spacing: Theme.spacingMd

    ThemedLabel {
        id: caption
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("3D sound for")
        size: "sm"
    }

    ThemedComboBox {
        width: row.width - caption.width - row.spacing
        textRole: "text"
        valueRole: "value"
        tooltip: qsTr("Headphones mode is baked into the file and sounds right only on headphones")
        model: [
            { "value": "headphones", "text": qsTr("Headphones") },
            { "value": "speakers", "text": qsTr("Speakers") }
        ]
        currentIndex: indexOfValue(EditorState.projectFile.spatialOutput)
        onActivated: EditorState.projectFile.setSpatialOutput(currentValue)
    }
}
