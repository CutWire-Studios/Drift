import QtQuick
import Drift

// Named bookmark flag. Only the label handles input; the flag and stem remain decorative so they
// do not block work-area or clip interaction beneath a marker.
Item {
    id: bookmarkDelegate

    required property int index
    required property bookmark modelData
    property Item row
    property var panel
    property real stemHeight: height
    // Its inline name editor is open, which takes the label's place.
    property bool renaming: false

    signal contextMenu(bool atPointer, Item anchor, real ax, real ay,
                       int bookmarkIndex, string label, real seconds, string color)
    signal renameRequested(int bookmarkIndex, string label)

    // The flag's own colour, or the theme's when this bookmark has none.
    readonly property color markerColor: modelData.color && modelData.color.length > 0
                                         ? modelData.color
                                         : Theme.c.timelineBookmarkMarker.foreground

    x: Math.round((bookmarkMouse.dragging ? bookmarkMouse.dragSeconds : modelData.seconds)
                  * panel.pxPerSecond)
    width: 10
    height: parent.height
    z: bookmarkMouse.containsMouse || bookmarkMouse.dragging ? 4 : 3

    // Stem into the ruler so markers read as jump flags, not detached labels.
    Rectangle {
        x: 0
        y: 0
        width: 1
        height: bookmarkDelegate.stemHeight
        color: bookmarkDelegate.markerColor
        opacity: 0.7
    }

    Canvas {
        anchors.fill: parent
        property color fill: bookmarkDelegate.markerColor
        onFillChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = fill
            ctx.beginPath()
            ctx.moveTo(0, 0)
            ctx.lineTo(width, 0)
            ctx.lineTo(width, height - 6)
            ctx.lineTo(6, height - 6)
            ctx.lineTo(0, height)
            ctx.closePath()
            ctx.fill()
        }
    }

    Rectangle {
        id: labelBackground
        x: bookmarkDelegate.width
        height: parent.height - 6
        width: Math.min(180, markerLabel.implicitWidth + 10)
        visible: !bookmarkDelegate.renaming
        color: bookmarkDelegate.markerColor

        Text {
            id: markerLabel
            anchors.fill: parent
            anchors.leftMargin: 5
            anchors.rightMargin: 5
            text: bookmarkDelegate.modelData.label || qsTr("Bookmark")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeTiny
            font.weight: Font.Medium
            color: Theme.c.timelineBookmarkMarker.border
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    ThemedToolTip {
        visible: bookmarkMouse.containsMouse && !bookmarkMouse.dragging
        text: modelData.label + " @ " + panel.formatTime(modelData.seconds)
    }

    MouseArea {
        id: bookmarkMouse
        parent: labelBackground
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        // Stop the seek strip from eating bookmark clicks / drags.
        preventStealing: true

        property bool dragging: false
        property bool didDrag: false
        property bool heldOpen: false
        property real dragSeconds: modelData.seconds
        property real pressRowX: 0
        property real pressSeconds: 0
        property bool pressedByTouch: false

        pressAndHoldInterval: 400
        onPressAndHold: (mouse) => {
            if (!pressedByTouch || didDrag || !(mouse.buttons & Qt.LeftButton))
                return
            heldOpen = true
            bookmarkDelegate.contextMenu(true, bookmarkMouse, mouse.x, mouse.y,
                                         bookmarkDelegate.index, bookmarkDelegate.modelData.label,
                                         bookmarkDelegate.modelData.seconds,
                                         bookmarkDelegate.modelData.color || "")
        }

        onPressed: (mouse) => {
            if (mouse.button !== Qt.LeftButton)
                return
            pressedByTouch = mouse.source !== Qt.MouseEventNotSynthesized
            heldOpen = false
            didDrag = false
            dragging = false
            pressRowX = mapToItem(bookmarkDelegate.row, mouse.x, 0).x
            pressSeconds = modelData.seconds
            dragSeconds = modelData.seconds
        }
        onPositionChanged: (mouse) => {
            if (!pressed || !(mouse.buttons & Qt.LeftButton))
                return
            const globalX = mapToItem(bookmarkDelegate.row, mouse.x, 0).x
            if (!didDrag && Math.abs(globalX - pressRowX) < 3)
                return
            didDrag = true
            dragging = true
            dragSeconds = EditorState.snapTime(Math.max(0, pressSeconds
                + (globalX - pressRowX) / bookmarkDelegate.panel.pxPerSecond))
        }
        onReleased: (mouse) => {
            if (mouse.button === Qt.LeftButton && didDrag) {
                EditorState.updateBookmark(bookmarkDelegate.index, dragSeconds, modelData.label)
            }
            dragging = false
            // Keep didDrag through onClicked (fires after release).
            Qt.callLater(function() { didDrag = false })
        }
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton) {
                bookmarkDelegate.contextMenu(false, bookmarkMouse, mouse.x, mouse.y,
                                             bookmarkDelegate.index, bookmarkDelegate.modelData.label,
                                             bookmarkDelegate.modelData.seconds,
                                             bookmarkDelegate.modelData.color || "")
                return
            }
            if (!didDrag && !heldOpen)
                EditorState.goToBookmark(bookmarkDelegate.index)
        }
        onDoubleClicked: (mouse) => {
            if (mouse.button !== Qt.LeftButton)
                return
            bookmarkDelegate.renameRequested(bookmarkDelegate.index, bookmarkDelegate.modelData.label)
        }
    }
}
