import QtQuick
import Drift

Rectangle {
    implicitWidth: 640
    implicitHeight: 360
    color: Theme.c.previewViewport.background

    GuideLayer {
        anchors.fill: parent
    }

    Component.onCompleted: EditorState.preview.guidesEnabled = true
}
