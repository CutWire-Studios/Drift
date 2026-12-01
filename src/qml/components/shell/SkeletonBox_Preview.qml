import QtQuick
import Drift

Item {
    implicitWidth: 420
    implicitHeight: 180

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingXl
        spacing: Theme.spacingMd

        Row {
            spacing: Theme.spacingMd

            SkeletonBox { width: 96; height: 54 }
            SkeletonBox { width: 96; height: 54 }
            SkeletonBox { width: 96; height: 54; animated: false }
        }

        SkeletonBox { width: parent.width; height: 14 }
        SkeletonBox { width: parent.width * 0.6; height: 14 }
        SkeletonBox { width: parent.width; height: 32 }
    }
}
