import QtQuick
import Drift

// Which ears 3D sound is heard through (the project's choice, applied to playback and exports), with
// import, rename and remove for imported ones. The inputs default to the project's state; a preview
// fixture overrides them to show the other states. All state and work are in EditorState.projectFile.
Column {
    id: root

    property var sets: EditorState.projectFile.earsSets
    property string current: EditorState.projectFile.spatialEars
    property bool missing: EditorState.projectFile.spatialEarsMissing
    property bool imported: EditorState.projectFile.spatialEarsImported
    property bool importing: EditorState.projectFile.earsImporting
    property string error: EditorState.projectFile.earsError
    // Ears only matter for headphones; with speakers the picker stays visible but off.
    property bool headphones: EditorState.projectFile.spatialOutput === "headphones"

    width: parent ? parent.width : implicitWidth
    spacing: Theme.spacingMd

    component Note: Text {
        width: root.width
        wrapMode: Text.WordWrap
        color: Theme.c.audioInspector.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
    }

    Text {
        width: root.width
        text: qsTr("Ears")
        color: Theme.touchInput ? Theme.c.audioInspector.foreground : Theme.c.audioInspector.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
    }

    ThemedComboBox {
        id: combo
        width: root.width
        enabled: root.headphones && !root.importing
        model: root.sets
        textRole: "name"
        valueRole: "id"
        currentIndex: {
            Reactive.dependsOn(count)
            return indexOfValue(root.current)
        }
        displayText: root.missing ? qsTr("Standard (ears missing)") : currentText
        tooltip: qsTr("The head the headphones sound is made for")
        onActivated: EditorState.projectFile.setSpatialEars(currentValue)
    }

    Note {
        visible: !root.headphones
        text: qsTr("Ears only change the sound on headphones. Switch Listening on to Headphones to choose them.")
    }

    Note {
        text: qsTr("People hear direction differently. Try each one and keep the one where sounds in front "
                   + "seem to be in front. It applies to the whole project and to exports.")
    }

    Text {
        visible: root.missing
        width: root.width
        wrapMode: Text.WordWrap
        color: Theme.c.audioInspector.warning
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
        text: qsTr("The ears this project uses are not on this computer, so the standard ears play. "
                   + "Import the same file again to bring them back.")
    }

    Row {
        spacing: Theme.spacingSm

        ThemedButton {
            text: root.importing ? qsTr("Importing…") : qsTr("Import ears…")
            glyph: Theme.icons.upload
            enabled: !root.importing
            tooltip: qsTr("Use the head measurements in a SOFA file (.sofa)")
            onClicked: {
                const url = FileDialogs.openFile(qsTr("Import ears"), [qsTr("SOFA files (*.sofa)")])
                if (url && String(url) !== "")
                    EditorState.projectFile.importEars(url, "")
            }
        }

        IconButton {
            visible: root.imported && !root.importing
            glyph: Theme.icons.pencil
            variant: "ghost"
            tooltip: qsTr("Rename these ears")
            onClicked: {
                nameField.text = combo.currentText
                renameDialog.open()
            }
        }

        IconButton {
            visible: root.imported && !root.importing
            glyph: Theme.icons.trash
            variant: "ghost"
            tooltip: qsTr("Remove these ears")
            onClicked: removeDialog.open()
        }
    }

    Text {
        visible: root.error.length > 0
        width: root.width
        wrapMode: Text.WordWrap
        color: Theme.c.audioInspector.error
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
        text: root.error
    }

    ThemedDialog {
        id: renameDialog
        title: qsTr("Rename ears")
        acceptText: qsTr("Rename")
        preferredWidth: Theme.dialogWidthSm
        onAccepted: EditorState.projectFile.renameEars(root.current, nameField.text)
        onOpened: nameField.forceActiveFocus()

        contentItem: ThemedTextField {
            id: nameField
            width: parent ? parent.width : implicitWidth
        }
    }

    ThemedDialog {
        id: removeDialog
        title: qsTr("Remove these ears?")
        acceptText: qsTr("Remove")
        acceptVariant: "destructive"
        preferredWidth: Theme.dialogWidthSm
        onAccepted: EditorState.projectFile.removeEars(root.current)

        contentItem: ThemedLabel {
            text: qsTr("Projects that use them play with the standard ears until you import the file again.")
            wrapMode: Text.WordWrap
        }
    }
}
