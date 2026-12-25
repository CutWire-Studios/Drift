import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 480

    Grid {
        anchors.fill: parent
        columns: 2
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        CurveGraphView {
            width: 340
            height: 200
            backend: "cubic"
            onSetupDone: graph.setCubic([0.25, 0.1, 0.25, 1])
        }
        CurveGraphView {
            width: 340
            height: 200
            backend: "cubic"
            unitRange: true
            zoomX: true
            zoomY: true
            onSetupDone: graph.setCubic([0.3, -0.3, 0.7, 1.3])
        }
        CurveGraphView {
            width: 340
            height: 200
            backend: "polyline"
            filled: true
            onSetupDone: graph.setPoints([{ x: 0, y: 0 }, { x: 0.4, y: 0.8 }, { x: 0.7, y: 0.5 }, { x: 1, y: 1 }])
        }
        CurveGraphView {
            width: 340
            height: 200
            backend: "speed"
            onSetupDone: graph.setPoints([
                { x: 0, y: 1, smooth: true, inDx: 0, inDy: 0, outDx: 0.1, outDy: 0 },
                { x: 0.5, y: 4, smooth: true, inDx: -0.1, inDy: 0, outDx: 0.1, outDy: 0 },
                { x: 1, y: 1, smooth: false, inDx: -0.1, inDy: 0, outDx: 0, outDy: 0 }
            ])
        }
        CurveGraphView {
            width: 340
            height: 200
            backend: "samples"
            onSetupDone: graph.setSamples([Qt.point(0, 0), Qt.point(1 / 6, 0.05), Qt.point(2 / 6, 0.2), Qt.point(3 / 6, 0.5),
                                           Qt.point(4 / 6, 0.8), Qt.point(5 / 6, 0.95), Qt.point(1, 1)])
        }
        CurveGraphView {
            width: 340
            height: 200
            backend: "cubic"
            readOnly: true
            onSetupDone: graph.setCubic([0.42, 0, 0.58, 1])
        }
    }
}
