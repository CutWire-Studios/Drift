import QtQuick
import Drift
// One caption style in the gallery. While the pointer rests on it the thumbnail plays the style's
// animation; the gallery turns the hover into a live preview on the clip.
Column {
    id: root
    required property var modelData
    required property real cardSize
    property bool selected: false
    signal picked()
    signal previewRequested()
    signal previewEnded()

    readonly property bool isNone: !!modelData.none
    property int hoverMs: 0
    readonly property bool animating: hover.hovered && !isNone && !!modelData.animated

    width: cardSize
    spacing: Theme.spacingSm
    scale: tap.pressed ? 0.97 : (hover.hovered ? 1.02 : 1.0)
    Behavior on scale {
        NumberAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
    }

    onAnimatingChanged: if (!animating) hoverMs = 0

    Timer {
        interval: 140
        repeat: true
        running: root.animating
        onTriggered: root.hoverMs = (root.hoverMs + interval) % 3000
    }

    Timer {
        id: intent
        interval: 220
        onTriggered: root.previewRequested()
    }

    TextStylePackThumb {
        width: parent.width
        height: Math.round(width * 0.55)
        presetId: root.isNone ? "" : root.modelData.id
        query: root.animating ? "?t=" + root.hoverMs + "&word=" + (Math.floor(root.hoverMs / 450) % 5) : ""
        emptyLabel: qsTr("No style")
        selected: root.selected
        hovered: hover.hovered

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
            onHoveredChanged: {
                if (hovered) {
                    intent.restart()
                } else {
                    intent.stop()
                    root.previewEnded()
                }
            }
        }

        TapHandler {
            id: tap
            onTapped: {
                intent.stop()
                root.picked()
            }
        }
    }

    Text {
        width: parent.width
        text: root.isNone ? qsTr("No style") : root.modelData.label
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        color: root.selected || hover.hovered ? Theme.c.textStylePackCard.foregroundHover
                                              : Theme.c.textStylePackCard.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }
}
