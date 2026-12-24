import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    Row {
        anchors.fill: parent

        SceneTemplatesTab {
            width: 360
            height: parent.height
        }

        SceneTemplatesTab {
            width: parent.width - 360
            height: parent.height
            searchText: "zzz"
        }
    }
}
