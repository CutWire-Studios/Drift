import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 120

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        TextInspectorTabBar {
            width: parent.width
            textTab: "text"
        }
        TextInspectorTabBar {
            width: parent.width
            textTab: "animate"
        }
    }
}
