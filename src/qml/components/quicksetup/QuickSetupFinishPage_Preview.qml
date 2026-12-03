import QtQuick
import QtQuick.Window
import Drift

// The pages read downloads and finish() from the QuickSetup window that hosts them, so they get a
// window of their own that provides those, shown through the same toolWindow hook as ToolWindow.
Item {
    id: root

    implicitWidth: 900
    implicitHeight: 700

    readonly property var toolWindow: host

    Window {
        id: host

        readonly property var _host: host
        readonly property string shellPreference: "auto"
        readonly property var downloads: downloadsModel

        width: root.implicitWidth
        height: root.implicitHeight
        color: Theme.c.quickSetup.background

        function finish(startProject) {}

        QuickSetupDownloads { id: downloadsModel }

        QuickSetupFinishPage {
            anchors.fill: parent
        }
    }
}
