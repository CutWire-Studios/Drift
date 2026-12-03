import QtQuick
import Drift

Item {
    implicitWidth: 460
    implicitHeight: 220

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingSm

        StartScreenProjectRow {
            width: parent.width
            modelData: ({ name: "Summer trip", path: "/home/user/Videos/summer-trip.drift", exists: true })
        }

        StartScreenProjectRow {
            width: parent.width
            modelData: ({ name: "Interview cut", path: "/home/user/Videos/interview.drift", exists: true })
        }

        StartScreenProjectRow {
            width: parent.width
            modelData: ({ name: "Old project", path: "/home/user/Videos/gone.drift", exists: false })
        }
    }
}
