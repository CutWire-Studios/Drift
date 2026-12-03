import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 200

    Column {
        anchors.fill: parent
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        TextStylePackPicker { width: parent.width - 2 * Theme.spacingMd }
        TextStylePackPicker { width: parent.width - 2 * Theme.spacingMd; packId: EditorState.textPresets()[0].id }
    }
}
