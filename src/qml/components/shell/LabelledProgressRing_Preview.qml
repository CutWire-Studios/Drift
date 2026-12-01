import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 160

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacing3xl

        LabelledProgressRing { value: 0.12 }
        LabelledProgressRing { value: 0.68 }
        LabelledProgressRing { indeterminate: true }
    }
}
