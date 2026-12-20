import QtQuick
import Drift

Column {
    id: root
    property var inspector
    readonly property bool phone: Theme.touchInput && Theme.compact
    width: parent.width
    spacing: 10
    visible: inspector.selectedEffects.length > 0

    Text {
        visible: !root.phone
        width: parent.width
        wrapMode: Text.WordWrap
        text: Theme.touchInput ? qsTr("Move to a time, set a value, then tap the diamond to add a keyframe. Once a property has keyframes, changing it keys the playhead. With Record keyframes on, editing a property without keyframes adds its first one.")
                                   : qsTr("Move to a time, set a value, then click the diamond to add a keyframe. Once a property has keyframes, changing it keys the playhead. With Record keyframes on, editing a property without keyframes adds its first one.")
        color: Theme.c.effectsAutoKeyHint.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    Row {
        width: parent.width
        spacing: Theme.spacingMd

        ThemedChip {
            id: autoKeyChip
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Record keyframes")
            selected: EditorState.recordKeyframes
            onClicked: EditorState.recordKeyframes = !EditorState.recordKeyframes
        }

        Text {
            visible: root.phone
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - autoKeyChip.width - parent.spacing
            wrapMode: Text.WordWrap
            text: qsTr("Tap a diamond to keyframe a value. With Record keyframes on, editing adds the first one.")
            color: Theme.c.effectsAutoKeyHint.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }
    }
}
