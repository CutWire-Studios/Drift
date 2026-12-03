import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 300

    FacePropPicker {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        effectIndex: 0
        effectParams: [{ "key": "model", "value": "" }]
    }
}
