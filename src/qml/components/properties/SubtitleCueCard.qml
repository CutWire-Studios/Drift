import QtQuick
import Drift

Item {
    property var editor
    id: cueDelegate
    required property int index
    required property real start
    required property real end
    required property string text
    required property var words
    readonly property bool isActive: index === editor.activeCueIndex
    readonly property bool isSelected: index === editor.selectedCueIndex

    width: ListView.view ? ListView.view.width : 0
    height: card.height
    z: rowActions.shown ? 2 : 0

    readonly property var wordList: words.length > 0 ? words : text.split(/\s+/).filter(w => w.length > 0).map(w => ({ text: w }))

    HoverHandler { id: cardHover }

    Rectangle {
        id: card
        width: parent.width
        height: Math.max(lineCol.implicitHeight + 14, Theme.touchInput && Theme.compact ? Theme.androidRowHeight : 0)
        radius: Theme.c.subtitleCueCard.radius
        color: cueDelegate.isSelected ? Theme.c.subtitleCueCard.backgroundSelected : (rowHover.containsMouse ? Theme.c.subtitleCueCard.backgroundHover : "transparent")
        border.width: (cueDelegate.isSelected || cueDelegate.isActive || rowHover.containsMouse) ? Theme.c.subtitleCueCard.borderWidth : 0
        border.color: cueDelegate.isActive ? Theme.c.subtitleCueCard.borderActive : (cueDelegate.isSelected ? Theme.c.subtitleCueCard.borderSelected : (rowHover.containsMouse ? Theme.c.subtitleCueCard.borderHover : "transparent"))

        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

        MouseArea {
            id: rowHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                editor.selectCue(cueDelegate.index)
                if (editor.compactEdit)
                    editor.cueEditRequested(cueDelegate.index)
            }
        }

        Column {
            id: lineCol
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            // The bin's slot is reserved even while it is hidden, so the wrapped
            // caption text doesn't reflow as the pointer moves down the list.
            width: parent.width - 24 - deleteButton.width
            spacing: 2

            Text {
                text: editor.formatCueTime(cueDelegate.start) + "  →  "
                      + editor.formatCueTime(cueDelegate.end)
                color: Theme.c.subtitleCueCard.foregroundMuted
                font.family: Theme.touchInput && Theme.compact ? Theme.fontFamily : Theme.monoFontFamily
                font.pixelSize: Theme.touchInput && Theme.compact ? Theme.fontSizeSm : Theme.fontSizeXs
                opacity: (cueDelegate.isActive || cueDelegate.isSelected) ? 0.95 : (rowHover.containsMouse ? 0.85 : 0.65)
                Behavior on opacity { NumberAnimation { duration: 150 } }
            }

            Text {
                visible: cueDelegate.wordList.length === 0
                text: qsTr("(empty)")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
                font.italic: true
                color: Theme.c.subtitleCueCard.foregroundBase
                opacity: 0.82
            }

            Flow {
                width: parent.width
                spacing: 2

                Repeater {
                    model: cueDelegate.wordList

                    Rectangle {
                        id: chip
                        required property int index
                        required property var modelData
                        readonly property bool marked: (modelData.role ?? -1) >= 0 || modelData.style !== undefined
                                                       || !!modelData.emoji || !!modelData.hidden
                        width: chipText.implicitWidth + 8
                        height: chipText.implicitHeight + 4
                        radius: Theme.c.subtitleWordChip.radius
                        color: chipArea.containsMouse ? Theme.c.subtitleWordChip.backgroundHover : "transparent"
                        border.width: chipArea.containsMouse ? Theme.c.subtitleWordChip.borderWidth : 0
                        border.color: Theme.c.subtitleWordChip.border

                        Text {
                            id: chipText
                            anchors.centerIn: parent
                            text: chip.modelData.text
                            font.family: Theme.fontFamily
                            font.pixelSize: cueDelegate.isActive ? Theme.fontSizeBase : Theme.fontSizeSm
                            font.weight: cueDelegate.isActive ? Font.DemiBold : Font.Normal
                            font.strikeout: !!chip.modelData.hidden
                            color: chip.modelData.hidden ? Theme.c.subtitleWordChip.foregroundHidden
                                   : (cueDelegate.isActive ? Theme.c.subtitleCueCard.accentClip
                                      : (cueDelegate.isSelected || rowHover.containsMouse ? Theme.c.subtitleCueCard.foreground : Theme.c.subtitleCueCard.foregroundBase))
                        }

                        Rectangle {
                            visible: chip.marked
                            width: 4
                            height: 4
                            radius: 2
                            color: Theme.c.subtitleWordChip.dot
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 1
                        }

                        MouseArea {
                            id: chipArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                editor.selectCue(cueDelegate.index)
                                editor.openWordPopover(cueDelegate.index, chip.index)
                            }
                        }
                    }
                }
            }
        }

        IconButton {
            id: deleteButton
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            glyph: Theme.icons.trash
            variant: "ghost"
            iconSize: Theme.iconSizeSm
            tooltip: qsTr("Delete this subtitle")
            opacity: (rowHover.containsMouse || cueDelegate.isSelected || visualFocus
                      || Theme.touchInput) ? 1 : 0
            enabled: opacity > 0
            onClicked: editor.removeCue(cueDelegate.index)

            Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
        }
    }

    // Hover actions between this cue and the next.
    Row {
        id: rowActions
        readonly property bool shown: cardHover.hovered || pillHover.hovered || cueDelegate.isSelected
        anchors.horizontalCenter: parent.horizontalCenter
        y: card.height - height / 2
        spacing: Theme.spacingXs
        visible: shown

        HoverHandler { id: pillHover }

        ThemedChip {
            text: qsTr("Add line")
            variant: "secondary"
            onClicked: EditorState.subtitles.addCueAfter(editor.trackIndex, editor.clipIndex, cueDelegate.index)
        }
        ThemedChip {
            text: qsTr("Merge")
            variant: "secondary"
            visible: cueDelegate.index + 1 < editor.cues.length
            onClicked: EditorState.subtitles.mergeCueWithNext(editor.trackIndex, editor.clipIndex, cueDelegate.index)
        }
    }
}
