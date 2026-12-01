import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    CurveEditor { width: 260 }
    CurveEditor { width: 260; hueMode: true }
    CurveEditor { width: 260; showTabs: false }
}
