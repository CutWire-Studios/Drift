import QtQuick
import QtQuick.Controls.Basic

// A small editor anchored to the marker lane, rather than a modal rename dialog.
Popup {
    id: root
    property int bookmarkIndex: -1
    property string initialLabel: ""
    property bool cancelled: false
    property color markerColor: palette.highlight
    property color labelColor: palette.highlightedText
    property string labelFontFamily: font.family
    property int labelFontSize: 12
    signal nameAccepted(int index, string label)

    padding: 2
    width: Math.max(140, Math.min(320, nameField.contentWidth + 20))
    height: 28
    focus: true
    closePolicy: Popup.CloseOnPressOutside
    background: Rectangle { color: root.markerColor }
    contentItem: TextField {
        id: nameField
        objectName: "markerNameField"
        color: root.labelColor
        selectionColor: root.labelColor
        selectedTextColor: root.markerColor
        font.family: root.labelFontFamily
        font.pixelSize: root.labelFontSize
        selectByMouse: true
        padding: 3
        background: Rectangle { color: "transparent" }
        Accessible.name: qsTr("Marker name")
        onAccepted: root.close()
        Keys.onEscapePressed: event => {
            root.cancelled = true
            root.close()
            event.accepted = true
        }
    }
    function edit(index, label) {
        bookmarkIndex = index
        initialLabel = label
        cancelled = false
        nameField.text = label
        open()
    }
    onOpened: {
        nameField.forceActiveFocus()
        nameField.selectAll()
    }
    onClosed: {
        if (!cancelled)
            nameAccepted(bookmarkIndex, nameField.text.trim() || initialLabel)
    }
}
