pragma ComponentBehavior: Bound
import QtQuick
import Drift

// A choice of a node that is not a wire: a list, a switch, a number, a text, a font, or a file of the
// scene package.
Column {
    id: root

    required property SceneGraphController controller
    required property string nodeId
    required property sceneOptionView option

    readonly property bool asset: option.kind === "model" || option.kind === "image"

    function send(value) {
        controller.setOption(nodeId, option.id, value)
    }

    function choiceIndex() {
        for (let i = 0; i < option.choices.length; ++i)
            if (option.choices[i].value === option.value)
                return i
        return -1
    }

    function importFile() {
        const filter = option.kind === "model"
                     ? FileDialogs.extensionFilter(qsTr("Models (%1)"), ["glb"])
                     : FileDialogs.extensionFilter(qsTr("Images (%1)"), ["png", "jpg", "jpeg", "webp"])
        const url = FileDialogs.openFile(qsTr("Import file"), [filter])
        if (url.toString().length > 0)
            root.controller.importAsset(root.nodeId, root.option.id, url)
    }

    spacing: Theme.spacingXs
    enabled: controller.editable

    Text {
        width: parent.width
        elide: Text.ElideRight
        text: root.option.label
        color: Theme.c.sceneGraphPanel.foreground
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    ThemedSwitch {
        id: toggle
        visible: root.option.kind === "toggle"
        Accessible.name: root.option.label
        Binding on checked {
            value: !!root.option.value
        }
        onToggled: root.send(checked)
    }

    ThemedComboBox {
        id: combo
        visible: root.option.kind === "choice" || root.asset
        width: parent.width
        model: root.option.choices.map(choice => choice.label)
        Accessible.name: root.option.label
        Binding on currentIndex {
            value: root.choiceIndex()
        }
        onActivated: (i) => root.send(root.option.choices[i].value)
    }

    ThemedButton {
        visible: root.asset
        text: qsTr("Import file")
        glyph: Theme.icons.upload
        onClicked: root.importFile()
    }

    Loader {
        width: parent.width
        active: sourceComponent !== null
        visible: active
        sourceComponent: {
            switch (root.option.kind) {
            case "text": return textControl
            case "font": return fontControl
            case "number": return numberControl
            }
            return null
        }
    }

    Component {
        id: textControl

        ThemedTextArea {
            id: area
            Accessible.name: root.option.label
            Binding on text {
                value: String(root.option.value)
                when: !area.activeFocus
            }
            onEditingFinished: root.send(text)
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                        && (event.modifiers & Qt.ControlModifier)) {
                    root.send(text)
                    event.accepted = true
                }
            }
        }
    }

    Component {
        id: fontControl

        FontPicker {
            family: String(root.option.value)
            onFamilyPicked: (family) => root.send(family)
        }
    }

    Component {
        id: numberControl

        ThemedNumberField {
            from: root.option.min
            to: root.option.max
            step: root.option.step
            decimals: root.option.decimals
            Accessible.name: root.option.label
            Binding on value {
                value: Number(root.option.value)
            }
            onEdited: (v) => root.send(v)
        }
    }
}
