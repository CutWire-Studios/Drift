import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 100

    KeyframeTimeView {
        id: stubTime
        pxPerSecond: 80
        clipStart: 1
        clipDuration: 4
        viewportWidth: 560
    }

    KeyframeTimeView {
        id: zoomed
        pxPerSecond: 600
        clipStart: 0
        clipDuration: 1
        viewportWidth: 560
    }

    Column {
        width: parent.width
        spacing: Theme.spacingMd

        KeyframesRuler {
            width: parent.width
            timeView: stubTime
        }
        KeyframesRuler {
            width: parent.width
            timeView: zoomed
        }
    }
}
