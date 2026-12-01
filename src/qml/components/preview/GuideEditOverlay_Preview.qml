import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 540

    readonly property bool previewReady: mock.ready

    PreviewMockData { id: mock }

    PreviewViewport {
        id: vp
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        toolHost.forcedTool: "guideEdit"
        toolHost.tools: ({ guideEdit: tool })
    }

    Component {
        id: tool
        GuideEditOverlay {
            previewCanvas: vp.canvas
        }
    }

    Component.onCompleted: {
        const id = EditorState.createGuideSet("Preview set")
        EditorState.addGuideItem(id, "v")
        EditorState.addGuideItem(id, "h")
        EditorState.addGuideItem(id, "rect")
        EditorState.setGuideSetActive(id, true)
        EditorState.preview.guideEditSetId = id
        EditorState.preview.guidesEnabled = true
    }
}
