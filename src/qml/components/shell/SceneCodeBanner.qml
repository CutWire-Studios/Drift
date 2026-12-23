import QtQuick
import QtQuick.Layouts
import Drift

// Non-modal: the open project came with 3D scene code this device has not run before. The scenes
// stay blank until the user agrees; after "Not now" the clip's inspector still offers it.
Rectangle {
    id: root

    property int sceneCount: EditorState.projectFile.untrustedSceneCount
    property bool shown: EditorState.projectFile.sceneCodeNoticeVisible

    width: parent ? parent.width : 0
    height: shown ? row.implicitHeight + Theme.spacingMd * 2 : 0
    visible: shown
    color: Theme.panelBackground

    Rectangle {
        width: 3
        height: parent.height
        color: Theme.warning
    }

    GridLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.spacingLg
        anchors.rightMargin: Theme.spacingLg
        columns: root.width < 600 ? 1 : 2
        columnSpacing: Theme.spacingLg
        rowSpacing: Theme.spacingMd

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingLg

            IconGlyph {
                glyph: Theme.icons.warning
                iconSize: Theme.iconSizeMd
                iconColor: Theme.warning
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("%n 3D scene(s) in this project contain code that hasn’t run on this device. Run it only if you trust where the project came from.", "", root.sceneCount)
                color: Theme.panelForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: Theme.spacingMd

            ThemedButton {
                variant: "ghost"
                text: qsTr("Not now")
                onClicked: EditorState.projectFile.dismissSceneCodeNotice()
            }

            ThemedButton {
                variant: "primary"
                text: qsTr("Run scene code")
                onClicked: EditorState.projectFile.acceptSceneCode()
            }
        }
    }
}
