pragma ComponentBehavior: Bound
import QtQuick
import Drift

// What the open scene wants the user to know or decide before going on.
Column {
    id: root

    component Banner: Rectangle {
        id: banner
        property string message: ""
        default property alias actions: actionFlow.data

        width: parent ? parent.width : 0
        height: visible ? bannerColumn.height + Theme.spacingMd * 2 : 0
        color: Theme.c.sceneGraphPanel.bannerBackground

        Column {
            id: bannerColumn
            x: Theme.spacingMd
            y: Theme.spacingMd
            width: parent.width - Theme.spacingMd * 2
            spacing: Theme.spacingSm

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: banner.message
                color: Theme.c.sceneGraphPanel.bannerForeground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
            }
            Flow {
                id: actionFlow
                width: parent.width
                spacing: Theme.spacingXs
            }
        }
    }

    Banner {
        visible: SceneGraph.confirmText.length > 0
        message: SceneGraph.confirmText

        ThemedButton {
            text: SceneGraph.confirmAction
            variant: "destructive"
            onClicked: SceneGraph.confirm()
        }
        ThemedButton {
            text: qsTr("Cancel")
            onClicked: SceneGraph.cancelConfirm()
        }
    }

    Banner {
        visible: SceneGraph.sceneState === "changed"
        message: qsTr("This script was changed outside the graph.")

        ThemedButton {
            text: qsTr("Convert to script")
            onClicked: SceneGraph.askConvert(SceneGraph.packageId)
        }
        ThemedButton {
            text: qsTr("Restore from graph")
            onClicked: SceneGraph.askRestore()
        }
    }

    Banner {
        visible: SceneGraph.sceneState === "unreadable"
        message: qsTr("The node graph cannot be read: %1").arg(SceneGraph.problem)

        ThemedButton {
            text: qsTr("Convert to script")
            onClicked: SceneGraph.askConvert(SceneGraph.packageId)
        }
    }

    Banner {
        visible: SceneGraph.sceneState === "newer"
        message: qsTr("This scene was made with a newer Drift. Update Drift to edit its graph.")
    }

    Banner {
        visible: SceneGraph.sceneState === "graph" && !SceneGraph.codeAllowed
        message: qsTr("This 3D scene contains code that hasn’t run on this device. Run it only if you trust where the project came from. Until then the graph can only be looked at.")

        ThemedButton {
            text: qsTr("Run scene code")
            tooltip: qsTr("Allows the code of every 3D scene in this project")
            onClicked: EditorState.projectFile.acceptSceneCode()
        }
    }

    Banner {
        visible: SceneGraph.projectCopy
        message: qsTr("Editing this project's copy. The one in your library is unchanged.")
    }
}
