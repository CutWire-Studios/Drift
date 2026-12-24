import QtQuick
import QtQuick.Controls.Basic
import Drift

// Scene lights of a 3D scene clip on the phone: how it takes the timeline's Light clips and whether it
// throws shadows. The 3D scene has no other page of its own here.
Item {
    id: root

    property var scaffold: null
    property int trackIndex: -1
    property int clipIndex: -1

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: row.height + Theme.pagePadding * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar { }

        SceneLightingRow {
            id: row
            x: Theme.pagePadding
            y: Theme.pagePadding
            width: scroll.width - Theme.pagePadding * 2
        }
    }
}
