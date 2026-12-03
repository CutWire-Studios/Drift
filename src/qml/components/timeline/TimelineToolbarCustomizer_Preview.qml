import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 520

    TimelineToolbarCustomizer {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        listMaxHeight: 380
    }
}
