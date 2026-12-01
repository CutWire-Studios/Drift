import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 280

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        TouchContextBar { }
        TouchContextBar {
            chips: ["lockRatio", "constrain", "fromCenter", "snap", "breakHandle", "exclude"]
            lockRatio: true
            snap: false
        }
        TouchContextBar {
            chips: ["snap"]

            ThemedChip { text: qsTr("Done") }
        }
    }
}
