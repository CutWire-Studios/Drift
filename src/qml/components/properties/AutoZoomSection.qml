import QtQuick
import Drift

// Offers the push-in that follows what the pointer did, for clips Drift recorded itself.
//
// Lives in the transform inspector because that is what it writes: ordinary position and scale
// keyframes, which the user can then retime or delete in the graph like any others.
Column {
    id: autoZoomSection

    property int clipDataRevision: 0

    // Only clips carrying the pointer sidecar Drift recorded beside them can do this, so the
    // section is absent rather than disabled for every other clip — there is nothing the user
    // could do here to make it apply.
    readonly property bool hasInputLog: {
        void clipDataRevision
        const data = EditorState.selectedClipData
        return !!data && data.hasInputLog === true
    }

    visible: autoZoomSection.hasInputLog
    height: visible ? implicitHeight : 0
    width: parent.width
    spacing: Theme.spacingSm

    ThemedLabel {
        width: parent.width
        size: "xs"
        tone: "muted"
        wrapMode: Text.WordWrap
        text: qsTr("This recording knows where the pointer went. Zooming to it makes a full screen readable.")
    }

    ThemedButton {
        width: parent.width
        text: qsTr("Zoom to clicks")
        variant: "secondary"
        onClicked: {
            const written = EditorState.capture.applyAutoZoom(EditorState.selectedTrack,
                                                              EditorState.selectedClip, 1.6)
            if (written > 0)
                Toasts.success(qsTr("Added %n zoom keyframe(s). Shape them in the keyframe graph.", "", written))
        }
    }
}
