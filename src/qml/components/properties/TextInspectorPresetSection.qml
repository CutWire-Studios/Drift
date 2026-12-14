import QtQuick
import Drift

CollapsibleSection {
    id: root
    property var inspector
    width: parent.width
    title: qsTr("Preset")
    tooltip: qsTr("A whole text style — font, colour and effect — applied in one tap")
    collapsible: false
    showSeparator: false
    visible: inspector.hasTextStyle

    Text {
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Font, colour and effect in one tap. Save your own to reuse it.")
        color: Theme.c.textInspectorPresetSection.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    TextStylePackPicker {
        width: parent.width
        packId: inspector.textStyle.packId || ""
        modified: inspector.presetStatus.modified === true
        onPackPicked: id => EditorState.applyTextPreset(
                           EditorState.selectedTrack,
                           EditorState.selectedClip,
                           id)
    }

    Row {
        width: parent.width
        spacing: Theme.spacingSm
        visible: inspector.presetStatus.hasOrigin === true
                 && inspector.presetStatus.isUser === true
                 && inspector.presetStatus.modified === true

        ThemedButton {
            width: (parent.width - parent.spacing) / 2
            variant: "primary"
            text: qsTr("Update style…")
            tooltip: qsTr("Save this look and choose which text elements using the style will update")
            onClicked: inspector.openUpdateStyle()
        }
        ThemedButton {
            width: (parent.width - parent.spacing) / 2
            variant: "secondary"
            text: qsTr("Save as new…")
            tooltip: qsTr("Save this text's style as a new reusable preset")
            onClicked: inspector.openSaveStyle()
        }
    }

    ThemedButton {
        width: parent.width
        visible: !(inspector.presetStatus.hasOrigin === true
                   && inspector.presetStatus.isUser === true
                   && inspector.presetStatus.modified === true)
        variant: "secondary"
        glyph: Theme.icons.save
        text: inspector.presetStatus.hasOrigin === true ? qsTr("Save as new…")
                                                        : qsTr("Save style…")
        tooltip: inspector.presetStatus.hasOrigin === true
                 ? qsTr("Save this text's style as a new reusable preset")
                 : qsTr("Save this text's style as a reusable preset")
        onClicked: inspector.openSaveStyle()
    }

    ThemedButton {
        width: parent.width
        visible: inspector.presetStatus.outdated === true
        variant: "secondary"
        text: qsTr("Update to latest")
        onClicked: EditorState.refreshTextStyle(EditorState.selectedTrack, EditorState.selectedClip, false)
    }

    ThemedButton {
        width: parent.width
        visible: inspector.presetStatus.modified === true
        variant: "secondary"
        text: qsTr("Reset to saved style…")
        onClicked: inspector.openResetStyle()
    }

    Row {
        width: parent.width
        spacing: Theme.spacingSm
        visible: inspector.clipKind === "subtitle"

        ThemedButton {
            width: (parent.width - parent.spacing) * 0.6
            variant: "secondary"
            glyph: Theme.icons.captions
            text: qsTr("Apply to all captions")
            tooltip: qsTr("Copy this style to every other caption on this track")
            onClicked: EditorState.applyTextStyleToCaptions(
                           EditorState.selectedTrack, EditorState.selectedClip, "track")
        }
        ThemedButton {
            width: (parent.width - parent.spacing) * 0.4
            variant: "secondary"
            text: qsTr("…every track")
            tooltip: qsTr("Copy this style to every caption in the project")
            onClicked: EditorState.applyTextStyleToCaptions(
                           EditorState.selectedTrack, EditorState.selectedClip, "project")
        }
    }

    ThemedButton {
        visible: inspector.clipKind === "subtitle"
        width: parent.width
        variant: "secondary"
        glyph: Theme.icons.audioLines
        text: qsTr("Generate voiceover")
        enabled: EditorState.tts.available
        tooltip: EditorState.tts.available
                 ? qsTr("Speak every caption with a generated voice")
                 : qsTr("Install the voice model from the add-on manager first")
        onClicked: inspector.openVoiceover()
    }

    Text {
        visible: inspector.clipKind === "subtitle" && !EditorState.tts.available
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Install the AI engine and the voice model from the add-on manager to generate voiceovers.")
        color: Theme.c.textInspectorPresetSection.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }
}
