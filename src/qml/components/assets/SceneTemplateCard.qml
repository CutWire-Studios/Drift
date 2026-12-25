import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window
import Drift

// One 3D scene of the gallery. Click adds it at the playhead, or replaces the waiting clip's scene.
Column {
    id: root
    required property sceneTemplateView modelData
    required property real cardSize
    signal used()

    width: cardSize
    spacing: Theme.spacingSm
    scale: tap.pressed ? 0.97 : 1.0
    Behavior on scale {
        NumberAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
    }

    Rectangle {
        width: root.cardSize
        height: root.cardSize
        radius: Theme.c.effectTemplateCard.radius
        color: tap.containsMouse ? Theme.c.effectTemplateCard.backgroundHover : Theme.c.effectTemplateCard.background
        border.width: Theme.c.effectTemplateCard.borderWidth
        border.color: Qt.alpha(Theme.c.effectTemplateCard.accent, Theme.c.effectTemplateCard.accentOpacityBorder)
        clip: true

        Behavior on color {
            ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
        }

        Image {
            id: picture
            anchors.fill: parent
            anchors.margins: Theme.c.effectTemplateCard.borderWidth
            source: root.modelData.thumbnail ? EditorState.imageUrl(root.modelData.thumbnail) : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize: Qt.size(Math.ceil(root.cardSize * Screen.devicePixelRatio), Math.ceil(root.cardSize * Screen.devicePixelRatio))
        }

        IconGlyph {
            anchors.centerIn: parent
            visible: picture.status !== Image.Ready
            glyph: Theme.icons.box
            iconSize: Math.round(root.cardSize * 0.34)
            iconColor: Theme.c.effectTemplateCard.foregroundMuted
        }

        Rectangle {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: Theme.spacingXs
            visible: root.modelData.library
            width: Math.min(badge.implicitWidth + Theme.spacingMd, parent.width - Theme.spacingXs * 2)
            height: badge.implicitHeight + Theme.spacingXs
            radius: Theme.c.effectTemplateCard.badgeRadius
            color: Theme.c.effectTemplateCard.scrim

            Text {
                id: badge
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - Theme.spacingXs * 2)
                text: qsTr("Your library")
                color: Theme.c.effectTemplateCard.foregroundOnMedia
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                elide: Text.ElideRight
            }
        }

        MouseArea {
            id: tap
            property bool held: false
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            // A long press shows what the pointer's hover does.
            onPressAndHold: held = true
            onReleased: held = false
            onCanceled: held = false
            onClicked: {
                if (SceneTemplates.use(root.modelData.id))
                    root.used()
            }
        }

        ThemedToolTip {
            text: {
                const lines = [root.modelData.label]
                if (root.modelData.description)
                    lines.push(root.modelData.description)
                if (root.modelData.parameters)
                    lines.push(qsTr("Adjustable: %1").arg(root.modelData.parameters))
                return lines.join("\n")
            }
            visible: tap.held || (tap.containsMouse && !Theme.phone)
        }
    }

    Text {
        width: parent.width
        text: root.modelData.label
        color: Theme.c.effectTemplateCard.foreground
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeCard
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
    }
}
