import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    MediaPill { text: "Proxy" }
    MediaPill { text: "Proxy"; waiting: true }
    MediaPill { text: "Edit-friendly"; accent: Theme.c.mediaPill.editFriendlyBackground; foreground: Theme.c.mediaPill.editFriendlyForeground }
}
