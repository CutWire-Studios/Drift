import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 340

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        Item {
            width: 280
            height: parent.height

            EmptyState {
                glyph: Theme.icons.folder
                title: "No media yet"
                hint: "Import a video, image or audio file to get started."
                actionText: "Import media"
                secondaryText: "Browse samples"
            }
        }

        Item {
            width: 280
            height: parent.height

            EmptyState {
                glyph: Theme.icons.bell
                title: "No notifications yet"
                hint: "Messages about exports and downloads show up here."
            }
        }

        Item {
            width: 280
            height: parent.height

            EmptyState {
                compact: true
                title: "Nothing selected"
                hint: "Select a clip to see its properties."
                actionText: "Select all"
                actionVariant: "ghost"
            }
        }

        Item {
            width: 280
            height: 140

            EmptyState {
                glyph: Theme.icons.spinner
                glyphSpinning: true
                title: "Loading"
                hint: "A short hint that drops out when there is no height."
                actionText: "Cancel"
            }
        }
    }
}
