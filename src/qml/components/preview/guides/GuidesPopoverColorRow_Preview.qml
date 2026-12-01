import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        GuidesPopoverColorRow {
            width: 288
            item: ({ color: "#ff3b30", opacity: 1 })
        }
        GuidesPopoverColorRow {
            width: 288
            item: ({ color: "#34c759", opacity: 0.4 })
        }
    }
}
