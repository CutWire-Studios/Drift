import QtQuick
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 760

    readonly property bool previewReady: mock.ready

    // The phone's own controls, as on a device.
    Component.onCompleted: Theme.inputModeOverride = "touch"
    Component.onDestruction: Theme.inputModeOverride = ""

    PreviewMockData {
        id: mock
        light: true
    }

    Connections {
        target: mock
        function onReadyChanged() {
            // A sun, so the shadow area shows beside the shadow switch.
            EditorState.setLightType(EditorState.selectedTrack, EditorState.selectedClip, "directional")
        }
    }

    AndroidLightPage {
        anchors.fill: parent
    }
}
