pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import Drift

// What Drift keeps on this device as a ring and a list, with the button that clears the ticked
// kinds. The numbers and the selection are EditorState.storage's.
Column {
    id: root

    readonly property StorageController storage: EditorState.storage
    readonly property var arcColors: ({
        "thumbnails": Theme.c.storageUsageView.thumbnails,
        "render_cache": Theme.c.storageUsageView.renderCache,
        "reversed": Theme.c.storageUsageView.reversed,
        "other_cache": Theme.c.storageUsageView.otherCache,
        "addons": Theme.c.storageUsageView.addons,
        "unused_projects": Theme.c.storageUsageView.unusedProjects,
        "project_data": Theme.c.storageUsageView.projectData,
        "other_data": Theme.c.storageUsageView.otherData
    })

    spacing: Theme.spacingXl

    function sizeText(bytes) {
        return DownloadFormat.formatBytes(bytes) || qsTr("0 B")
    }

    component Arc: Shape {
        id: arc

        property color strokeColor
        property real thickness: 1
        property real startShare: 0
        property real share: 1

        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: arc.strokeColor
            strokeWidth: arc.thickness
            fillColor: "transparent"
            capStyle: ShapePath.FlatCap

            PathAngleArc {
                centerX: arc.width / 2
                centerY: arc.height / 2
                radiusX: (arc.width - arc.thickness) / 2
                radiusY: (arc.height - arc.thickness) / 2
                startAngle: arc.startShare * 360 - 90
                sweepAngle: arc.share * 360
            }
        }
    }

    Component.onCompleted: root.storage.refresh()

    Item {
        id: ring

        readonly property real thickness: Math.round(width * 0.13)

        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(180, root.width)
        height: width
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Drift uses %1").arg(root.sizeText(root.storage.totalBytes))

        Arc {
            anchors.fill: parent
            thickness: ring.thickness
            strokeColor: Theme.c.storageUsageView.track
        }

        Repeater {
            model: root.storage.categories.length

            Arc {
                required property int index
                readonly property storageCategory category: root.storage.categories[index]

                anchors.fill: parent
                thickness: ring.thickness
                visible: category.bytes > 0
                strokeColor: root.arcColors[category.id]
                startShare: category.startShare
                share: category.share
            }
        }

        Column {
            anchors.centerIn: parent
            width: ring.width - ring.thickness * 2 - Theme.spacingLg
            spacing: Theme.spacingXs

            CircularProgress {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.storage.busy && !root.storage.measured
                indeterminate: true
            }

            Text {
                width: parent.width
                visible: root.storage.measured
                horizontalAlignment: Text.AlignHCenter
                text: root.sizeText(root.storage.totalBytes)
                color: Theme.c.storageUsageView.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBase
                font.weight: Font.DemiBold
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.fontSizeXs
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                visible: text.length > 0
                text: root.storage.clearing ? qsTr("Clearing…")
                                            : (root.storage.busy ? qsTr("Measuring…") : "")
                color: Theme.c.storageUsageView.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
                elide: Text.ElideRight
            }
        }
    }

    Column {
        width: parent.width

        Repeater {
            model: root.storage.categories.length

            Item {
                id: row

                // By index over a fixed count: a list of values as the model would rebuild the rows,
                // and drop their focus, on every tick.
                required property int index
                readonly property storageCategory category: root.storage.categories[index]
                readonly property bool canToggle: category.clearable && !root.storage.busy

                function toggle() {
                    root.storage.setSelected(category.id, !category.selected)
                }

                width: parent.width
                height: Math.max(labels.implicitHeight + Theme.spacingMd * 2,
                                 Theme.touchInput ? Theme.androidMinTouchTarget : 0)

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.c.storageUsageView.rowRadius
                    color: Theme.c.storageUsageView.rowHover
                    visible: rowArea.containsMouse
                }

                MouseArea {
                    id: rowArea
                    anchors.fill: parent
                    enabled: row.canToggle
                    hoverEnabled: true
                    onClicked: row.toggle()
                }

                ThemedCheckBox {
                    id: check
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.category.clearable
                    enabled: row.canToggle
                    Accessible.name: row.category.name
                    onToggled: row.toggle()

                    // A click breaks a plain binding on `checked`.
                    Binding on checked {
                        value: row.category.selected
                    }
                }

                Rectangle {
                    id: swatch
                    x: Theme.iconSizeLg + Theme.spacingXl
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10
                    height: 10
                    radius: 5
                    color: root.arcColors[row.category.id]
                }

                Column {
                    id: labels
                    anchors.left: swatch.right
                    anchors.leftMargin: Theme.spacingLg
                    anchors.right: numbers.left
                    anchors.rightMargin: Theme.spacingLg
                    anchors.verticalCenter: parent.verticalCenter

                    Text {
                        width: parent.width
                        text: row.category.name
                        color: Theme.c.storageUsageView.foreground
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeSm
                        wrapMode: Text.WordWrap
                    }
                    Text {
                        width: parent.width
                        text: row.category.description
                        color: Theme.c.storageUsageView.foregroundMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeXs
                        wrapMode: Text.WordWrap
                    }
                }

                Column {
                    id: numbers
                    anchors.right: parent.right
                    anchors.rightMargin: Theme.spacingMd
                    anchors.verticalCenter: parent.verticalCenter
                    opacity: root.storage.measured ? 1 : 0

                    Text {
                        anchors.right: parent.right
                        text: root.sizeText(row.category.bytes)
                        color: Theme.c.storageUsageView.foreground
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeSm
                    }
                    Text {
                        anchors.right: parent.right
                        text: row.category.percentText
                        color: Theme.c.storageUsageView.foregroundMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeXs
                    }
                }
            }
        }
    }

    ThemedButton {
        width: parent.width
        variant: "destructive"
        text: root.storage.selectedBytes > 0
              ? qsTr("Clear %1").arg(root.sizeText(root.storage.selectedBytes))
              : qsTr("Nothing selected")
        enabled: !root.storage.busy && root.storage.selectedBytes > 0
        onClicked: confirmClear.open()
    }

    Item {
        visible: false

        ThemedDialog {
            id: confirmClear
            title: qsTr("Clear %1?").arg(root.sizeText(root.storage.selectedBytes))
            preferredWidth: Theme.dialogWidthSm
            acceptText: qsTr("Clear")
            acceptVariant: "destructive"
            rejectText: qsTr("Cancel")
            acceptOnReturn: false
            onAccepted: root.storage.clearSelected()

            contentItem: Column {
                width: parent ? parent.width : Theme.dialogWidthSm
                spacing: Theme.spacingLg

                Repeater {
                    model: root.storage.categories.length

                    Column {
                        id: doomed

                        required property int index
                        readonly property storageCategory category: root.storage.categories[index]

                        width: parent.width
                        visible: category.selected

                        ThemedLabel {
                            width: parent.width
                            size: "sm"
                            tone: "default"
                            text: qsTr("%1: %2").arg(doomed.category.name)
                                                .arg(root.sizeText(doomed.category.bytes))
                        }
                        ThemedLabel {
                            width: parent.width
                            visible: text.length > 0
                            text: doomed.category.warning
                        }
                    }
                }
            }
        }
    }
}
