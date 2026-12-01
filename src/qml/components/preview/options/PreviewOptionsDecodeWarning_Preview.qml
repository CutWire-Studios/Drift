import QtQuick
import Drift

Row {
    implicitWidth: 200
    implicitHeight: 60
    spacing: Theme.spacingLg
    padding: Theme.spacingMd

    PreviewOptionsDecodeWarning {
        mode: ({ warn: true, note: "Decodes on a different graphics card." })
    }
    PreviewOptionsDecodeWarning {
        mode: ({ warn: false, note: "" })
    }
}
