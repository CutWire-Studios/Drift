import QtQuick
import Drift
// Captions tool page on the phone: the caption style gallery for the selected subtitle clip.
Item {
    id: root

    property var scaffold: null
    property int trackIndex: -1
    property int clipIndex: -1

    CaptionStyleGallery {
        anchors.fill: parent
    }
}
