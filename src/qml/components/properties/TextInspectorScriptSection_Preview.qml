import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 520

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Connections {
        target: mock
        function onReadyChanged() {
            if (mock.ready) {
                EditorState.addTextClip("Make it yours", 1)
                EditorState.setTextScript(EditorState.selectedTrack, EditorState.selectedClip,
                                          EditorState.textScriptPresets()[0].script)
            }
        }
    }

    // Data source for the sections, as in the Properties panel.
    TextInspector {
        id: host
        visible: false
    }

    Flickable {
        anchors.fill: parent
        contentHeight: section.height
        clip: true

        TextInspectorScriptSection {
            id: section
            width: parent.width
            inspector: host
        }
    }
}
