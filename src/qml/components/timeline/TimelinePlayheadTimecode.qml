import QtQuick
import Drift

// The playhead's exact time, frames included, in a chip on the playhead while it is dragged or the
// ruler scrubbed. Reads the playhead itself, so a snapped position shows the time it snapped to,
// not the pointer's.
Rectangle {
    id: chip

    readonly property int fps: Math.max(1, Math.round(EditorState.projectFile.projectFps()))

    function timecode(seconds) {
        const total = Math.round(Math.max(0, seconds) * fps)
        const pad = (n) => n.toString().padStart(2, "0")
        return pad(Math.floor(total / (fps * 3600))) + ":" + pad(Math.floor(total / (fps * 60)) % 60)
               + ":" + pad(Math.floor(total / fps) % 60) + ":" + pad(total % fps)
    }

    // Centred on the playhead, but never past the timeline's start, where half of it would be cut off.
    x: Math.max(-parent.x, -width / 2 + Theme.playheadLineWidth / 2)
    z: 7
    height: label.implicitHeight + Theme.spacingSm
    width: label.implicitWidth + Theme.spacingLg
    radius: Theme.c.timelinePlayheadTimecode.radius
    color: Theme.c.timelinePlayheadTimecode.background

    Text {
        id: label
        anchors.centerIn: parent
        text: chip.timecode(EditorState.playheadSeconds)
        color: Theme.c.timelinePlayheadTimecode.foreground
        font.family: Theme.monoFontFamily
        font.pixelSize: Theme.fontSizeTiny
    }
}
