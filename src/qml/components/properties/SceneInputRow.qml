pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Drift

// One input of a node: its wires, or the control for its value, with the diamond that exposes and
// keys it.
Column {
    id: root

    required property SceneGraphController controller
    required property string nodeId
    required property sceneInputView input

    readonly property bool connected: input.sources.length > 0
    readonly property bool exposedAny: input.exposed || input.exposedComponents.length > 0
    readonly property var axes: ["x", "y", "z"]
    // View state only: whether the three scale fields move together.
    property bool linked: false

    Component.onCompleted: linked = input.id === "scale" && input.vector.length === 3
                                    && input.vector[0] === input.vector[1] && input.vector[1] === input.vector[2]

    function send(value, drag) {
        controller.setInputValue(nodeId, input.id, value, drag)
    }

    function toggleExposed(component) {
        const on = component === "" ? input.exposed : input.exposedComponents.includes(component)
        if (on)
            controller.unexposeInput(nodeId, input.id, component)
        else
            controller.exposeInput(nodeId, input.id, component)
    }

    function channels(color) {
        const c = Qt.color(color)
        return [c.r, c.g, c.b, c.a]
    }

    spacing: Theme.spacingXs
    enabled: controller.editable

    RowLayout {
        width: parent.width
        spacing: Theme.spacingXs

        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.input.unit.length > 0 ? qsTr("%1 (%2)").arg(root.input.label).arg(root.input.unit)
                                             : root.input.label
            color: Theme.c.sceneGraphPanel.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        IconButton {
            visible: root.input.type === "vec3" && root.input.id === "scale" && !root.connected
            glyph: root.linked ? Theme.icons.link : Theme.icons.unlink
            buttonSize: Theme.controlHeightSm
            active: root.linked
            tooltip: qsTr("Scale all axes together")
            onClicked: root.linked = !root.linked
        }

        IconButton {
            id: diamond
            visible: root.input.exposable || root.exposedAny
            glyph: root.input.keyed ? Theme.icons.diamondMinus : Theme.icons.diamondPlus
            buttonSize: Theme.controlHeightSm
            active: root.exposedAny
            tooltip: qsTr("Keyframe this input. Right-click or hold for more.")
            onClicked: root.controller.keyframeInput(root.nodeId, root.input.id)
            onPressAndHold: menu.popup(diamond, 0, diamond.height)

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: menu.popup(diamond, 0, diamond.height)
            }
        }
    }

    ThemedContextMenu {
        id: menu

        ThemedMenuItem {
            text: root.input.exposed ? qsTr("Stop exposing") : qsTr("Expose")
            enabled: root.input.exposed || root.input.exposedComponents.length === 0
            onTriggered: root.toggleExposed("")
        }
        ThemedMenuItem {
            text: qsTr("Keyframe this input")
            onTriggered: root.controller.keyframeInput(root.nodeId, root.input.id)
        }
        Repeater {
            model: root.input.type === "vec3" && !root.input.exposed ? root.axes : []

            ThemedMenuItem {
                required property string modelData
                text: root.input.exposedComponents.includes(modelData)
                      ? qsTr("Stop exposing %1").arg(modelData.toUpperCase())
                      : qsTr("Expose %1 only").arg(modelData.toUpperCase())
                onTriggered: root.toggleExposed(modelData)
            }
        }
    }

    Repeater {
        model: root.input.sources

        RowLayout {
            id: source
            required property sceneSourceView modelData
            width: root.width
            spacing: Theme.spacingXs

            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: qsTr("From %1").arg(source.modelData.label)
                color: Theme.c.sceneGraphPanel.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
            IconButton {
                glyph: Theme.icons.unlink
                buttonSize: Theme.controlHeightSm
                tooltip: qsTr("Disconnect")
                onClicked: root.controller.disconnectInput(root.nodeId, source.modelData.port)
            }
        }
    }

    Loader {
        width: parent.width
        active: !root.connected
        visible: active
        sourceComponent: {
            switch (root.input.type) {
            case "number": return numberControl
            case "vec3": return vectorControl
            case "color": return colorControl
            case "bool": return boolControl
            }
            return wireHint
        }
    }

    Component {
        id: wireHint

        Text {
            wrapMode: Text.Wrap
            text: qsTr("Not connected. Takes: %1").arg(root.input.typeLabel)
            color: Theme.c.sceneGraphPanel.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }
    }

    Component {
        id: numberControl

        RowLayout {
            spacing: Theme.spacingSm

            ThemedSlider {
                id: slider
                Layout.fillWidth: true
                visible: root.input.softMax > root.input.softMin
                from: root.input.softMin
                to: root.input.softMax
                stepSize: root.input.step
                label: root.input.label
                valueFormatter: (v) => Number(v).toFixed(root.input.decimals)
                Binding on value {
                    value: Number(root.input.value)
                    when: !slider.pressed
                }
                onMoved: root.send(value, true)
                // A keyed or exposed input writes the clip; one drag stays one undo step there too.
                onPressedChanged: {
                    if (pressed)
                        EditorState.beginEditGroup()
                    else
                        EditorState.endEditGroup(qsTr("Change %1").arg(root.input.label))
                }
            }
            ThemedNumberField {
                id: field
                Layout.preferredWidth: 88
                Layout.fillWidth: !slider.visible
                from: root.input.min
                to: root.input.max
                step: root.input.step
                decimals: root.input.decimals
                Accessible.name: root.input.label
                Binding on value {
                    value: Number(root.input.value)
                }
                onEdited: (v) => root.send(v, false)
            }
        }
    }

    Component {
        id: vectorControl

        Row {
            id: vectorRow
            spacing: Theme.spacingXs

            Repeater {
                model: 3

                ThemedNumberField {
                    id: axis
                    required property int index
                    width: (vectorRow.width - vectorRow.spacing * 2) / 3
                    from: root.input.min
                    to: root.input.max
                    step: root.input.step
                    decimals: root.input.decimals
                    Accessible.name: qsTr("%1 %2").arg(root.input.label).arg(root.axes[index].toUpperCase())
                    Binding on value {
                        value: root.input.vector[axis.index] ?? 0
                    }
                    onEdited: (v) => root.controller.setComponent(root.nodeId, root.input.id, axis.index, v,
                                                                  root.linked)
                }
            }
        }
    }

    Component {
        id: colorControl

        ColorSwatchField {
            hex: String(root.input.value)
            onEdited: (h) => root.send(h, false)
        }
    }

    Component {
        id: boolControl

        ThemedSwitch {
            Accessible.name: root.input.label
            Binding on checked {
                value: !!root.input.value
            }
            onToggled: root.send(checked, false)
        }
    }
}
