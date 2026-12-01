import QtQuick
import Drift

Item {
    implicitWidth: 280
    implicitHeight: 140

    Column {
        FontPickerFamilyRow {
            rowWidth: 280
            name: "Inter"
            previewFamily: ""
            removable: false
            selectedFamily: "Inter"
        }
        FontPickerFamilyRow {
            rowWidth: 280
            name: "Courier New"
            previewFamily: "Courier New"
            removable: false
        }
        FontPickerFamilyRow {
            rowWidth: 280
            name: "My imported font"
            previewFamily: ""
            removable: true
        }
    }
}
