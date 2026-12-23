pragma ComponentBehavior: Bound
import QtQuick
import Drift

// A choice of a node that is not a wire: a list, a switch, or a file of the scene package.
Column {
    id: root

    required property SceneGraphController controller
    required property string nodeId
    required property sceneOptionView option

    readonly property bool asset: option.kind === "model" || option.kind === "image"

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
        onToggled: root.controller.setOption(root.nodeId, root.option.id, checked)
    }

    ThemedComboBox {
        id: combo
        visible: root.option.kind !== "toggle"
        width: parent.width
        model: root.option.choices.map(choice => choice.label)
        Accessible.name: root.option.label
        Binding on currentIndex {
            value: root.choiceIndex()
        }
        onActivated: (i) => root.controller.setOption(root.nodeId, root.option.id, root.option.choices[i].value)
    }

    ThemedButton {
        visible: root.asset
        text: qsTr("Import file")
        glyph: Theme.icons.upload
        onClicked: root.importFile()
    }
}
