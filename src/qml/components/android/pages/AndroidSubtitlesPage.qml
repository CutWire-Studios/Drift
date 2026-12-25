import QtQuick
import Drift
// Subtitles tab of the properties sheet on the phone tool page. The editor scrolls its own cue
// list; tapping a cue raises the keyboard composer, which AndroidEditor keeps above this page.
Item {
    id: root

    property var scaffold: null
    property int trackIndex: -1
    property int clipIndex: -1

    readonly property clipView clipData: {
        Reactive.dependsOn(EditorState.selectionRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        return EditorState.selectedClipData
    }

    SubtitleEditor {
        anchors.fill: parent
        clipData: root.clipData
        compactEdit: true
        onCueEditRequested: index => ShellBridge.main.editorPage.openCueComposer(index)
    }
}
