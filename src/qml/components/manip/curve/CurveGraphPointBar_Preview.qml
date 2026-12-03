import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 280

    Column {
        anchors.fill: parent
        spacing: Theme.spacingLg
        padding: Theme.spacingMd

        Repeater {
            model: ["cubic", "polyline", "speed"]

            Item {
                id: cell
                required property string modelData
                width: 520
                height: 80

                CurveGraphModel {
                    id: curve
                }

                Component.onCompleted: {
                    if (modelData === "cubic")
                        curve.setupCubic(false)
                    else if (modelData === "polyline")
                        curve.setupPolyline()
                    else
                        curve.setupSpeed(0.1, 100)
                }

                CurveGraphPointBar {
                    anchors.centerIn: parent
                    graph: curve
                    backendName: cell.modelData
                }
            }
        }
    }
}
