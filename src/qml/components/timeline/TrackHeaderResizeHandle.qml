import QtQuick
import Drift

// Drag to widen the header column; double-click restores the default. The strip on the edge is a
// HandleKnob, so a mouse grabs its thin reach and a finger its wider one.
Item {
    id: widthHandle
    property bool resizable: false
    // The phone timeline keeps its own width so desktop and phone settings do not fight.
    property bool phone: false
    readonly property var column: parent
    readonly property real defaultWidth: phone ? Theme.androidTrackLabelsWidth : Theme.trackLabelsWidth

    function setWidth(w) {
        if (phone)
            EditorState.preferences.androidTrackLabelsWidth = w
        else
            EditorState.preferences.trackLabelsWidth = w
    }

    visible: resizable
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    // Keep the desktop divider clear of the rightmost header toggle (its hit area ends at width - 4).
    width: phone ? 20 : 4
    z: 50

    HandleKnob {
        id: mouseStrip
        releaseOnCancel: false
        onCanceled: EditorState.drag.cancel()
        x: widthHandle.phone ? widthHandle.width - 3 - width / 2 : 0
        y: 0
        width: widthHandle.phone ? touchHitSize : widthHandle.width
        mouseHitSize: widthHandle.phone ? 14 : width
        height: widthHandle.height
        mouseHitHeight: height
        touchHitHeight: height
        shape: "none"
        // The divider moves with the right edge, so measure from the column's fixed left edge.
        space: widthHandle.column
        cursor: Qt.SplitHCursor

        property real dragStartX: 0
        property real dragStartWidth: 0
        property real lastClickMs: 0

        TimelineCursorRequest {
            kind: "trackResizeH"
            active: mouseStrip.hovered || mouseStrip.active
        }

        onPressed: (point, modifiers, device) => {
            dragStartX = point.x
            dragStartWidth = widthHandle.column.labelsWidth
            EditorState.drag.begin("trackHeaderWidth", device, qsTr("Resize track labels"))
        }
        onMoved: (point, modifiers, device) => {
            const w = Math.round(dragStartWidth + point.x - dragStartX)
            widthHandle.setWidth(w)
            EditorState.drag.update(qsTr("%1 px").arg(Math.round(widthHandle.column.labelsWidth)))
            const scenePoint = widthHandle.column.mapToItem(null, point.x, point.y)
            widthHandle.column.setDragPointer(scenePoint.x, scenePoint.y)
        }
        onReleased: EditorState.drag.commit()
        onClicked: {
            const now = Date.now()
            if (now - lastClickMs > Application.styleHints.mouseDoubleClickInterval) {
                lastClickMs = now
                return
            }
            lastClickMs = 0
            widthHandle.setWidth(widthHandle.defaultWidth)
        }

        Connections {
            target: EditorState.drag
            function onCancelled() {
                if (mouseStrip.active)
                    widthHandle.setWidth(mouseStrip.dragStartWidth)
            }
        }
    }

    Rectangle {
        anchors.right: parent.right
        width: 2
        height: parent.height
        color: Theme.c.trackHeaderResizeHandle.foreground
        opacity: mouseStrip.active || mouseStrip.hovered ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.durationFast; easing.type: Theme.easing }
        }
    }
}
