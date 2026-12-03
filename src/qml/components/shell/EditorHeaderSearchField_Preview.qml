import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 120

    EditorHeaderSearchField {
        anchors.top: parent.top
        anchors.topMargin: Theme.spacingXl
        anchors.horizontalCenter: parent.horizontalCenter
        width: 420
    }
}
