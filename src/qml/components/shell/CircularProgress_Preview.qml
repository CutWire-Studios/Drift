import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 96

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingXl

        CircularProgress { value: 0 }
        CircularProgress { value: 0.25 }
        CircularProgress { value: 0.6 }
        CircularProgress { value: 1 }
        CircularProgress { indeterminate: true }
        CircularProgress { value: 0.6; size: 48; strokeWidth: 5 }
    }
}
