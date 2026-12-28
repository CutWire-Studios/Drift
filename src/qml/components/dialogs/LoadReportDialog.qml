pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// Shown after opening a project that could not be taken as it was: parts lost or repaired, and
// parts of a newer Drift that are kept but not shown.
ThemedDialog {
    id: root

    // projectLoadReport; a preview fixture sets a plain object with the same fields.
    property var report: EditorState.projectFile.loadReport

    title: qsTr("Some parts of this project need attention")
    acceptText: qsTr("OK")
    showReject: false
    preferredWidth: Theme.dialogWidthMd

    onClosed: EditorState.projectFile.dismissLoadReport()

    component PartList: Column {
        id: list
        property string heading
        property var parts: []

        spacing: Theme.spacingXs
        visible: parts.length > 0

        ThemedLabel {
            width: list.width
            tone: "default"
            size: "sm"
            font.weight: Font.Medium
            wrapMode: Text.WordWrap
            text: list.heading
        }

        Repeater {
            model: list.parts

            ThemedLabel {
                required property string modelData
                width: list.width
                size: "sm"
                wrapMode: Text.WordWrap
                text: modelData
            }
        }
    }

    contentItem: Flickable {
        implicitHeight: Math.min(column.implicitHeight, root.availableContentHeight)
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: column
            width: parent.width
            spacing: Theme.spacingXl

            ThemedLabel {
                width: parent.width
                size: "sm"
                wrapMode: Text.WordWrap
                visible: root.report.lost.length > 0
                text: qsTr("The damaged file has not been changed. Saving will ask for a new place.")
            }

            PartList {
                width: parent.width
                heading: qsTr("Lost")
                parts: root.report.lost
            }

            PartList {
                width: parent.width
                heading: qsTr("Repaired from the backup copy in the file")
                parts: root.report.repaired
            }

            PartList {
                width: parent.width
                heading: qsTr("From a newer version of Drift: kept, but not shown")
                parts: root.report.newer
            }
        }
    }
}
