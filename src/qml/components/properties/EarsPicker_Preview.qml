import QtQuick
import Drift

// The ears picker in each state: standard ears, imported ears chosen, missing ears, an import running,
// a failed import and speakers. The inputs are set here; the buttons act on the real project.
Item {
    id: root

    implicitWidth: 3 * 320 + 4 * Theme.spacingLg
    implicitHeight: 2 * 340 + 3 * Theme.spacingLg

    readonly property var sets: [
        { "id": "standard", "name": qsTr("Standard"), "builtin": true },
        { "id": "ears1", "name": qsTr("Ears 1"), "builtin": true },
        { "id": "ears2", "name": qsTr("Ears 2"), "builtin": true },
        { "id": "ears3", "name": qsTr("Ears 3"), "builtin": true },
        { "id": "ears4", "name": qsTr("Ears 4"), "builtin": true },
        { "id": "ears5", "name": qsTr("Ears 5"), "builtin": true },
        { "id": "custom-1", "name": qsTr("My ears"), "builtin": false }
    ]

    Rectangle {
        anchors.fill: parent
        color: Theme.c.panelFrame.background
    }

    Grid {
        x: Theme.spacingLg
        y: Theme.spacingLg
        columns: 3
        spacing: Theme.spacingLg

        EarsPicker {
            width: 320
            sets: root.sets
            current: "ears2"
            missing: false
            imported: false
            importing: false
            error: ""
            headphones: true
        }

        EarsPicker {
            width: 320
            sets: root.sets
            current: "custom-1"
            missing: false
            imported: true
            importing: false
            error: ""
            headphones: true
        }

        EarsPicker {
            width: 320
            sets: root.sets
            current: "custom-2"
            missing: true
            imported: false
            importing: false
            error: ""
            headphones: true
        }

        EarsPicker {
            width: 320
            sets: root.sets
            current: "standard"
            missing: false
            imported: false
            importing: true
            error: ""
            headphones: true
        }

        EarsPicker {
            width: 320
            sets: root.sets
            current: "standard"
            missing: false
            imported: false
            importing: false
            error: qsTr("This file has no head measurements Drift can use.")
            headphones: true
        }

        EarsPicker {
            width: 320
            sets: root.sets
            current: "ears1"
            missing: false
            imported: false
            importing: false
            error: ""
            headphones: false
        }
    }
}
