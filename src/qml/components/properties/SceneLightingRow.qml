import QtQuick
import Drift

// How the selected 3D clip takes the scene's light clips, for the model, 3D text and 3D scene
// inspectors. Hidden on a clip that scene lights cannot reach.
Column {
    id: root

    readonly property string mode: EditorState.selectedClipData.sceneLighting
    readonly property var modes: ["off", "add", "replace"]

    spacing: Theme.spacingXs
    visible: mode !== ""

    ThemedLabel {
        text: qsTr("Scene lights")
        SearchAnchor {
            searchId: "clip-scene-lights"
            title: qsTr("Scene lights on a 3D clip")
            keywords: "light lighting ignore add replace model text scene"
        }
    }

    ThemedComboBox {
        objectName: "sceneLighting"
        width: parent.width
        model: [qsTr("Ignore"), qsTr("Add to own"), qsTr("Instead of own")]
        currentIndex: Math.max(0, root.modes.indexOf(root.mode))
        tooltip: qsTr("What the light clips on the timeline do to this clip: nothing, shine on top of its own lights, or replace them")
        onActivated: EditorState.setClipSceneLighting(EditorState.selectedTrack, EditorState.selectedClip,
                                                      root.modes[currentIndex])
    }
}
