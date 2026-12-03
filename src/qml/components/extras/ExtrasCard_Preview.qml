import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 620

    ExtrasStore {
        id: mockStore

        visible: false
        transfers: ({ "downloading": { "fraction": 0.4, "phase": "Downloading" } })
        selection: ({ "available": true })
    }

    Flow {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingXl

        Repeater {
            model: [
                { id: "available", name: "Whisper Small", tagline: "Speech to text, selected", icon: "mic", accent: "#3b82f6", state: "available", downloadSize: 480000000 },
                { id: "installed", name: "Looks Extra", tagline: "Installed from the store", icon: "palette", state: "installed" },
                { id: "custom", name: "My custom effect", description: "Imported from a file", icon: "wand", state: "installed", custom: true },
                { id: "downloading", name: "Stickers", tagline: "Downloading right now", icon: "smile", state: "downloading" },
                { id: "update", name: "Fonts", tagline: "A new version is available", icon: "type", state: "update-available", downloadSize: 32000000 },
                { id: "failed", name: "Denoise", tagline: "The download failed", icon: "audio", state: "failed" },
                { id: "queued", name: "Queued addon", tagline: "Waiting for a free slot", state: "queued" },
                { id: "newer", name: "Needs newer app", tagline: "Requires a newer Drift", state: "needs-newer-app", minAppVersion: "9.9.9" }
            ]

            ExtrasCard {
                required property var modelData

                width: 300
                store: mockStore
                row: modelData
            }
        }
    }
}
