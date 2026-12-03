import QtQuick
import QtQuick.Controls
import Drift

Item {
    implicitWidth: 300
    implicitHeight: 320

    readonly property var toolWindow: menu

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    NewTrackMenu {
        id: menu
        parent: Overlay.overlay
        x: 20
        y: 20
    }

    Component.onCompleted: menu.open()
}
