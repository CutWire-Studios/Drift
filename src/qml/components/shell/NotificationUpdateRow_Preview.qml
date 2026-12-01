import QtQuick
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 120

    NotificationUpdateRow {
        width: parent.width
        showUpdate: true
        rowHeight: Theme.controlHeight + Theme.spacingXl
        horizontalPadding: Theme.spacingLg
    }
}
