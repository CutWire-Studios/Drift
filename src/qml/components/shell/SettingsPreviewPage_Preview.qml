import QtQuick
import Drift

Item {
    implicitWidth: 760
    implicitHeight: 720

    Component.onCompleted: EditorState.projectFile.setBackground(Object.assign({}, EditorState.projectFile.background,
                                                                              { kind: "blur", blurScalePercent: 175 }))

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacing3xl
        contentWidth: width
        contentHeight: page.height
        clip: true

        SettingsPreviewPage {
            id: page
        }
    }
}
