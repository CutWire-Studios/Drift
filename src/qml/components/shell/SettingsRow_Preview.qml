import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 460

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl

        SettingsRow {
            title: "Autosave"
            description: "Save the project every few minutes."

            ThemedSwitch { checked: true }
        }

        SettingsRow {
            title: "Language"
            description: "Takes effect after a restart."

            ThemedButton { text: "English"; variant: "secondary" }
        }

        SettingsRow {
            title: "Stacked row"
            description: "The control sits full width underneath, for lists and text fields."
            stacked: true

            ThemedTextField {
                width: parent.width
                text: "~/Videos/Drift"
            }
        }

        SettingsRow {
            title: "Matching the search"
            description: "Hidden unless the query matches."
            query: "match"

            ThemedSwitch { }
        }

        SettingsRow {
            title: "Not matching the search"
            query: "zzz"

            ThemedSwitch { }
        }

        SettingsRow {
            title: "Unavailable on this platform"
            available: false

            ThemedSwitch { }
        }
    }
}
