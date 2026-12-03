import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 340

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingMd

        QuickSetupChoiceCard {
            width: parent.width
            glyph: Theme.icons.film
            title: "Films"
            detail: "Widescreen projects with colour grading in mind."
        }

        QuickSetupChoiceCard {
            width: parent.width
            selected: true
            glyph: Theme.icons.mic
            title: "Podcasts"
            detail: "Selected state, with a long description that wraps onto a second line and then truncates."
        }

        QuickSetupChoiceCard {
            width: parent.width
            enabled: false
            glyph: Theme.icons.sparkles
            title: "Disabled"
            detail: "Not available."
        }
    }
}
