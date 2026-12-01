import QtQuick
import Drift

Item {
    implicitWidth: 600
    implicitHeight: 560

    CurveField {
        id: host
        x: 20
        y: 20
        width: 200
        domain: "fade"
        curve: "bezier"
        handles: [0.42, 0, 0.58, 1]
    }

    EasingPickerPopup {
        id: popup
        anchorItem: host
    }

    Component.onCompleted: popup.openForCurve({ "domain": "fade", "allowFunctions": false, "unitRange": true }, host)
}
