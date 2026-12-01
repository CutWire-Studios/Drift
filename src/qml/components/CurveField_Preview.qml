import QtQuick
import Drift

Column {
    implicitWidth: 260
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    CurveField { width: 200; domain: "fade"; curve: "linear" }
    CurveField { width: 200; domain: "fade"; curve: "bezier"; handles: [0.42, 0, 0.58, 1] }
    CurveField { width: 200; domain: "fade"; curve: "smooth" }
    CurveField { width: 200; domain: "text"; curve: "cubic-bezier(0.25,0.1,0.25,1)" }
}
