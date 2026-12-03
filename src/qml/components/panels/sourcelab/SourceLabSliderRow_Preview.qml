import QtQuick
import Drift

Item {
    implicitWidth: 380
    implicitHeight: 200

    Column {
        anchors.fill: parent
        spacing: Theme.spacingMd

        SourceLabSliderRow {
            width: parent.width
            label: "Amount"
            value: 0.4
            from: 0
            to: 1
            decimals: 2
            step: 0.01
        }

        SourceLabSliderRow {
            width: parent.width
            label: "Gain"
            value: 6
            from: -12
            to: 12
            unit: "dB"
            detents: [0]
        }

        SourceLabSliderRow {
            width: parent.width
            label: "Speed"
            value: 1
            from: 0.1
            to: 10
            unit: "x"
            logScale: true
            detents: [1]
        }
    }
}
