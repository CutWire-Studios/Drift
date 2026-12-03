import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 360
    readonly property var sample: [
        { id: "v1", kind: "v", pos: 0.5, color: "#ff3b30", opacity: 1, locked: false },
        { id: "r1", kind: "rect", left: 0.05, right: 0.05, top: 0.05, bottom: 0.05, color: "#34c759", opacity: 0.6, locked: true },
        { id: "a1", kind: "aspect", aspectW: 9, aspectH: 16, aspect: 0.5625, color: "#0a84ff", opacity: 0.8, locked: false }
    ]

    Row {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        Column {
            width: 340
            spacing: Theme.spacingLg

            GuidesPopoverItemRow {
                index: 0
                items: sample
                setId: "none"
                editable: true
            }
            GuidesPopoverItemRow {
                index: 2
                items: sample
                setId: "none"
                editable: true
            }
        }
        Column {
            width: 340
            spacing: Theme.spacingLg

            GuidesPopoverItemRow {
                index: 1
                items: sample
                setId: "none"
                editable: false
            }
        }
    }
}
