import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 120
    readonly property alias toolWindow: editor
    readonly property bool previewReady: editor.opened

    TimelineMarkerNameEditor {
        id: editor
        anchors.centerIn: parent
        markerColor: Theme.c.timelineBookmarkMarker.foreground
        labelColor: Theme.c.timelineBookmarkMarker.border
        labelFontFamily: Theme.fontFamily
        labelFontSize: Theme.fontSizeSm
        Component.onCompleted: edit(0, "marker 1")
    }
}
