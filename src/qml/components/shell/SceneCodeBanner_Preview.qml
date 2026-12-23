import QtQuick
import Drift

Item {
    implicitWidth: 900
    implicitHeight: 260

    Column {
        anchors.fill: parent
        spacing: Theme.spacingXl

        SceneCodeBanner {
            sceneCount: 1
            shown: true
        }

        SceneCodeBanner {
            width: 360
            sceneCount: 3
            shown: true
        }
    }
}
