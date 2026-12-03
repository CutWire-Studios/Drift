import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 200

    Grid {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        columns: 4
        spacing: Theme.spacingMd

        IconButton { glyph: Theme.icons.plus; tooltip: "Add" }
        IconButton { glyph: Theme.icons.plus; tooltip: "Add"; active: true }
        IconButton { glyph: Theme.icons.plus; tooltip: "Add"; enabled: false }
        IconButton { glyph: Theme.icons.plus; tooltip: "Add"; variant: "ghost" }
        IconButton { glyph: Theme.icons.trash; text: "Delete" }
        IconButton { glyph: Theme.icons.trash; text: "Delete"; active: true }
        IconButton { glyph: Theme.icons.trash; text: "Delete"; variant: "ghost" }
        IconButton { glyph: Theme.icons.trash; text: "Delete"; enabled: false }
    }
}
