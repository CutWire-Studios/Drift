pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Drift

// The inputs the scene exposes: what a clip of it shows as parameters, in this order.
Item {
    id: root

    required property SceneGraphController controller

    readonly property list<sceneExposedView> entries: {
        Reactive.dependsOn(controller.revision)
        return controller.exposedInputs()
    }
    readonly property bool hasGraph: controller.sceneState === "graph"

    EmptyState {
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.spacing3xl, 280)
        visible: !root.hasGraph || root.entries.length === 0
        compact: true
        title: root.hasGraph ? qsTr("Nothing exposed") : qsTr("No graph open")
        hint: root.hasGraph ? qsTr("Press the diamond on a node's input to make it a setting of the clip.") : ""
    }

    component Caption: Text {
        color: Theme.c.sceneGraphPanel.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: root.hasGraph && root.entries.length > 0
        clip: true
        contentWidth: width
        contentHeight: content.height + Theme.spacingMd * 2
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        Column {
            id: content
            x: Theme.spacingMd
            y: Theme.spacingMd
            width: flick.width - Theme.spacingMd * 2
            spacing: Theme.spacingMd
            enabled: root.controller.editable

            Repeater {
                model: root.entries.length

                Rectangle {
                    id: card
                    required property int index
                    readonly property sceneExposedView entry: root.entries[index]

                    width: content.width
                    height: cardColumn.height + Theme.spacingMd * 2
                    radius: Theme.c.sceneGraphPanel.radius
                    color: Theme.c.sceneGraphPanel.rowBackground

                    Column {
                        id: cardColumn
                        x: Theme.spacingMd
                        y: Theme.spacingMd
                        width: parent.width - Theme.spacingMd * 2
                        spacing: Theme.spacingXs

                        RowLayout {
                            width: parent.width
                            spacing: Theme.spacingXs

                            Caption {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: card.entry.source
                            }
                            IconButton {
                                glyph: Theme.icons.chevronUp
                                buttonSize: Theme.controlHeightSm
                                enabled: card.index > 0
                                tooltip: qsTr("Move up")
                                onClicked: root.controller.moveExposed(card.entry.key, -1)
                            }
                            IconButton {
                                glyph: Theme.icons.chevronDown
                                buttonSize: Theme.controlHeightSm
                                enabled: card.index < root.entries.length - 1
                                tooltip: qsTr("Move down")
                                onClicked: root.controller.moveExposed(card.entry.key, 1)
                            }
                            IconButton {
                                glyph: Theme.icons.trash
                                buttonSize: Theme.controlHeightSm
                                tooltip: qsTr("Stop exposing")
                                onClicked: root.controller.unexpose(card.entry.key)
                            }
                        }

                        Caption { text: qsTr("Label") }
                        ThemedTextField {
                            id: label
                            width: parent.width
                            font.family: Theme.fontFamily
                            Accessible.name: qsTr("Label")
                            Binding on text {
                                value: card.entry.label
                                when: !label.activeFocus
                            }
                            onEditingFinished: {
                                if (text !== card.entry.label)
                                    root.controller.setExposedLabel(card.entry.key, text)
                            }
                        }

                        Caption { text: qsTr("Group") }
                        ThemedTextField {
                            id: group
                            width: parent.width
                            font.family: Theme.fontFamily
                            placeholderText: qsTr("None")
                            Accessible.name: qsTr("Group")
                            Binding on text {
                                value: card.entry.group
                                when: !group.activeFocus
                            }
                            onEditingFinished: {
                                if (text !== card.entry.group)
                                    root.controller.setExposedGroup(card.entry.key, text)
                            }
                        }

                        Row {
                            id: range
                            visible: card.entry.type === "number" || card.entry.type === "vec3"
                            width: parent.width
                            spacing: Theme.spacingXs

                            Column {
                                width: (range.width - range.spacing) / 2
                                Caption { text: qsTr("Minimum") }
                                ThemedNumberField {
                                    width: parent.width
                                    decimals: 2
                                    step: 0.1
                                    Accessible.name: qsTr("Minimum")
                                    Binding on value {
                                        value: card.entry.min
                                    }
                                    onEdited: (v) => root.controller.setExposedRange(card.entry.key, v, card.entry.max)
                                }
                            }
                            Column {
                                width: (range.width - range.spacing) / 2
                                Caption { text: qsTr("Maximum") }
                                ThemedNumberField {
                                    width: parent.width
                                    decimals: 2
                                    step: 0.1
                                    Accessible.name: qsTr("Maximum")
                                    Binding on value {
                                        value: card.entry.max
                                    }
                                    onEdited: (v) => root.controller.setExposedRange(card.entry.key, card.entry.min, v)
                                }
                            }
                        }

                        Caption { text: qsTr("Default") }
                        ThemedNumberField {
                            visible: card.entry.type === "number"
                            width: parent.width
                            decimals: 2
                            step: 0.1
                            Accessible.name: qsTr("Default")
                            Binding on value {
                                value: Number(card.entry.value) || 0
                            }
                            onEdited: (v) => root.controller.setExposedDefault(card.entry.key, v)
                        }
                        Row {
                            id: vectorDefault
                            visible: card.entry.type === "vec3"
                            width: parent.width
                            spacing: Theme.spacingXs

                            Repeater {
                                model: card.entry.type === "vec3" ? 3 : 0

                                ThemedNumberField {
                                    id: axis
                                    required property int index
                                    width: (vectorDefault.width - vectorDefault.spacing * 2) / 3
                                    decimals: 2
                                    step: 0.1
                                    Accessible.name: qsTr("Default")
                                    Binding on value {
                                        value: card.entry.vector[axis.index] ?? 0
                                    }
                                    onEdited: (v) => {
                                        const next = [card.entry.vector[0], card.entry.vector[1], card.entry.vector[2]]
                                        next[axis.index] = v
                                        root.controller.setExposedDefault(card.entry.key, next)
                                    }
                                }
                            }
                        }
                        ColorSwatchField {
                            visible: card.entry.type === "color"
                            hex: card.entry.type === "color" ? String(card.entry.value) : "#ffffffff"
                            onEdited: (h) => root.controller.setExposedDefault(card.entry.key, h)
                        }
                        ThemedSwitch {
                            visible: card.entry.type === "bool"
                            Accessible.name: qsTr("Default")
                            Binding on checked {
                                value: card.entry.type === "bool" && !!card.entry.value
                            }
                            onToggled: root.controller.setExposedDefault(card.entry.key, checked)
                        }
                    }
                }
            }
        }
    }
}
