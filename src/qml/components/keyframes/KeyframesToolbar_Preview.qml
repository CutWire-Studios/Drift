import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 160

    Column {
        width: parent.width
        spacing: Theme.spacingMd

        KeyframesToolbar {
            width: parent.width
            hasTargets: true
            canClear: true
            canSmooth: true
            canFitSelection: true
        }
        KeyframesToolbar {
            width: parent.width
            mode: "curves"
            normalize: true
            showHandles: true
            hasTargets: true
            allTargetsKeyed: true
            animatedOnly: true
        }
        KeyframesToolbar {
            width: 320
        }
    }
}
