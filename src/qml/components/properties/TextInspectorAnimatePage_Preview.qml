import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 700

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready)
                EditorState.addTextClip("Make it yours", 1)
        }
    }

    // Data source for the sections, as in the Properties panel.
    TextInspector {
        id: host
        visible: false
        textTab: "animate"
    }

    Flickable {
        anchors.fill: parent
        contentHeight: section.height
        clip: true

        TextInspectorAnimatePage {
            id: section
            width: parent.width
            inspector: host
        }
    }
}
