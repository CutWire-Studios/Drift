pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Drift

// A Script node's sockets and its Lua. The code applies when the field loses focus or on Ctrl+Enter.
Column {
    id: root

    required property SceneGraphController controller
    required property string nodeId
    required property sceneNodeInfo info

    readonly property var types: controller.scriptSocketTypes()

    function typeIndex(type) {
        for (let i = 0; i < types.length; ++i)
            if (types[i].value === type)
                return i
        return -1
    }

    function applyCode() {
        if (code.text !== info.code)
            controller.setCode(nodeId, code.text)
    }

    spacing: Theme.spacingSm
    enabled: controller.editable

    component Sockets: Column {
        id: sockets
        property bool output: false
        property string heading: ""
        property string addText: ""
        property list<sceneSocketView> entries

        spacing: Theme.spacingXs

        Text {
            text: sockets.heading
            color: Theme.c.sceneGraphPanel.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
        }

        Repeater {
            model: sockets.entries.length

            RowLayout {
                id: socket
                required property int index
                readonly property sceneSocketView entry: sockets.entries[index]
                width: sockets.width
                spacing: Theme.spacingXs

                ThemedTextField {
                    id: name
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Socket name")
                    Binding on text {
                        value: socket.entry.id
                        when: !name.activeFocus
                    }
                    onEditingFinished: {
                        if (text !== socket.entry.id)
                            root.controller.setScriptSocket(root.nodeId, sockets.output, socket.index, text,
                                                            socket.entry.type)
                    }
                }
                ThemedComboBox {
                    Layout.preferredWidth: 120
                    model: root.types.map(t => t.label)
                    Accessible.name: qsTr("Socket type")
                    Binding on currentIndex {
                        value: root.typeIndex(socket.entry.type)
                    }
                    onActivated: (i) => root.controller.setScriptSocket(root.nodeId, sockets.output, socket.index,
                                                                        socket.entry.id, root.types[i].value)
                }
                IconButton {
                    glyph: Theme.icons.trash
                    buttonSize: Theme.controlHeightSm
                    tooltip: qsTr("Remove socket")
                    onClicked: root.controller.removeScriptSocket(root.nodeId, sockets.output, socket.index)
                }
            }
        }

        ThemedButton {
            text: sockets.addText
            glyph: Theme.icons.plus
            onClicked: root.controller.addScriptSocket(root.nodeId, sockets.output)
        }
    }

    Sockets {
        width: parent.width
        heading: qsTr("Inputs")
        addText: qsTr("Add input")
        entries: root.info.scriptInputs
    }
    Sockets {
        width: parent.width
        output: true
        heading: qsTr("Outputs")
        addText: qsTr("Add output")
        entries: root.info.scriptOutputs
    }

    Text {
        text: qsTr("Code (Ctrl+Enter applies)")
        color: Theme.c.sceneGraphPanel.foreground
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    ScrollView {
        width: parent.width
        height: 240
        ScrollBar.vertical: AppScrollBar {
            parent: parent
            anchors.right: parent.right
            height: parent.height
        }

        TextArea {
            id: code
            wrapMode: TextArea.NoWrap
            color: Theme.c.proceduralEditorPanel.foreground
            selectionColor: Theme.c.proceduralEditorPanel.selection
            selectedTextColor: Theme.c.proceduralEditorPanel.selectionForeground
            font.family: Theme.monoFontFamily
            font.pixelSize: Theme.fontSizeSm
            selectByMouse: true
            persistentSelection: true
            Accessible.name: qsTr("Script code")
            background: Rectangle {
                color: Theme.c.sceneGraphPanel.codeBackground
                radius: Theme.c.sceneGraphPanel.radius
            }
            Binding on text {
                value: root.info.code
                when: !code.activeFocus
            }
            onActiveFocusChanged: if (!activeFocus)
                root.applyCode()
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                        && (event.modifiers & Qt.ControlModifier)) {
                    root.applyCode()
                    event.accepted = true
                }
            }
        }
    }

    ProceduralHighlighter {
        textDocument: code.textDocument
        language: "lua"
        keywordColor: Theme.c.proceduralEditorPanel.syntaxKeyword
        typeColor: Theme.c.proceduralEditorPanel.syntaxType
        builtinColor: Theme.c.proceduralEditorPanel.syntaxBuiltin
        stringColor: Theme.c.proceduralEditorPanel.syntaxString
        commentColor: Theme.c.proceduralEditorPanel.syntaxComment
        numberColor: Theme.c.proceduralEditorPanel.syntaxNumber
    }
}
