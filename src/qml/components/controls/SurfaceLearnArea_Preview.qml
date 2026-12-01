import QtQuick
import Drift

Item {
    implicitWidth: 320
    implicitHeight: 120

    Component.onCompleted: EditorState.surfaces.learnMode = true
    Component.onDestruction: EditorState.surfaces.learnMode = false

    Row {
        anchors.centerIn: parent
        spacing: Theme.spacingLg

        ThemedSlider {
            id: slider
            width: 120
            SurfaceLearnArea { targetId: "preview.a"; label: "Slider A" }
        }
        ThemedButton {
            text: "Button"
            SurfaceLearnArea { targetId: "preview.b"; label: "Button B" }
        }
    }
}
