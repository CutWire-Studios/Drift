import QtQuick
import QtQuick.Window
import Drift

// Opened for one clip; a window rather than a dialog so the timeline stays visible, matching
// SegmentationWindow. The body is shared with the Voice Isolation panel.
ToolWindow {
    id: root

    width: 760
    height: 560
    minimumWidth: 560
    minimumHeight: 460
    title: qsTr("Isolate voice")
    color: Theme.c.voiceIsolationWindow.background

    function openFor(track, clip, durationSeconds) {
        view.openFor(track, clip, durationSeconds)
        root.show()
        root.raise()
        root.requestActivate()
    }

    // Backgrounding on Android pauses every transport. This window owns its own audition
    // player, which AndroidLifecycle has no other route to.
    function stopPlayback() {
        view.stopPlayback()
    }

    onClosing: view.release()

    VoiceIsolationView {
        id: view
        anchors.fill: parent
        onCancelRequested: root.close()
        onApplied: root.close()
    }
}
