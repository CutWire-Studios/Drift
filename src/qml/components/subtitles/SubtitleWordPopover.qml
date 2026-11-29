pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// Everything about one caption word: timing, emphasis role, colour and weight, emoji, and the cue
// edits that start at it. Each change is one undo step in EditorState.subtitles.
Popup {
    id: root

    property int track: EditorState.selectedTrack
    property int clipIndex: EditorState.selectedClip
    property int cue: -1
    property int word: -1
    property var info: ({})
    property var emojis: []
    readonly property var subs: EditorState.subtitles
    readonly property var style: info.style ?? ({})

    function openFor(trackNumber, clipNumber, cueIndex, wordIndex) {
        track = trackNumber
        clipIndex = clipNumber
        cue = cueIndex
        word = wordIndex
        refresh()
        open()
    }

    function refresh() {
        info = subs.wordAt(track, clipIndex, cue, word)
        if (!info.text)
            close()
    }

    function patch(values) {
        subs.setWord(track, clipIndex, cue, word, values)
    }

    function patchStyle(values) {
        patch({ style: Object.assign({ color: style.color ?? "", scale: style.scale ?? 1 }, style, values) })
    }

    function finish(done) {
        if (done)
            close()
    }

    parent: Overlay.overlay
    modal: Theme.phone
    focus: true
    padding: Theme.spacingMd
    width: Theme.phone ? Overlay.overlay.width : 320
    x: Theme.phone ? 0 : Math.max(0, Math.min(Overlay.overlay.width - width, (Overlay.overlay.width - width) / 2))
    y: Theme.phone ? Overlay.overlay.height - height : Math.max(0, (Overlay.overlay.height - height) / 2)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    onAboutToShow: emojis = subs.emojiChoices()

    Connections {
        target: root.subs
        function onCuesChanged() {
            if (root.visible)
                root.refresh()
        }
    }

    background: Rectangle {
        color: Theme.c.subtitleWordPopover.background
        border.width: Theme.c.subtitleWordPopover.borderWidth
        border.color: Theme.c.subtitleWordPopover.border
        radius: Theme.c.subtitleWordPopover.radius
    }

    component SectionLabel: Text {
        color: Theme.c.subtitleWordPopover.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    contentItem: Column {
        spacing: Theme.spacingMd

        Text {
            width: parent.width
            text: root.info.text ?? ""
            elide: Text.ElideRight
            color: Theme.c.subtitleWordPopover.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeBase
            font.weight: Font.DemiBold
        }

        Row {
            spacing: Theme.spacingMd

            Column {
                spacing: Theme.spacingXs
                SectionLabel { text: qsTr("Start") }
                ThemedTextField {
                    width: 100
                    text: (root.info.start ?? 0).toFixed(3)
                    onEditingFinished: {
                        const v = parseFloat(text)
                        if (!isNaN(v))
                            root.patch({ start: v })
                    }
                }
            }
            Column {
                spacing: Theme.spacingXs
                SectionLabel { text: qsTr("End") }
                ThemedTextField {
                    width: 100
                    text: (root.info.end ?? 0).toFixed(3)
                    onEditingFinished: {
                        const v = parseFloat(text)
                        if (!isNaN(v))
                            root.patch({ end: v })
                    }
                }
            }
        }

        Column {
            spacing: Theme.spacingXs
            width: parent.width
            SectionLabel { text: qsTr("Emphasis") }
            Flow {
                width: parent.width
                spacing: Theme.spacingXs
                Repeater {
                    model: [
                        { label: qsTr("Auto"), role: -1 },
                        { label: qsTr("Base"), role: 0 },
                        { label: qsTr("E1"), role: 2 },
                        { label: qsTr("E2"), role: 3 },
                        { label: qsTr("E3"), role: 4 }
                    ]
                    ThemedChip {
                        required property var modelData
                        text: modelData.label
                        selected: (root.info.role ?? -1) === modelData.role
                        onClicked: root.patch({ role: modelData.role })
                    }
                }
            }
        }

        Column {
            spacing: Theme.spacingXs
            width: parent.width
            SectionLabel { text: qsTr("Look") }
            Row {
                spacing: Theme.spacingMd
                ColorSwatchField {
                    hex: root.style.color || "#ffffffff"
                    onEdited: (value) => root.patchStyle({ color: value })
                }
                ThemedChip {
                    text: qsTr("B")
                    font.bold: true
                    selected: !!root.style.bold
                    onClicked: root.patchStyle({ bold: !root.style.bold })
                }
                ThemedChip {
                    text: qsTr("I")
                    font.italic: true
                    selected: !!root.style.italic
                    onClicked: root.patchStyle({ italic: !root.style.italic })
                }
                ThemedChip {
                    text: qsTr("Reset")
                    visible: root.info.style !== undefined
                    onClicked: root.patch({ style: {} })
                }
            }
        }

        Column {
            spacing: Theme.spacingXs
            width: parent.width
            SectionLabel { text: qsTr("Emoji") }
            Flickable {
                width: parent.width
                height: Math.min(contentHeight, 96)
                contentHeight: emojiFlow.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: AppScrollBar { }

                Flow {
                    id: emojiFlow
                    width: parent.width
                    Repeater {
                        model: root.emojis
                        Rectangle {
                            id: cell
                            required property string modelData
                            readonly property real side: Theme.phone ? Theme.androidChipHeight : 32
                            width: side
                            height: side
                            radius: Theme.c.subtitleWordChip.radius
                            color: (root.info.emoji ?? "") === modelData || cellArea.containsMouse
                                   ? Theme.c.subtitleWordPopover.emojiHover : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: cell.modelData
                                font.pixelSize: Theme.fontSizeBase
                            }
                            MouseArea {
                                id: cellArea
                                anchors.fill: parent
                                anchors.margins: -Math.max(0, (Theme.androidMinTouchTarget - cell.side) / 2)
                                hoverEnabled: true
                                onClicked: root.patch({ emoji: (root.info.emoji ?? "") === cell.modelData ? "" : cell.modelData })
                            }
                        }
                    }
                }
            }
        }

        Flow {
            width: parent.width
            spacing: Theme.spacingXs
            ThemedChip {
                text: root.info.hidden ? qsTr("Show word") : qsTr("Hide word")
                onClicked: root.patch({ hidden: !root.info.hidden })
            }
            ThemedChip {
                text: qsTr("Line break here")
                enabled: root.word > 0
                onClicked: root.finish(root.subs.toggleLineBreak(root.track, root.clipIndex, root.cue, root.word))
            }
            ThemedChip {
                text: qsTr("Split cue here")
                enabled: root.word > 0
                onClicked: root.finish(root.subs.splitCueAtWord(root.track, root.clipIndex, root.cue, root.word))
            }
            ThemedChip {
                text: qsTr("Merge with next")
                onClicked: root.finish(root.subs.mergeCueWithNext(root.track, root.clipIndex, root.cue))
            }
            ThemedChip {
                text: qsTr("Remove word")
                onClicked: root.finish(root.subs.removeWord(root.track, root.clipIndex, root.cue, root.word))
            }
        }
    }
}
