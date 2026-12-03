import QtQuick
import QtQuick.Window
import Drift

// The page reads recommendedScale from the QuickSetup window that hosts it, so it gets a window of
// its own that provides one, shown through the same toolWindow hook as ToolWindow.
Item {
    id: root

    implicitWidth: 900
    implicitHeight: 700

    readonly property var toolWindow: host

    Window {
        id: host

        readonly property var _host: host
        readonly property string shellPreference: "auto"
        readonly property real recommendedScale: 1.0

        width: root.implicitWidth
        height: root.implicitHeight
        color: Theme.c.quickSetup.background

        QuickSetupScalePage {
            anchors.fill: parent
        }
    }
}
