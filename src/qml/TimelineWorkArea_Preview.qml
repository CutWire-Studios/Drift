import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640
    Component.onCompleted: {
        EditorState.addTextClip("Work area preview", 0)
        EditorState.setWorkArea(1, 4)
    }

    // The ruler, both grips and the context menu share timeline geometry and input.
    TimelinePanel {
        anchors.fill: parent
    }
}
