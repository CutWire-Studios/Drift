pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift
// The cameras, lights, models and 3D layers under the playhead, grouped. Clicking a row selects its clip
// (the timeline selection follows), double-clicking frames it in the 3D viewport. On a 3D scene a
// mouse double-click outside the name, a right-click or a long press offers Edit scene. A clip has no
// visibility or lock of its own, so the eye hides the track it sits on.
PanelFrame {
    id: root
    SearchAnchor {
        searchId: "outliner3d-panel"
        title: qsTr("3D Outliner")
        keywords: "3d scene list cameras lights models layers objects hierarchy visibility"
    }

    property bool shown: false
    property int menuTrack: -1
    property int menuClip: -1

    function frameClip(track, clip) {
        EditorState.selectClip(track, clip)
        EditorState.preview.frameSelection()
    }

    function editScene(track, clip) {
        const panel = SceneGraph.editScene(track, clip)
        if (panel !== "")
            ShellBridge.goDeeper({ workspace: "procedural", panel: panel })
    }

    function openRowMenu(track, clip) {
        root.menuTrack = track
        root.menuClip = clip
        rowMenu.popup()
    }

    ThemedContextMenu {
        id: rowMenu
        ThemedMenuItem {
            text: qsTr("Edit scene")
            icon.name: Theme.icons.pencil
            onTriggered: root.editScene(root.menuTrack, root.menuClip)
        }
    }

    readonly property var groupLabels: [qsTr("Cameras"), qsTr("Lights"), qsTr("Models"), qsTr("Layers")]
    readonly property var groupGlyphs: [Theme.icons.video, Theme.icons.sun, Theme.icons.box, Theme.icons.layers]

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("3D Outliner")
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingLg
        visible: list.count === 0
        glyph: Theme.icons.box
        title: qsTr("No cameras, lights, models or 3D layers at the playhead.")
    }

    ListView {
        id: list
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        visible: count > 0
        clip: true
        model: EditorState.preview.outliner
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar {}

        section.property: "group"
        section.delegate: Item {
            id: sec
            required property string section
            width: ListView.view.width
            height: 26

            Text {
                anchors.left: parent.left
                anchors.leftMargin: Theme.pagePadding
                anchors.verticalCenter: parent.verticalCenter
                text: root.groupLabels[parseInt(sec.section)]
                color: Theme.c.outliner3dPanel.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                font.weight: Font.Medium
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.c.outliner3dPanel.divider
            }
        }

        delegate: Rectangle {
            id: row
            required property int group
            required property string name
            required property int trackIndex
            required property int clipIndex
            required property bool selected
            required property bool hidden
            required property bool procedural
            required property string warning

            width: ListView.view.width
            height: 30
            color: row.selected ? Theme.c.outliner3dPanel.rowSelected
                                : (rowHover.hovered ? Theme.c.outliner3dPanel.rowHover : "transparent")

            HoverHandler { id: rowHover }
            TapHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                onTapped: EditorState.selectClip(row.trackIndex, row.clipIndex)
                onDoubleTapped: eventPoint => {
                    const x = eventPoint.position.x
                    const onName = x >= label.x && x <= label.x + label.width
                    if (row.procedural && !onName && x < eye.x)
                        root.editScene(row.trackIndex, row.clipIndex)
                    else
                        root.frameClip(row.trackIndex, row.clipIndex)
                }
            }
            TapHandler {
                acceptedDevices: PointerDevice.TouchScreen
                onTapped: EditorState.selectClip(row.trackIndex, row.clipIndex)
                onDoubleTapped: root.frameClip(row.trackIndex, row.clipIndex)
                onLongPressed: {
                    if (row.procedural)
                        root.openRowMenu(row.trackIndex, row.clipIndex)
                }
            }
            TapHandler {
                enabled: row.procedural
                acceptedButtons: Qt.RightButton
                onTapped: root.openRowMenu(row.trackIndex, row.clipIndex)
            }

            IconGlyph {
                id: kindIcon
                anchors.left: parent.left
                anchors.leftMargin: Theme.pagePadding
                anchors.verticalCenter: parent.verticalCenter
                glyph: root.groupGlyphs[row.group]
                iconSize: 14
                iconColor: Theme.c.outliner3dPanel.foregroundMuted
            }

            Text {
                id: label
                anchors.left: kindIcon.right
                anchors.leftMargin: Theme.spacingMd
                width: Math.min(implicitWidth, (caution.visible ? caution.x : eye.x) - x - Theme.spacingSm)
                anchors.verticalCenter: parent.verticalCenter
                text: row.name.length > 0 ? row.name : root.groupLabels[row.group]
                elide: Text.ElideRight
                opacity: row.hidden ? 0.5 : 1
                color: Theme.c.outliner3dPanel.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }

            IconGlyph {
                id: caution
                visible: row.warning.length > 0
                anchors.right: eye.left
                anchors.rightMargin: Theme.spacingSm
                anchors.verticalCenter: parent.verticalCenter
                glyph: Theme.icons.warning
                iconSize: 14
                iconColor: Theme.c.model3DInspector.iconWarning

                HoverHandler { id: cautionHover }
                ThemedToolTip {
                    text: row.warning
                    visible: cautionHover.hovered
                }
            }

            IconButton {
                id: eye
                anchors.right: parent.right
                anchors.rightMargin: Theme.spacingSm
                anchors.verticalCenter: parent.verticalCenter
                buttonSize: 22
                iconSize: 14
                glyph: row.hidden ? Theme.icons.eyeOff : Theme.icons.eye
                tooltip: row.hidden ? qsTr("Show this clip's track") : qsTr("Hide this clip's track")
                onClicked: EditorState.setTrackHidden(row.trackIndex, !row.hidden)
            }
        }
    }
}
