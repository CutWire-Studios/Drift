import QtQuick
import Drift

CollapsibleSection {
    id: root
    property var inspector
    readonly property var solid: inspector.textStyle.solid3d || ({})
    readonly property bool small: Theme.touchInput && Theme.compact
    readonly property var profiles: ["chamfer", "round"]
    width: parent.width
    title: qsTr("3D text")
    tooltip: qsTr("Extrude the letters into a real bevelled solid, lit and shaded in 3D")
    collapsible: false
    showSwitch: true
    switchChecked: solid.enabled === true
    switchTooltip: qsTr("Draw the text as a solid instead of flat")
    onSwitchToggled: on => inspector.setTextGroupKey("solid3d", "enabled", on)
    visible: inspector.hasTextStyle

    SearchAnchor {
        searchId: "text-solid3d"
        title: qsTr("3D text")
        keywords: "extrude solid bevel depth metallic roughness light"
    }

    Text {
        visible: inspector.solid3dFallbackReason.length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Drawn flat: %1").arg(inspector.solid3dFallbackReason)
        color: Theme.c.textInspectorSolidSection.warning
        font.family: Theme.fontFamily
        font.pixelSize: root.small ? Theme.fontSizeSm : Theme.fontSizeXs
    }

    component SolidSlider: Column {
        id: row
        required property var host
        required property string key
        required property string label
        property string tip: ""
        property real from: 0
        property real to: 1
        property real step: 0.01
        property int decimals: 2
        property string unit: ""
        width: parent.width
        spacing: 4

        Row {
            width: parent.width
            Text {
                width: parent.width - valueText.width
                text: row.label
                color: Theme.c.textInspectorSolidSection.foregroundMuted
                font.pixelSize: host.small ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
                HoverHandler { id: rowHover }
                ThemedToolTip {
                    text: row.tip
                    visible: row.tip.length > 0 && rowHover.hovered
                }
            }
            Text {
                id: valueText
                text: Number(slider.value).toFixed(row.decimals) + row.unit
                color: Theme.c.textInspectorSolidSection.foreground
                font.pixelSize: host.small ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.monoFontFamily
            }
        }
        ThemedSlider {
            id: slider
            lockWhilePlaying: true
            width: parent.width
            label: row.label
            from: row.from
            to: row.to
            stepSize: row.step
            valueFormatter: v => Number(v).toFixed(row.decimals) + row.unit
            Binding on value {
                when: !slider.pressed
                value: host.solid[row.key] !== undefined ? Number(host.solid[row.key]) : host.defaults[row.key]
            }
            onMoved: {
                const patch = {}
                patch[row.key] = row.step >= 1 ? Math.round(value) : value
                if (pressed)
                    host.inspector.previewTextStyle({ "solid3d": patch })
                else
                    host.inspector.setTextGroupKey("solid3d", row.key, patch[row.key])
            }
            onPressedChanged: {
                if (pressed)
                    EditorState.beginPreviewDrag(qsTr("Adjust 3D text"))
                else
                    EditorState.commitPreviewDrag()
            }
        }
    }

    component SolidColor: Column {
        id: colorRow
        required property var host
        required property string key
        required property string label
        required property string tip
        readonly property bool isAuto: !host.solid[key]
        width: parent.width
        spacing: 4

        Text {
            text: colorRow.label
            color: Theme.c.textInspectorSolidSection.foregroundMuted
            font.pixelSize: host.small ? Theme.fontSizeSm : Theme.fontSizeXs
            font.family: Theme.fontFamily
        }
        Row {
            width: parent.width
            spacing: Theme.spacingSm

            ColorSwatchField {
                anchors.verticalCenter: parent.verticalCenter
                hex: colorRow.isAuto ? (host.inspector.textStyle.color || "#ffffffff") : host.solid[colorRow.key]
                opacity: colorRow.isAuto ? 0.55 : 1
                tooltip: colorRow.tip
                livePreview: true
                onPreviewed: value => {
                    const patch = {}
                    patch[colorRow.key] = value
                    host.inspector.previewTextStyle({ "solid3d": patch })
                }
                onEdited: value => host.inspector.setTextGroupKey("solid3d", colorRow.key, value)
            }
            ThemedToggleButton {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Auto")
                checked: colorRow.isAuto
                tooltip: qsTr("Derive this colour from the text colour")
                onClicked: host.inspector.setTextGroupKey(
                               "solid3d", colorRow.key,
                               colorRow.isAuto ? (host.inspector.textStyle.color || "#ffffffff") : "")
            }
        }
    }

    readonly property var defaults: ({
        "depth": 0.25, "bevelSize": 0.03, "bevelSegments": 2, "metallic": 0, "roughness": 0.45,
        "lightYaw": 30, "lightPitch": 20, "lightIntensity": 1, "ambient": 0.35
    })

    Column {
        width: parent.width
        spacing: Theme.spacingMd
        visible: root.solid.enabled === true

        SolidSlider {
            host: root
            key: "depth"
            label: qsTr("Depth")
            tip: qsTr("How far the letters extrude, as a share of the font size")
            to: 4
            step: 0.01
        }
        SolidSlider {
            host: root
            key: "bevelSize"
            label: qsTr("Bevel size")
            tip: qsTr("Width of the rounded or cut edge, as a share of the font size")
            to: 2
            step: 0.005
            decimals: 3
        }
        SolidSlider {
            host: root
            key: "bevelSegments"
            label: qsTr("Bevel smoothness")
            tip: qsTr("Segments in a round bevel; 0 reads as a chamfer")
            to: 8
            step: 1
            decimals: 0
        }

        Column {
            width: parent.width
            spacing: 4
            Text {
                text: qsTr("Bevel profile")
                color: Theme.c.textInspectorSolidSection.foregroundMuted
                font.pixelSize: root.small ? Theme.fontSizeSm : Theme.fontSizeXs
                font.family: Theme.fontFamily
            }
            ThemedComboBox {
                width: parent.width
                model: [qsTr("Chamfer"), qsTr("Round")]
                currentIndex: Math.max(0, root.profiles.indexOf(root.solid.bevelProfile || "round"))
                onActivated: root.inspector.setTextGroupKey("solid3d", "bevelProfile", root.profiles[currentIndex])
            }
        }

        SolidColor {
            host: root
            key: "sideColor"
            label: qsTr("Side colour")
            tip: qsTr("Choose side colour")
        }
        SolidColor {
            host: root
            key: "bevelColor"
            label: qsTr("Bevel colour")
            tip: qsTr("Choose bevel colour")
        }

        SolidSlider {
            host: root
            key: "metallic"
            label: qsTr("Metallic")
            tip: qsTr("How much the surface reflects like metal")
        }
        SolidSlider {
            host: root
            key: "roughness"
            label: qsTr("Roughness")
            tip: qsTr("Low is glossy, high is matte")
        }
        SolidSlider {
            host: root
            key: "lightYaw"
            label: qsTr("Light direction")
            tip: qsTr("Which side the light comes from; positive is from the right")
            from: -180
            to: 180
            step: 1
            decimals: 0
            unit: "°"
        }
        SolidSlider {
            host: root
            key: "lightPitch"
            label: qsTr("Light height")
            tip: qsTr("How high the light sits; positive is from above")
            from: -90
            to: 90
            step: 1
            decimals: 0
            unit: "°"
        }
        SolidSlider {
            host: root
            key: "lightIntensity"
            label: qsTr("Light intensity")
            to: 4
        }
        SolidSlider {
            host: root
            key: "ambient"
            label: qsTr("Ambient light")
            tip: qsTr("Base light that reaches every face, including those turned from the key light")
        }
    }
}
