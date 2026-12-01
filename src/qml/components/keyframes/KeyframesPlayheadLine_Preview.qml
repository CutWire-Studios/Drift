import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    KeyframeTimeView {
        id: stubTime
        pxPerSecond: 60
        clipStart: 0
        clipDuration: 5
        viewportWidth: 320
    }

    KeyframesPlayheadLine {
        timeView: stubTime
    }
}
