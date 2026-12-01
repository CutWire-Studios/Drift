import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 220

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        CollapsibleSectionHeader {
            title: "Expanded"
            expanded: true
        }
        CollapsibleSectionHeader {
            title: "Collapsed"
            expanded: false
        }
        CollapsibleSectionHeader {
            title: "With switch on"
            collapsible: false
            showSwitch: true
            switchChecked: true
        }
        CollapsibleSectionHeader {
            title: "With switch off"
            collapsible: false
            showSwitch: true
            switchChecked: false
            showSeparator: false
        }
    }
}
