import QtQuick
import Drift

// The section only appears for a clip carrying a pointer sidecar, so the fixture shows both
// states side by side: the real one bound to the selection, and a forced-visible copy so the
// layout can be checked without a recording to hand.
Row {
    width: 720
    height: 220
    spacing: Theme.spacingLg
    padding: Theme.pagePadding

    Column {
        width: 320
        spacing: Theme.spacingSm
        ThemedLabel { text: qsTr("Bound to the selection"); size: "sm" }
        AutoZoomSection { width: parent.width }
        ThemedLabel {
            width: parent.width
            size: "xs"
            tone: "muted"
            wrapMode: Text.WordWrap
            text: qsTr("Empty unless the selected clip has a pointer sidecar.")
        }
    }

    Column {
        width: 320
        spacing: Theme.spacingSm
        ThemedLabel { text: qsTr("Forced visible"); size: "sm" }
        // Same component with the gate overridden, which is the only way to see it without a
        // real recording selected.
        AutoZoomSection {
            width: parent.width
            visible: true
            height: implicitHeight
        }
    }
}
