import QtQuick
import Drift

Item {
    id: root
    implicitWidth: 1000
    implicitHeight: 760

    component MockInspector: QtObject {
        id: mock
        property var solid: ({})
        property string solid3dFallbackReason: ""
        readonly property bool hasTextStyle: true
        readonly property var textStyle: ({ "color": "#ffff8800", "solid3d": solid })
        function setTextGroupKey(group, key, value) {
            const next = Object.assign({}, solid)
            if (value === "")
                delete next[key]
            else
                next[key] = value
            solid = next
        }
        function previewTextGroupKey(group, key, value) {
            solid = Object.assign({}, solid, { [key]: value })
        }
    }

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingLg

        TextInspectorSolidSection {
            width: 300
            inspector: MockInspector {}
        }
        TextInspectorSolidSection {
            width: 300
            inspector: MockInspector {
                solid: ({ "enabled": true })
            }
        }
        TextInspectorSolidSection {
            width: 300
            inspector: MockInspector {
                solid: ({ "enabled": true, "depth": 0.8, "bevelProfile": "chamfer", "sideColor": "#ff2244cc",
                          "metallic": 0.7, "lightYaw": -60 })
                solid3dFallbackReason: qsTr("Emoji have no outline to extrude.")
            }
        }
    }
}
