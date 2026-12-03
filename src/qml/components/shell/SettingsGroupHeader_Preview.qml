import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 220

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl

        SettingsGroupHeader {
            text: "Startup"
        }

        SettingsRow {
            title: "Reopen last project"

            ThemedSwitch { checked: true }
        }

        SettingsGroupHeader {
            text: "Hidden while searching"
            query: "x"
        }

        SettingsGroupHeader {
            text: "Hidden group"
            available: false
        }

        SettingsGroupHeader {
            text: "Recovery"
        }

        SettingsRow {
            title: "Keep backups"

            ThemedSwitch { }
        }
    }
}
