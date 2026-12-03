import QtQuick
import QtQuick.Controls.Basic
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 240

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        Flickable {
            width: 180
            height: parent.height
            contentWidth: width
            contentHeight: col.height
            clip: true
            ScrollBar.vertical: AppScrollBar {}

            Column {
                id: col
                width: parent.width - 16
                Repeater {
                    model: 20
                    ThemedLabel {
                        required property int index
                        text: "Row " + (index + 1)
                        tone: "default"
                        size: "sm"
                        height: 24
                    }
                }
            }
        }

        Flickable {
            width: 180
            height: parent.height
            contentWidth: 600
            contentHeight: height - 20
            clip: true
            ScrollBar.horizontal: AppScrollBar {}

            Rectangle {
                width: 600
                height: parent.height - 20
                color: Theme.c.themedTextField.background
            }
        }
    }
}
