import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: column.implicitHeight + Theme.spacingXl * 2

    QuickSetupDownloads {
        id: dl

        transfers: ({ "sample.downloading": { "fraction": 0.42, "phase": "downloading" } })
    }

    Column {
        id: column

        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingMd

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            entry: ({ id: "sample.installed", name: "Whisper Small", description: "Speech to text", sizeBytes: 480000000, state: "installed", installed: true, error: "" })
        }

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            entry: ({ id: "sample.downloading", name: "Looks Extra", description: "Extra colour looks", sizeBytes: 120000000, state: "downloading", installed: false, error: "" })
        }

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            entry: ({ id: "sample.failed", name: "Stickers", description: "Sticker pack", sizeBytes: 64000000, state: "failed", installed: false, error: "Network unreachable" })
        }

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            optional: true
            checked: true
            entry: ({ id: "sample.optional", name: "Optional addon", description: "Recommended for podcasts", sizeBytes: 250000000, state: "available", installed: false, error: "" })
        }

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            optional: true
            entry: ({ id: "sample.unchecked", name: "Another optional addon", description: "Not selected", sizeBytes: 90000000, state: "available", installed: false, error: "" })
        }

        QuickSetupAddonRow {
            width: parent.width
            downloads: dl
            mobile: true
            entry: ({ id: "sample.mobile", name: "Mobile layout", description: "Queued download", sizeBytes: 32000000, state: "available", installed: false, error: "" })
        }
    }
}
