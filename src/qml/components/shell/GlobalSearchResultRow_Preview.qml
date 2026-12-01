import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 260

    ListView {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: 2
        interactive: false

        model: ListModel {
            ListElement { kind: "action"; label: "Split at playhead"; sub: "Timeline"; hint: ""; shortcut: "S"; available: true; target: "action:split" }
            ListElement { kind: "effect"; label: "Gaussian blur"; sub: "Effects"; hint: "Soften the image"; shortcut: ""; available: true; target: "effect:blur" }
            ListElement { kind: "panel"; label: "Properties"; sub: ""; hint: ""; shortcut: ""; available: true; target: "panel:properties" }
            ListElement { kind: "command"; label: "Needs a selected clip"; sub: "Select a clip first"; hint: ""; shortcut: ""; available: false; target: "action:x" }
        }

        delegate: GlobalSearchResultRow {
            highlightIndex: 1
            kindLabels: ({ action: "Action", effect: "Effect", panel: "Panel", command: "Command" })
        }
    }
}
