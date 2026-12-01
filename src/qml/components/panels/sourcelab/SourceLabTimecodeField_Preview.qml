import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        SourceLabTimecodeField {
            seconds: 0
            duration: 60
        }

        SourceLabTimecodeField {
            seconds: 12.5
            fps: 24
            duration: 60
        }
    }
}
