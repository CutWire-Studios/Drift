import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 420

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacing3xl
        contentWidth: width
        contentHeight: page.height
        clip: true

        SettingsPage {
            id: page
            title: "Example page"

            SettingsGroupHeader {
                text: "First group"
            }

            SettingsRow {
                title: "A switch"
                description: "Short explanation of what it does."

                ThemedSwitch { checked: true }
            }

            SettingsRow {
                title: "A button"

                ThemedButton { text: "Choose"; variant: "secondary" }
            }

            SettingsGroupHeader {
                text: "Second group"
            }

            SettingsRow {
                title: "Another switch"

                ThemedSwitch { }
            }
        }
    }
}
