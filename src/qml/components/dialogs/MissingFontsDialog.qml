import QtQuick
import QtQuick.Controls.Basic
import Drift

// Details for the "fonts missing" toast shown after opening a project. The project is already
// loaded; text in these families renders with a fallback face until the fonts are installed.
ThemedDialog {
    id: root

    // family / clips, from ProjectFileController.missingFonts.
    property var fonts: []

    title: qsTr("Missing fonts")
    acceptText: qsTr("OK")
    showReject: false
    preferredWidth: Theme.dialogWidthMd

    function openFor(list) {
        fonts = list
        open()
    }

    contentItem: Column {
        spacing: Theme.spacingLg
        width: parent ? parent.width : 400

        ThemedLabel {
            width: parent.width
            size: "sm"
            text: qsTr("This project uses fonts that are not installed on this device. They show in a "
                       + "fallback font until you install them or import them from the font picker.")
        }

        Repeater {
            model: root.fonts

            Column {
                id: entry
                required property var modelData
                width: parent.width
                spacing: Theme.spacingXs

                ThemedLabel {
                    width: parent.width
                    text: entry.modelData.family
                    tone: "default"
                    size: "sm"
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }

                ThemedLabel {
                    width: parent.width
                    text: qsTr("Used by %1").arg(entry.modelData.clips.join(", "))
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
        }
    }
}
