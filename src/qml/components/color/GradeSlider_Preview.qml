import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: content.implicitHeight

    Column {
        id: content
        width: parent.width
        padding: Theme.spacingMd
        spacing: Theme.spacingMd

        GradeSlider { width: parent.width - 2 * Theme.spacingMd; label: "Exposure"; value: 0 }
        GradeSlider { width: parent.width - 2 * Theme.spacingMd; label: "Contrast"; value: 0.4 }
        GradeSlider { width: parent.width - 2 * Theme.spacingMd; label: "Saturation"; from: 0; to: 2; defaultValue: 1; value: 1.3; bipolar: false; animated: true }
        GradeSlider { width: parent.width - 2 * Theme.spacingMd; label: "Temperature"; value: -0.5; gradient: Theme.c.colorGradeTracks.luma }
    }
}
