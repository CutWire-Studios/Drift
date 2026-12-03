import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 200

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock

        // Fixed after the clips exist, because the playhead is clamped to the timeline length.
        onReadyChanged: if (ready) EditorState.playheadSeconds = 2.5
    }

    KeyframeTimeView {
        id: wide
        pxPerSecond: 80
        clipStart: 0
        clipDuration: 4
        viewportWidth: 360
    }

    KeyframeTimeView {
        id: zoomed
        pxPerSecond: 40
        clipStart: 0
        clipDuration: 8
        viewportWidth: 360
    }

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        Repeater {
            model: [wide, zoomed]

            Rectangle {
                id: lane

                required property var modelData

                width: parent.width
                height: 80
                color: Theme.c.previewViewport.background
                border.color: Theme.c.previewViewport.border

                KeyframesPlayheadLine {
                    timeView: lane.modelData
                }
            }
        }
    }
}
