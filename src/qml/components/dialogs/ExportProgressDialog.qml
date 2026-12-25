import QtQuick
import QtQuick.Controls.Basic
import Drift

// Shows live progress for a background export. Closable while the export keeps
// running; EditorHeader reopens it via the circular-progress badge next to the
// Export button when it's been dismissed mid-export. Cancel stops the encoder.
ThemedDialog {
    id: root

    property url exportedFile: EditorState.lastLocalExport

    title: !EditorState.exportInProgress ? qsTr("Export")
           : EditorState.exportAudioOnly ? qsTr("Exporting audio") : qsTr("Exporting video")
    preferredWidth: Theme.dialogWidthSm
    // Cancel export is the primary destructive action while busy; Close dismisses
    // the dialog without stopping the job (badge in the header reopens it).
    showAccept: EditorState.exportInProgress
    acceptText: qsTr("Cancel export")
    acceptVariant: "destructive"
    acceptOnReturn: false
    rejectText: qsTr("Close")
    rejectVariant: "secondary"

    function openDialog() {
        open()
    }

    onAccepted: {
        if (EditorState.exportInProgress)
            EditorState.cancelExport()
    }

    contentItem: Column {
        spacing: Theme.spacing2xl
        width: parent ? parent.width : 308

        LabelledProgressRing {
            width: parent.width
            value: EditorState.exportProgress
            indeterminate: EditorState.exportInProgress && EditorState.exportProgress <= 0
        }

        ThemedLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            size: "sm"
            wrapMode: Text.WordWrap
            text: !EditorState.exportInProgress ? qsTr("Export finished.")
                  : EditorState.exportAudioOnly
                  ? qsTr("Rendering your audio. Close to keep editing, or cancel to stop.")
                  : qsTr("Rendering your video. Close to keep editing, or cancel to stop.")
        }

        // Desktop: the finished file is on disk, so open it or show it where it landed.
        Row {
            width: parent.width
            spacing: Theme.spacingSm
            visible: !EditorState.exportInProgress && root.exportedFile.toString().length > 0

            ThemedButton {
                width: (parent.width - parent.spacing) / 2
                variant: "secondary"
                glyph: Theme.icons.play
                text: qsTr("Open file")
                onClicked: EditorState.viewFile(root.exportedFile.toString())
            }

            ThemedButton {
                width: (parent.width - parent.spacing) / 2
                variant: "secondary"
                glyph: Theme.icons.folder
                text: qsTr("Open folder")
                onClicked: EditorState.revealExport(root.exportedFile)
            }
        }

        // The finished state used to be that sentence and nothing else — the file was on the
        // device and every way to it was outside the app. Both actions publish to the gallery
        // first, which is a second full copy of the video and the reason it is not done as part
        // of the export.
        //
        // Bound to canShareExport rather than to "the export ended": the publish runs on a
        // worker, so it is false again for as long as either button's copy is in flight, and
        // that is exactly when neither should be pressable.
        Row {
            width: parent.width
            spacing: Theme.androidTouchGap
            visible: !EditorState.exportInProgress && EditorState.canShareExport

            ThemedButton {
                width: (parent.width - parent.spacing) / 2
                height: Theme.androidRowHeight
                variant: "secondary"
                glyph: Theme.icons.play
                text: qsTr("Play")
                onClicked: EditorState.playLastExport()
            }

            ThemedButton {
                width: (parent.width - parent.spacing) / 2
                height: Theme.androidRowHeight
                variant: "primary"
                glyph: Theme.icons.upload
                text: qsTr("Share")
                onClicked: EditorState.shareLastExport()
            }
        }
    }
}
