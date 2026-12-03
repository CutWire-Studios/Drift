import QtQuick
import QtQuick.Controls.Basic
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 280

    Popup {
        id: host
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingXs

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: -1
            title: "Summer trip"
            subtitle: "All changes saved"
            showCheck: true
            interactive: false
        }

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: -1
            title: "Unsaved edit"
            subtitle: "Unsaved changes"
            statusColor: Theme.c.recentProjectsPopup.statusUnsaved
            showCheck: true
            interactive: false
        }

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: 0
            title: "Interview cut"
            subtitle: "/home/user/Videos/interview.drift"
            statusColor: Theme.c.recentProjectsPopup.statusExists
            removable: true
        }

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: 1
            title: "Highlighted row"
            subtitle: "/home/user/Videos/highlight.drift"
            statusColor: Theme.c.recentProjectsPopup.statusExists
            removable: true
            highlighted: true
        }

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: 2
            title: "Old project (missing)"
            subtitle: "/home/user/Videos/gone.drift"
            statusColor: Theme.c.recentProjectsPopup.statusMissing
            removable: true
            interactive: false
        }

        RecentProjectsProjectRow {
            popup: host
            modelData: ({})
            index: 3
            title: "No subtitle"
            statusColor: Theme.c.recentProjectsPopup.statusExists
        }
    }
}
