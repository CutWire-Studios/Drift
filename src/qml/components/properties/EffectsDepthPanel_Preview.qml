import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 360

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        EffectsDepthPanel {
            width: parent.width
            canDepth: true
            hasDepth: false
        }
        EffectsDepthPanel {
            width: parent.width
            canDepth: true
            hasDepth: true
        }
        EffectsDepthPanel {
            width: parent.width
            canDepth: false
            cannotText: "Place this layer above a video or image clip."
        }
    }
}
