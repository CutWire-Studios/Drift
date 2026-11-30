import QtQuick
import QtQuick.Controls.Basic
import Drift
// One title / lower-third template: a real render of its text and shapes, animated while hovered,
// click or Enter to add it at the playhead.
Column {
    id: root
    required property var modelData
    required property real cardSize
    signal added()
    width: cardSize
    spacing: Theme.spacingSm

    // The renders are asked at twice the card width, rounded so resizing the panel does not
    // request a new set for every pixel.
    readonly property int thumbWidth: Math.max(64, Math.round(cardSize * 2 / 32) * 32)
    readonly property real durationMs: modelData.duration * 1000
    readonly property var hoverFractions: [0.08, 0.16, 0.26, 0.4, 0.55, 0.7, 0.88]
    property int hoverFrame: 0
    property bool hoverWarm: false

    function thumbUrl(fraction) {
        const t = fraction < 0 ? "" : "&t=" + Math.round(root.durationMs * fraction / 50) * 50
        return "image://titletemplate/" + root.modelData.id + "?w=" + root.thumbWidth + t + "&h=" + root.modelData.hash
    }

    function insert() {
        EditorState.addTitleTemplate(root.modelData.id)
        root.added()
    }

    scale: tap.pressed ? 0.97 : (hover.hovered ? 1.02 : 1.0)
    Behavior on scale {
        NumberAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
    }

    Rectangle {
        id: stage
        width: parent.width
        height: Math.round(width * 9 / 16)
        radius: Theme.c.titleTemplateCard.radius
        color: Theme.c.titleTemplateCard.background
        border.width: Theme.c.titleTemplateCard.borderWidth
        border.color: hover.hovered || stage.activeFocus ? Theme.c.titleTemplateCard.borderHover : Theme.c.titleTemplateCard.border
        clip: true
        activeFocusOnTab: true

        Keys.onReturnPressed: root.insert()
        Keys.onEnterPressed: root.insert()

        Behavior on border.color {
            ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
        }

        Image {
            anchors.fill: parent
            source: root.thumbUrl(-1)
            asynchronous: true
            cache: true
            fillMode: Image.PreserveAspectFit
        }

        // Every hover frame is stacked and shown in turn, so a frame still loading does not flash
        // the one before it. Built on the first hover, then kept.
        Repeater {
            model: root.hoverWarm ? root.hoverFractions : []

            delegate: Image {
                required property int index
                required property real modelData
                anchors.fill: parent
                source: root.thumbUrl(modelData)
                asynchronous: true
                cache: true
                fillMode: Image.PreserveAspectFit
                visible: hover.hovered && status === Image.Ready && index === root.hoverFrame
            }
        }

        Timer {
            interval: 420
            repeat: true
            running: hover.hovered
            onTriggered: root.hoverFrame = (root.hoverFrame + 1) % root.hoverFractions.length
        }

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
            onHoveredChanged: {
                if (hovered)
                    root.hoverWarm = true
                root.hoverFrame = 0
            }
        }

        TapHandler {
            id: tap
            acceptedButtons: Qt.LeftButton
            onTapped: root.insert()
        }

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: cardMenu.popup()
        }

        TapHandler {
            acceptedDevices: PointerDevice.TouchScreen
            onLongPressed: cardMenu.popup()
        }

        AssetQuickAddButton {
            z: 5
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 4
            revealed: hover.hovered
            tooltip: qsTr("Add at playhead")
            onClicked: root.insert()
        }

        AssetFavoriteButton {
            z: 5
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 3
            tabId: "titleTemplates"
            itemId: root.modelData.id
        }

        ThemedToolTip {
            text: qsTr("%1 — click to add at the playhead, then type over the text.").arg(root.modelData.label)
            visible: hover.hovered
        }

        ThemedContextMenu {
            id: cardMenu

            property bool favorited: false

            onAboutToShow: favorited = EditorState.isAssetFavorite("titleTemplates", root.modelData.id)

            ThemedMenuItem {
                text: qsTr("Add at playhead")
                icon.name: Theme.icons.plus
                onTriggered: root.insert()
            }
            ThemedMenuItem {
                text: cardMenu.favorited ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                icon.name: Theme.icons.star
                onTriggered: EditorState.toggleAssetFavorite("titleTemplates", root.modelData.id)
            }
            ThemedMenuItem {
                visible: root.modelData.user === true
                text: qsTr("Delete")
                icon.name: Theme.icons.trash
                onTriggered: deleteDialog.open()
            }
        }

        ThemedDialog {
            id: deleteDialog
            title: qsTr("Delete title template")
            acceptText: qsTr("Delete")
            acceptVariant: "destructive"
            preferredWidth: Theme.dialogWidthSm
            acceptOnReturn: false
            onAccepted: EditorState.deleteUserTitleTemplate(root.modelData.id)

            contentItem: Text {
                width: parent ? parent.width : 320
                wrapMode: Text.WordWrap
                text: qsTr("Remove “%1” from your saved templates? Titles already on the timeline are not affected.")
                          .arg(root.modelData.label)
                color: Theme.c.titleTemplateCard.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
        }
    }

    Text {
        width: parent.width
        text: root.modelData.label
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        color: hover.hovered ? Theme.c.titleTemplateCard.foregroundHover : Theme.c.titleTemplateCard.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs

        Behavior on color {
            ColorAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
        }
    }
}
