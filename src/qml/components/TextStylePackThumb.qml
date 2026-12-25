import QtQuick
import Drift

// Shared style-pack thumbnail: dark canvas so light glyphs stay legible in both themes.
Item {
    id: root

    property string presetId: ""
    // "?t=<ms>&word=<n>" asks for a frame of the pack's animation.
    property string query: ""
    property string emptyLabel: qsTr("Custom")
    property bool selected: false
    property bool hovered: false

    readonly property bool userPreset: presetId.startsWith("user:")
    property int userPresetRevision: 0

    Connections {
        target: EditorState
        enabled: root.userPreset
        function onUserTextPresetsChanged() { root.userPresetRevision++ }
    }

    // Landscape cards match the properties picker; assets can size freely.
    implicitWidth: 120
    implicitHeight: Math.round(implicitWidth * 0.5)

    Rectangle {
        anchors.fill: parent
        radius: Theme.c.textStylePackThumb.radius
        color: Theme.c.textStylePackThumb.background
        border.width: root.selected ? Theme.c.textStylePackThumb.borderWidthFocus : Theme.c.textStylePackThumb.borderWidth
        border.color: root.selected ? Theme.c.textStylePackThumb.borderSelected
                                    : (root.hovered ? Theme.c.textStylePackThumb.borderHover : Theme.c.textStylePackThumb.border)
        clip: true

        Behavior on border.color {
            ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
        }

        Image {
            anchors.fill: parent
            anchors.margins: 4
            visible: root.presetId.length > 0
            asynchronous: true
            fillMode: Image.Pad
            cache: !root.userPreset
            source: {
                if (!root.presetId)
                    return ""
                const url = "image://textstyle/" + root.presetId + root.query
                if (!root.userPreset)
                    return url
                return url + (root.query ? "&" : "?") + "revision=" + root.userPresetRevision
            }
            sourceSize.width: Math.max(1, Math.round(width))
            sourceSize.height: Math.max(1, Math.round(height))
        }

        Text {
            anchors.centerIn: parent
            visible: root.presetId.length === 0
            text: root.emptyLabel
            color: Theme.c.textStylePackThumb.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }
}
