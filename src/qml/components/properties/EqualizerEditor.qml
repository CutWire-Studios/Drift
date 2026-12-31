import QtQuick
import Drift

// The equalizer of one audio effect as a curve to drag, over the clip's own sound while it plays,
// with two one-tap helpers. The model holds the bands, the hit-testing and the edits; this draws
// what it lists and forwards the pointer and keys. The same values are sliders under "More".
//
// A dot: drag for pitch and level, Shift for one of the two, wheel or pinch for how narrow it is,
// double click to put it back. Keys: arrows move, + and - narrow and widen, Page Up and Page Down
// pick a band, Delete puts it back, Esc undoes a drag in progress.
Column {
    id: editor

    property alias track: eq.track
    property alias clip: eq.clip
    property alias effectIndex: eq.effectIndex

    spacing: Theme.spacingSm

    EqCurveModel {
        id: eq
        equalizer: EditorState.equalizer
        listening: view.visible && EditorState.playing
        plot: Qt.rect(view.inset, view.inset, Math.max(1, view.width - view.inset * 2),
                      Math.max(1, view.height - view.inset * 2))
    }

    FocusScope {
        id: view

        // Room for a dot at the very edge of the range.
        readonly property real inset: Theme.spacingMd

        width: parent.width
        height: Math.max(160, Math.min(240, width * 0.55))
        activeFocusOnTab: true

        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Equalizer, %1").arg(eq.bandName)
        Accessible.description: eq.bandValues

        Rectangle {
            anchors.fill: parent
            radius: Theme.c.curveGraph.radius
            color: Theme.c.curveGraph.background
            border.width: view.activeFocus ? Theme.c.curveGraph.borderWidth * 2 : Theme.c.curveGraph.borderWidth
            border.color: view.activeFocus ? Theme.c.curveGraph.curve : Theme.c.curveGraph.border
        }

        EqCurveItem {
            anchors.fill: parent
            model: eq
            gridColor: Qt.alpha(Theme.c.curveGraph.grid, Theme.c.curveGraph.gridOpacity)
            zeroColor: Qt.alpha(Theme.c.curveGraph.gridEmphasis, Theme.c.curveGraph.gridEmphasisOpacity)
            labelColor: Theme.c.curveGraph.label
            curveColor: Theme.c.curveGraph.curve
            fillColor: Qt.alpha(Theme.c.curveGraph.fill, Theme.c.curveGraph.fillOpacity)
            spectrumColor: Qt.alpha(Theme.c.curveGraph.label, 0.25)
            gridWidth: Theme.c.curveGraph.gridWidth
            curveWidth: Theme.c.curveGraph.curveWidth
            font.family: Theme.monoFontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        // The model does the hit-testing, at the reach of each press's device; the knobs only draw.
        Repeater {
            model: eq.dots.length

            delegate: HandleKnob {
                required property int index
                readonly property eqDot dot: eq.dots[index]

                enabled: false
                x: dot.x - width / 2
                y: dot.y - height / 2
                z: dot.selected ? 1 : 0
                visualSize: Theme.touchInput ? 14 : 10
                opacity: dot.off && !dot.selected ? 0.6 : 1
                selected: dot.selected
                highlighted: dot.hot
            }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            cursorShape: eq.hovering ? Qt.PointingHandCursor : Qt.ArrowCursor

            function deviceOf(mouse) {
                return mouse.source !== Qt.MouseEventNotSynthesized ? DragSession.Touch : DragSession.Mouse
            }

            // Away from the dots the press goes on to the page, so a finger there still scrolls.
            onPressed: (mouse) => {
                mouse.accepted = eq.press(Qt.point(mouse.x, mouse.y), deviceOf(mouse))
                if (mouse.accepted)
                    view.forceActiveFocus()
            }
            onPositionChanged: (mouse) => {
                if (pressed)
                    eq.move(Qt.point(mouse.x, mouse.y), mouse.modifiers)
                else
                    eq.hover(Qt.point(mouse.x, mouse.y))
            }
            onReleased: eq.release()
            onCanceled: eq.cancel()
            onExited: eq.clearHover()
            onDoubleClicked: (mouse) => eq.resetAt(Qt.point(mouse.x, mouse.y), deviceOf(mouse))
            onWheel: (wheel) => {
                wheel.accepted = eq.wheel(Qt.point(wheel.x, wheel.y), wheel.angleDelta.y)
            }
        }

        PinchHandler {
            target: null
            acceptedDevices: PointerDevice.TouchScreen
            onActiveChanged: active ? eq.pinchBegin() : eq.pinchEnd()
            onActiveScaleChanged: eq.pinch(activeScale)
        }

        // Before the editor's own shortcuts: Delete here is not "delete the clip".
        Keys.onShortcutOverride: (event) => {
            const mine = [Qt.Key_Delete, Qt.Key_Backspace, Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down,
                          Qt.Key_Plus, Qt.Key_Equal, Qt.Key_Minus, Qt.Key_PageUp, Qt.Key_PageDown]
            if (!(event.modifiers & Qt.ControlModifier) && mine.indexOf(event.key) >= 0)
                event.accepted = true
        }

        Keys.onPressed: (event) => {
            if (event.modifiers & Qt.ControlModifier)
                return
            const coarse = !!(event.modifiers & Qt.ShiftModifier)
            switch (event.key) {
            case Qt.Key_Left:
                eq.nudge(-1, 0, coarse)
                break
            case Qt.Key_Right:
                eq.nudge(1, 0, coarse)
                break
            case Qt.Key_Up:
                eq.nudge(0, 1, coarse)
                break
            case Qt.Key_Down:
                eq.nudge(0, -1, coarse)
                break
            case Qt.Key_Plus:
            case Qt.Key_Equal:
                eq.nudgeFocus(1)
                break
            case Qt.Key_Minus:
                eq.nudgeFocus(-1)
                break
            case Qt.Key_PageUp:
                eq.selectNext(-1)
                break
            case Qt.Key_PageDown:
                eq.selectNext(1)
                break
            case Qt.Key_Delete:
            case Qt.Key_Backspace:
                eq.resetSelected()
                break
            case Qt.Key_Escape:
                if (!eq.dragging)
                    return
                eq.cancel()
                break
            default:
                return
            }
            event.accepted = true
        }
    }

    Item {
        width: parent.width
        height: words.implicitHeight

        FontMetrics {
            id: words
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
            readonly property real implicitHeight: height
        }

        Repeater {
            model: eq.regions.length

            delegate: Text {
                id: word
                required property int index
                readonly property eqRegion region: eq.regions[index]

                // Centred by hand: on a phone a word may be a little wider than its stretch.
                x: region.x + (region.width - width) / 2
                text: region.label
                color: Theme.c.audioEffectsInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs

                HoverHandler {
                    id: wordHover
                }

                ThemedToolTip {
                    visible: wordHover.hovered
                    text: word.region.hint
                }
            }
        }
    }

    Row {
        width: parent.width
        spacing: Theme.spacingMd

        Text {
            id: bandLabel
            text: eq.bandName
            color: Theme.c.propertyKeyframeRow.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }

        Text {
            anchors.baseline: bandLabel.baseline
            width: parent.width - bandLabel.width - parent.spacing
            elide: Text.ElideRight
            text: eq.bandValues
            color: Theme.c.audioEffectsInspector.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }
    }

    Flow {
        width: parent.width
        spacing: Theme.spacingMd

        ThemedButton {
            text: qsTr("Reduce mud")
            enabled: !EditorState.equalizer.busy
            tooltip: qsTr("Listens to the clip and turns its muddy low mids down a little")
            onClicked: EditorState.equalizer.reduceMud(editor.track, editor.clip, editor.effectIndex)
        }

        ThemedButton {
            text: qsTr("Add clarity")
            enabled: !EditorState.equalizer.busy
            tooltip: qsTr("Listens to the clip and turns up the highs that make it clear")
            onClicked: EditorState.equalizer.addClarity(editor.track, editor.clip, editor.effectIndex)
        }
    }

    Text {
        visible: text !== ""
        width: parent.width
        wrapMode: Text.WordWrap
        text: eq.locked ? qsTr("Pause to edit: this value is recorded as keyframes.")
              : EditorState.equalizer.busy ? qsTr("Listening to the clip...")
              : eq.message
        color: Theme.c.audioEffectsInspector.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }
}
