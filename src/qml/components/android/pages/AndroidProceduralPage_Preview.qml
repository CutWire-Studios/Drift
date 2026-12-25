import QtQuick
import Drift

// At the narrowest width a phone gives it.
Item {
    implicitWidth: 360
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    Component.onCompleted: Theme.inputModeOverride = "touch"
    Component.onDestruction: Theme.inputModeOverride = ""

    PreviewMockData {
        id: mock
        procedural: true
    }

    AndroidProceduralPage {
        anchors.fill: parent
    }
}
