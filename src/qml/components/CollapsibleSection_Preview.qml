import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        CollapsibleSection {
            width: parent.width - 2 * Theme.spacingMd
            title: "Expanded"
            tooltip: "An expanded section"
            ThemedLabel { text: "Section content"; tone: "default" }
        }
        CollapsibleSection {
            width: parent.width - 2 * Theme.spacingMd
            title: "Collapsed"
            expanded: false
            ThemedLabel { text: "Hidden content"; tone: "default" }
        }
        CollapsibleSection {
            width: parent.width - 2 * Theme.spacingMd
            title: "With switch"
            showSwitch: true
            switchChecked: true
            ThemedLabel { text: "Switchable content"; tone: "default" }
        }
        CollapsibleSection {
            width: parent.width - 2 * Theme.spacingMd
            title: "Not collapsible"
            collapsible: false
            ThemedLabel { text: "Always shown"; tone: "default" }
        }
    }
}
