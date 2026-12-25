import QtQuick
import Drift

ThemedDialog {
    id: root

    property agentImageView entry

    title: qsTr("Agent image")
    preferredWidth: 1280
    showAccept: false
    rejectText: qsTr("Close")

    function show(entryId) {
        root.entry = EditorState.mcp.imageLog.entry(entryId)
        root.open()
    }

    contentItem: ImageViewer {
        implicitHeight: Math.min(820, root.availableContentHeight)
        source: root.entry.url
        imageWidth: root.entry.imageWidth
        imageHeight: root.entry.imageHeight
        path: root.entry.path
        heading: root.entry.tool
        details: root.entry.args
        seekSeconds: root.entry.rangeStart
        saveName: root.entry.tool !== "" ? root.entry.tool : "image"
    }
}
