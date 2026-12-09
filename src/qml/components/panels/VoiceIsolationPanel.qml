import QtQuick
import Drift

PanelFrame {
    id: root
    SearchAnchor {
        searchId: "voice-isolation-panel"
        title: qsTr("Isolate voice")
        keywords: "voice isolation stem separation vocals backing track"
    }

    // Set by PanelPool. The panel only runs the model while it is on screen.
    property bool shown: false
    property bool voiceIsolationReady: EditorState.voiceIsolation.available()
    property bool runtimeReady: Addons.runtimeAvailable()
    property string loadedKey: ""

    readonly property clipView clipData: EditorState.selectedClipData
    readonly property bool eligible: EditorState.selectedTrack >= 0 && EditorState.selectedClip >= 0
                                     && (clipData.kind === "audio" || clipData.kind === "video")
                                     && clipData.sequenceId === ""
    readonly property bool installed: voiceIsolationReady && runtimeReady

    function keyFor(track, clip) {
        return track + ":" + clip
    }

    function openClip(track, clip, durationSeconds) {
        if (!root.installed)
            return
        root.loadedKey = root.keyFor(track, clip)
        view.openFor(track, clip, durationSeconds)
    }

    function openFor(track, clip, durationSeconds) {
        if (root.loadedKey === root.keyFor(track, clip) && view.busy)
            return
        root.openClip(track, clip, durationSeconds)
    }

    function release() {
        view.release()
        root.loadedKey = ""
    }

    function followSelection() {
        if (!root.shown || view.busy)
            return
        if (!root.installed || !root.eligible) {
            if (root.loadedKey.length > 0)
                root.release()
            return
        }
        const key = root.keyFor(EditorState.selectedTrack, EditorState.selectedClip)
        if (key !== root.loadedKey)
            root.openClip(EditorState.selectedTrack, EditorState.selectedClip, clipData.duration)
    }

    onShownChanged: {
        if (root.shown)
            root.followSelection()
        else
            root.release()
    }
    onInstalledChanged: root.followSelection()
    onClipDataChanged: root.followSelection()

    Connections {
        target: EditorState
        function onSelectionChanged() { root.followSelection() }
    }

    Connections {
        target: view
        function onBusyChanged() { root.followSelection() }
    }

    Connections {
        target: Addons
        function onKindChanged(kind) {
            if (kind === "stem-model")
                root.voiceIsolationReady = EditorState.voiceIsolation.available()
            else if (kind === "onnxruntime")
                root.runtimeReady = Addons.runtimeAvailable()
        }
    }

    AssetsPanelHeader {
        id: header
        width: parent.width
        height: Theme.panelHeaderHeight
        title: qsTr("Voice Isolation")
    }

    VoiceIsolationView {
        id: view
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        visible: root.loadedKey.length > 0
        showCancel: false
        onApplied: {
            root.loadedKey = ""
            root.followSelection()
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.spacingLg
        visible: root.loadedKey.length === 0
        glyph: Theme.icons.info
        title: !root.installed
               ? (root.runtimeReady ? qsTr("Download voice isolation (about 32 MB)")
                                    : qsTr("Install AI engine first"))
               : qsTr("Select an audio or video clip to isolate voice")
        actionText: root.installed ? "" : qsTr("Open Add-ons")
        onActionTriggered: ShellBridge.main.openAddonManager(
            root.runtimeReady ? "stem-model" : "onnxruntime")
    }
}
