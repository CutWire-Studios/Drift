import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 320

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        SourceLabSection {
            width: parent.width
            title: "Expanded"
            dirty: true

            ThemedLabel {
                text: "Section content"
            }
        }

        SourceLabSection {
            width: parent.width
            title: "Collapsed"
            expanded: false
        }

        SourceLabSection {
            width: parent.width
            title: "Not resettable"
            resettable: false

            ThemedLabel {
                text: "Section content"
            }
        }
    }
}
