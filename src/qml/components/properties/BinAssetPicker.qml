import QtQuick
import QtQuick.Controls.Basic
import Drift

// Pick one video or image from the project bin, or import a file into it and pick that. The bin
// keeps the proxy, relink and missing-media state of what is picked, so a feature stores the asset
// id, not a path.
Popup {
    id: root

    property string currentAssetId: ""
    property string importTitle: qsTr("Import Media")
    property var kinds: ["video", "image"]

    signal picked(string assetId)

    readonly property real rowHeight: Math.max(Theme.controlHeight + Theme.spacingXs, Theme.androidMinTouchTarget)

    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: Math.min(360, Overlay.overlay ? Overlay.overlay.width - 2 * Theme.spacingLg : 360)
    padding: Theme.spacingMd
    modal: true
    dim: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    // The native dialog spins a nested event loop and the pick edits the project, which can rebuild
    // the inspector that owns this popup, so the work runs from a queued call on captured values.
    function importFile() {
        const title = root.importTitle
        const filter = AssetLibrary.mediaNameFilter()
        root.close()
        Qt.callLater(() => {
            const url = FileDialogs.openFile(title, [filter])
            if (url && url.toString() !== "") {
                const id = AssetLibrary.importOne(url)
                if (id !== "")
                    root.picked(id)
            }
        })
    }

    background: Rectangle {
        color: Theme.c.binAssetPicker.background
        border.width: Theme.c.binAssetPicker.borderWidth
        border.color: Theme.c.binAssetPicker.border
        radius: Theme.c.binAssetPicker.radius
    }

    contentItem: Column {
        spacing: Theme.spacingXs

        Text {
            width: parent.width
            leftPadding: Theme.spacingSm
            topPadding: Theme.spacingXs
            bottomPadding: Theme.spacingXs
            text: qsTr("Media in the project")
            color: Theme.c.binAssetPicker.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
            font.weight: Font.Medium
        }

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, root.rowHeight * 6)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: AssetKindFilterModel {
                sourceModel: AssetLibrary
                kinds: root.kinds
            }

            delegate: Rectangle {
                id: row
                required property string id
                required property string name
                required property string kind

                width: list.width
                height: root.rowHeight
                radius: Theme.c.binAssetPicker.rowRadius
                color: row.id === root.currentAssetId ? Theme.c.binAssetPicker.rowSelected
                       : rowMouse.containsMouse ? Theme.c.binAssetPicker.rowHover : "transparent"

                Text {
                    anchors.left: parent.left
                    anchors.right: rowState.left
                    anchors.leftMargin: Theme.spacingLg
                    anchors.rightMargin: Theme.spacingSm
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.name
                    elide: Text.ElideMiddle
                    color: Theme.c.binAssetPicker.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSm
                }
                Text {
                    id: rowState
                    readonly property bool missing: (Reactive.dependsOn(AssetLibrary.badgeRevision),
                                                     AssetLibrary.isMissing(row.id))
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.spacingLg
                    anchors.verticalCenter: parent.verticalCenter
                    text: rowState.missing ? qsTr("Missing") : row.kind
                    color: rowState.missing ? Theme.c.binAssetPicker.warning
                                                          : Theme.c.binAssetPicker.foregroundMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeXs
                }
                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        Haptics.confirm()
                        root.close()
                        root.picked(row.id)
                    }
                }
            }
        }

        Text {
            width: parent.width
            visible: list.count === 0
            horizontalAlignment: Text.AlignHCenter
            topPadding: Theme.spacingMd
            bottomPadding: Theme.spacingMd
            text: qsTr("No video or image in the bin yet")
            color: Theme.c.binAssetPicker.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.c.binAssetPicker.border
            opacity: 0.5
        }

        Rectangle {
            width: parent.width
            height: root.rowHeight
            radius: Theme.c.binAssetPicker.rowRadius
            color: importMouse.containsMouse ? Theme.c.binAssetPicker.rowHover : "transparent"

            Text {
                anchors.left: parent.left
                anchors.leftMargin: Theme.spacingLg
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Import file…")
                color: Theme.c.binAssetPicker.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
            MouseArea {
                id: importMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.importFile()
            }
        }
    }
}
