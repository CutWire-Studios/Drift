import QtQuick
import Drift

Item {
    implicitWidth: 520
    implicitHeight: 200

    Rectangle {
        anchors.fill: parent
        color: Theme.c.previewViewport.background
    }

    PathPointBar {
        session: EditorState.masking.pathEdit
        anchorPoint: Qt.point(260, 160)
        open: true
    }
}
