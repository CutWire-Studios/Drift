import QtQuick
import QtQuick.Controls.Basic
import Drift
// Caption styles for the selected subtitle clip: chips, a grid of animated thumbnails whose first
// cell is "No style", and a Customize page. A click applies, hovering previews on the clip.
Item {
    id: root

    property string chip: "all"
    property bool customizing: false
    // Fired after a style was applied; the phone page uses it to step back to the editor.
    signal applied()

    readonly property int trackIndex: EditorState.selectedTrack
    readonly property int clipIndex: EditorState.selectedClip
    readonly property var clipData: {
        void EditorState.selectionRevision
        void EditorState.tracksRevision
        return EditorState.selectedClipData
    }
    readonly property bool isSubtitle: !!clipData && clipData.kind === "subtitle"
    readonly property string appliedId: {
        void EditorState.tracksRevision
        return isSubtitle ? EditorState.captions.appliedStyleId(trackIndex, clipIndex) : ""
    }

    property int stylesTick: 0
    readonly property var chips: EditorState.captions.chips()
    readonly property var cells: {
        void root.stylesTick
        return [{ id: "", label: qsTr("No style"), none: true }].concat(EditorState.captions.styles(root.chip))
    }
    readonly property string appliedLabel: {
        for (let i = 0; i < root.cells.length; ++i) {
            if (root.cells[i].id === root.appliedId && !root.cells[i].none)
                return root.cells[i].label
        }
        return qsTr("Custom")
    }

    Connections {
        target: EditorState
        function onUserTextPresetsChanged() { root.stylesTick++ }
    }

    Component.onDestruction: EditorState.captions.endPreview()
    onVisibleChanged: if (!visible) EditorState.captions.endPreview()

    Item {
        id: toolbar
        visible: !root.customizing && root.isSubtitle
        width: parent.width
        height: visible ? Theme.controlHeightSm + Theme.spacingLg : 0

        ScrollStrip {
            anchors.left: parent.left
            anchors.right: customizeButton.left
            anchors.leftMargin: Theme.pagePadding
            anchors.rightMargin: Theme.spacingSm
            anchors.verticalCenter: parent.verticalCenter
            height: Theme.controlHeightSm

            Row {
                height: parent.height
                spacing: Theme.spacingSm

                Repeater {
                    model: root.chips
                    delegate: ThemedChip {
                        required property var modelData
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        variant: "outline"
                        selected: root.chip === modelData.id
                        onClicked: root.chip = modelData.id
                    }
                }
            }
        }

        ThemedButton {
            id: customizeButton
            anchors.right: parent.right
            anchors.rightMargin: Theme.pagePadding
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Customize")
            variant: "secondary"
            onClicked: root.customizing = true
        }
    }

    FontMetrics {
        id: labelMetrics
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    GridView {
        id: grid
        visible: !root.customizing && root.isSubtitle
        readonly property int columnCount: Math.max(2, Math.round(width / (Theme.assetCardWidth + Theme.assetCardGap)))
        readonly property real cardSize: Math.floor(width / columnCount) - Theme.assetCardGap
        x: Theme.pagePadding
        y: toolbar.height + Theme.spacingSm
        width: parent.width - Theme.pagePadding * 2 + Theme.assetCardGap
        height: parent.height - y
        bottomMargin: Theme.spacing3xl
        clip: true
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }
        cellWidth: Math.floor(width / columnCount)
        cellHeight: Math.round(cardSize * 0.55) + Theme.spacingSm + Math.ceil(labelMetrics.height) + Theme.assetCardGap
        model: root.cells

        delegate: CaptionStyleCell {
            cardSize: grid.cardSize
            selected: modelData.none ? (root.appliedId === "" || root.appliedId === "subtitle")
                                     : root.appliedId === modelData.id
            onPicked: {
                if (EditorState.captions.applyStyle(root.trackIndex, root.clipIndex, modelData.id))
                    root.applied()
            }
            onPreviewRequested: EditorState.captions.previewStyle(root.trackIndex, root.clipIndex, modelData.id)
            onPreviewEnded: EditorState.captions.endPreview()
        }
    }

    CaptionCustomizePanel {
        anchors.fill: parent
        visible: root.customizing && root.isSubtitle
        active: visible
        styleLabel: root.appliedLabel
        trackIndex: root.trackIndex
        clipIndex: root.clipIndex
        onCloseRequested: root.customizing = false
    }

    EmptyState {
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(0, (parent.height - height) / 2)
        width: Math.min(parent.width - Theme.spacing3xl, 260)
        visible: !root.isSubtitle
        compact: true
        glyph: Theme.icons.captions
        title: qsTr("No subtitle clip selected")
        hint: qsTr("Select a subtitle clip, or generate captions from a clip's audio, to pick a style.")
    }
}
