pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import Drift

// Everything about one node of a scene graph. Takes the node's id and the controller, and nothing
// from the canvas, so a shell without one can show it.
Item {
    id: root

    required property SceneGraphController controller
    property string nodeId: ""

    readonly property sceneNodeInfo info: {
        Reactive.dependsOn(controller.revision)
        return controller.nodeInfo(nodeId)
    }
    readonly property bool hasNode: controller.sceneState === "graph" && info.id.length > 0

    EmptyState {
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.spacing3xl, 280)
        visible: !root.hasNode
        compact: true
        title: root.controller.sceneState === "graph" ? qsTr("Select a node") : qsTr("No graph open")
        hint: root.controller.sceneState === "graph" ? qsTr("Its settings show here.") : ""
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: root.hasNode
        clip: true
        contentWidth: width
        contentHeight: content.height + Theme.spacingMd * 2
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        property int dragLocks: 0
        interactive: dragLocks === 0

        Column {
            id: content
            x: Theme.spacingMd
            y: Theme.spacingMd
            width: flick.width - Theme.spacingMd * 2
            spacing: Theme.spacingMd

            // Recreated per node, so a field never carries one node's half-typed value to the next.
            Repeater {
                model: root.hasNode ? [root.nodeId] : []

                Column {
                    id: body
                    required property string modelData
                    width: content.width
                    spacing: Theme.spacingMd

                    ThemedTextField {
                        id: titleField
                        width: parent.width
                        enabled: root.controller.editable
                        font.family: Theme.fontFamily
                        placeholderText: root.info.typeName
                        Accessible.name: qsTr("Node name")
                        Binding on text {
                            value: root.info.title
                            when: !titleField.activeFocus
                        }
                        onEditingFinished: {
                            if (text !== root.info.title)
                                root.controller.setTitle(body.modelData, text)
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: root.info.description.length > 0
                              ? qsTr("%1: %2").arg(root.info.typeName).arg(root.info.description)
                              : root.info.typeName
                        color: Theme.c.sceneGraphPanel.foregroundMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeXs
                    }

                    Repeater {
                        model: root.info.errors

                        Text {
                            required property string modelData
                            width: body.width
                            wrapMode: Text.Wrap
                            text: modelData
                            color: Theme.c.sceneGraphPanel.error
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSizeXs
                        }
                    }
                    Repeater {
                        model: root.info.warnings

                        Text {
                            required property string modelData
                            width: body.width
                            wrapMode: Text.Wrap
                            text: modelData
                            color: Theme.c.sceneGraphPanel.warning
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontSizeXs
                        }
                    }

                    ScenePresetPicker {
                        width: parent.width
                        visible: root.info.presets.length > 0
                        enabled: root.controller.editable
                        presets: root.info.presets
                        current: root.info.preset
                        onPicked: (value) => root.controller.setOption(body.modelData, "preset", value)
                    }

                    // Counted models keep a control alive while its value changes.
                    Repeater {
                        model: root.info.options.length

                        SceneOptionRow {
                            required property int index
                            width: body.width
                            controller: root.controller
                            nodeId: body.modelData
                            option: root.info.options[index]
                        }
                    }
                    Repeater {
                        model: root.info.inputs.length

                        SceneInputRow {
                            required property int index
                            width: body.width
                            controller: root.controller
                            nodeId: body.modelData
                            input: root.info.inputs[index]
                        }
                    }

                    SceneScriptEditor {
                        width: parent.width
                        visible: root.info.script
                        controller: root.controller
                        nodeId: body.modelData
                        info: root.info
                    }
                }
            }
        }
    }
}
