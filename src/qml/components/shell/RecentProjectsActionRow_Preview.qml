import QtQuick
import QtQuick.Controls.Basic
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 200

    Popup {
        id: host
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd

        RecentProjectsActionRow {
            popup: host
            glyph: Theme.icons.plus
            text: "New project"
            shortcutId: "newProject"
        }

        RecentProjectsActionRow {
            popup: host
            glyph: Theme.icons.folder
            text: "Open…"
            shortcutId: "open"
        }

        RecentProjectsActionRow {
            popup: host
            glyph: Theme.icons.download
            text: "Import / Export"
            hasSubmenu: true
        }

        RecentProjectsActionRow {
            popup: host
            glyph: Theme.icons.x
            text: "Close project"
        }
    }
}
