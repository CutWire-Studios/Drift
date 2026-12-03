import QtQuick
import Drift

Item {
    implicitWidth: 1000
    implicitHeight: 160

    QtObject {
        id: stubPanel
        property string timelineTool: ""
        property real zoom: 1
        property real minZoom: 0.1
        property real maxZoom: 10
        function setZoom(z) {
            zoom = z
        }
        function fitZoom() {
            zoom = 1
        }
        function formatTime(seconds) {
            return "00:00:04:12"
        }
        function importMediaDirectlyToTimeline() {
        }
    }

    Column {
        width: parent.width
        spacing: Theme.spacingMd

        TimelineToolbar {
            width: parent.width
            panel: stubPanel
        }
        TimelineToolbar {
            width: 640
            panel: QtObject {
                property string timelineTool: "split"
                property real zoom: 4
                property real minZoom: 0.1
                property real maxZoom: 10
                function setZoom(z) {
                }
                function fitZoom() {
                }
                function formatTime(seconds) {
                    return "00:01:20:03"
                }
                function importMediaDirectlyToTimeline() {
                }
            }
        }
    }
}
