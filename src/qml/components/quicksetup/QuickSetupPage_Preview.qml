import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 600

    QuickSetupPage {
        anchors.fill: parent
        title: "Sample page"
        subtitle: "A subtitle that explains what this step of the setup is for."
        glyph: Theme.icons.sparkles

        Rectangle {
            width: parent.width
            height: 120
            radius: Theme.radiusMd
            color: Theme.c.quickSetupCard.background
            border.width: Theme.c.quickSetupCard.borderWidth
            border.color: Theme.c.quickSetupCard.border
        }
    }
}
