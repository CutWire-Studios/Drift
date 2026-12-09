pragma ComponentBehavior: Bound
import QtQuick
import Drift

// Media Repair on the phone, where there is no workspace to switch to: the block map on top and
// the other panels one at a time below it. Works on bin videos only (see MediaRepairFilesPanel).
ToolWindow {
    id: root

    property string page: "files"

    width: 760
    height: 640
    minimumWidth: 360
    minimumHeight: 480
    title: qsTr("Media Repair")
    color: Theme.c.mediaRepair.windowBackground

    // An empty assetId opens a file the import refused, which has no bin row.
    function openFor(assetId, path) {
        const id = assetId.length > 0 ? EditorState.mediaRepair.openAsset(assetId)
                                      : EditorState.mediaRepair.openPath(path)
        root.page = id.length > 0 ? "report" : "files"
        root.show()
        root.raise()
        root.requestActivate()
    }

    Item {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd

        MediaRepairMapPanel {
            id: mapPanel
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: Math.round(parent.height * 0.42)
            shown: root.visible
            // A tap on the map asks to see that block.
            onBlockActivated: root.page = "inspect"
        }

        Flow {
            id: tabs
            anchors.top: mapPanel.bottom
            anchors.topMargin: Theme.spacingMd
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: Theme.spacingSm

            Repeater {
                model: [
                    { id: "files", label: qsTr("Files") },
                    { id: "inspect", label: qsTr("Inspect") },
                    { id: "report", label: qsTr("Report") },
                    { id: "save", label: qsTr("Save") }
                ]

                ThemedChip {
                    required property var modelData
                    text: modelData.label
                    selected: root.page === modelData.id
                    onClicked: root.page = modelData.id
                }
            }
        }

        Item {
            id: pages
            anchors.top: tabs.bottom
            anchors.topMargin: Theme.spacingMd
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom

            MediaRepairFilesPanel {
                anchors.fill: parent
                visible: root.page === "files"
                shown: root.visible && visible
                binOnly: true
            }
            MediaRepairInspectorPanel {
                anchors.fill: parent
                visible: root.page === "inspect"
                shown: root.visible && visible
            }
            MediaRepairReportPanel {
                anchors.fill: parent
                visible: root.page === "report"
                shown: root.visible && visible
            }
            MediaRepairOutputPanel {
                anchors.fill: parent
                visible: root.page === "save"
                shown: root.visible && visible
                compact: true
            }
        }
    }
}
