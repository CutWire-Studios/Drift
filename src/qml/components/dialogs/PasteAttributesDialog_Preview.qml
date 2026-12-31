import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    PasteAttributesDialog {
        id: dlg
        clipAttrs: ({
            hasClip: true, clipName: "sunset-waves", targetClipCount: 3,
            hasTransform: true, hasSpeed: true, speed: 1.5, reverse: true, hasSpeedCurve: false,
            isAudioOrVideo: true, hasSpatial: true, hasEffects: true, effectCount: 2,
            hasAudioEffects: true, audioEffectCount: 1, hasTransitions: true, transitionCount: 2
        })
        pasteSpeed: true
        pasteSpatial: true
        pasteAudioEffects: true
    }
}
