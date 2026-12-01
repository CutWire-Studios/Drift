import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 120

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl

        DebugInfoBenchRow {
            label: "Decode"
            value: "3.42 ms"
        }

        DebugInfoBenchRow {
            label: "Upload"
            value: "0.88 ms"
            emphasis: true
        }

        DebugInfoBenchRow {
            label: "Composite and a very long label that wraps"
            value: "12.10 ms, a long value that needs to wrap onto several lines in the cell"
        }
    }
}
