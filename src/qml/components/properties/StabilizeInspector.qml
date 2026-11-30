import QtQuick
import QtQuick.Controls.Basic
import Drift
Item {
    id: root

    property int clipDataRevision: 0
    readonly property var clipData: {
        void clipDataRevision
        return EditorState.selectedClipData
    }
    readonly property bool hasSelection: !!clipData && Object.keys(clipData).length > 0
    readonly property string clipKind: hasSelection ? (clipData.kind || "") : ""
    readonly property bool stabilizing: !!(clipData && clipData.stabilizing)
    readonly property bool stabilized: !!(clipData && clipData.stabilized)
    readonly property bool stale: !!(clipData && clipData.stabilizeStale)
    readonly property bool available: EditorState.stabilize.available
    readonly property string stabilizeMode: (clipData && clipData.stabilizeMode)
                                            ? clipData.stabilizeMode : "bake"
    readonly property bool keyframeMode: root.stabilizeMode === "keyframes"
    readonly property bool appliedAsKeyframes: root.stabilized && !!clipData
                                               && clipData.stabilizeAppliedMode === "keyframes"
    readonly property var modeIds: ["bake", "keyframes"]
    readonly property var modeLabels: [qsTr("Render a new video"), qsTr("Animate with keyframes")]
    readonly property string actionLabel: {
        if (root.stabilized && root.stale)
            return qsTr("Update stabilization")
        if (root.keyframeMode) {
            if (root.stabilized)
                return qsTr("Re-apply keyframes")
            return qsTr("Stabilize with keyframes")
        }
        if (root.stabilized)
            return qsTr("Re-stabilize video")
        return qsTr("Stabilize video")
    }

    readonly property bool phone: Theme.touchInput && Theme.compact
    readonly property real hintSize: phone ? Theme.fontSizeSm : Theme.fontSizeXs

    height: contentCol.height
    implicitHeight: contentCol.height

    function refreshFields() {}

    Connections {
        target: EditorState
        function onSelectionChanged() { root.clipDataRevision++ }
        function onSelectedClipDataChanged() { root.clipDataRevision++ }
        function onTracksChanged() { root.clipDataRevision++ }
    }

    Column {
        id: contentCol
        width: root.width
        spacing: root.phone ? Theme.spacingMd : Theme.spacingXl

        Text {
            visible: !root.phone
            width: parent.width
            wrapMode: Text.WordWrap
            text: root.phone
                  ? (root.keyframeMode ? qsTr("Smooths camera shake with position keyframes. Apply to update the preview.")
                                       : qsTr("Smooths camera shake by rendering a stabilized copy of the clip. Apply to update the preview."))
                  : root.keyframeMode
                  ? qsTr("Smooths camera shake by writing position keyframes. Linear pans stay as two keys far apart; only direction changes get extra keys. Changing smoothness or tripod does not update the preview until you apply.")
                  : qsTr("Smooths camera shake. Drift scans the clip once, then renders a stabilized copy into the media bin and switches the clip to it. Changing smoothness or tripod does not update the preview until you apply.")
            color: Theme.c.stabilizeInspector.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: root.hintSize
            SearchAnchor {
                searchId: "stabilize-stabilize"
                title: qsTr("Stabilize")
                keywords: "shake shaky steady"
            }
        }

        Row {
            width: parent.width
            spacing: Theme.spacingSm
            visible: !root.available

            IconGlyph {
                glyph: Theme.icons.warning
                iconSize: Theme.iconSizeMd
                iconColor: Theme.c.stabilizeInspector.iconWarning
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                width: parent.width - Theme.iconSizeMd - parent.spacing
                wrapMode: Text.WordWrap
                text: qsTr("Stabilization isn't available in this build of Drift (its FFmpeg has no vid.stab).")
                color: Theme.c.stabilizeInspector.warning
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Flow {
            width: parent.width
            spacing: Theme.spacingSm

            Text {
                visible: !root.phone
                text: qsTr("Mode")
                color: Theme.c.stabilizeInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
                font.weight: Font.Medium
            }

            ThemedComboBox {
                width: root.phone ? parent.width - modeInfo.width - parent.spacing : parent.width
                model: root.modeLabels
                enabled: !root.stabilizing && root.available
                currentIndex: Math.max(0, root.modeIds.indexOf(root.stabilizeMode))
                tooltip: qsTr("Render a stabilized copy, or animate the clip with sparse transform keys")
                onActivated: (index) => {
                    EditorState.stabilize.setMode(
                                EditorState.selectedTrack, EditorState.selectedClip,
                                root.modeIds[index])
                }
            }

            AndroidInfoButton {
                id: modeInfo
                hint: (root.keyframeMode ? qsTr("Smooths camera shake with position keyframes. Apply to update the preview.")
                                         : qsTr("Smooths camera shake by rendering a stabilized copy of the clip. Apply to update the preview."))
                      + " " + qsTr("Smoothing is how many frames the smoother looks ahead and behind; higher values hide more shake but crop more.")
                      + " " + qsTr("Tripod mode locks the framing and crops more aggressively.")
            }
        }

        Column {
            width: parent.width
            spacing: Theme.spacingSm

            Text {
                visible: !root.phone
                text: qsTr("Smoothing")
                SearchAnchor {
                    searchId: "stabilize-smoothing"
                    title: qsTr("Smoothing")
                    keywords: "shake steady"
                }
                color: Theme.c.stabilizeInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
                font.weight: Font.Medium
            }

            AndroidSliderRow {
                visible: root.phone
                label: qsTr("Smoothing")
                from: 2
                to: 60
                stepSize: 1
                enabled: !root.stabilizing && root.available
                valueFormatter: function (v) { return String(Math.round(v)) }
                value: (root.clipData && root.clipData.stabilizeSmoothing !== undefined)
                       ? root.clipData.stabilizeSmoothing : 15
                onDragEnded: {
                    if (root.clipData) {
                        EditorState.stabilize.setSmoothing(
                             EditorState.selectedTrack, EditorState.selectedClip, liveValue)
                    }
                }
            }

            ThemedSlider {
                visible: !root.phone
                id: stabilizeSmoothingSlider
                label: qsTr("Smoothing")
                width: parent.width
                from: 2
                to: 60
                stepSize: 1
                enabled: !root.stabilizing && root.available
                valueFormatter: function (v) { return String(Math.round(v)) }
                Binding on value {
                    when: !stabilizeSmoothingSlider.pressed
                    value: (root.clipData && root.clipData.stabilizeSmoothing !== undefined)
                           ? root.clipData.stabilizeSmoothing : 15
                }
                onPressedChanged: {
                    if (!pressed && root.clipData) {
                        EditorState.stabilize.setSmoothing(
                             EditorState.selectedTrack, EditorState.selectedClip, value)
                    }
                }
            }

            Text {
                visible: !root.phone
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("How many frames the smoother looks ahead and behind. Higher values hide more shake but crop the picture more.")
                color: Theme.c.stabilizeInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
            }
        }

        Column {
            width: parent.width
            spacing: Theme.spacingSm

            SearchAnchor {
                searchId: "stabilize-tripod"
                title: qsTr("Tripod mode")
                keywords: "lock still"
                target: stabilizeTripodSwitch
            }
            ThemedSwitch {
                id: stabilizeTripodSwitch
                text: qsTr("Tripod mode")
                checked: root.clipData ? !!root.clipData.stabilizeTripod : false
                enabled: !root.stabilizing && root.available
                onToggled: EditorState.stabilize.setTripod(
                               EditorState.selectedTrack, EditorState.selectedClip, checked)
            }

            Text {
                visible: !root.phone
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("Locks the framing as if the camera were on a tripod. Crops more aggressively than smoothing alone.")
                color: Theme.c.stabilizeInspector.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
            }
        }

        Row {
            width: parent.width
            spacing: Theme.spacingSm
            visible: root.stale && !root.stabilizing

            IconGlyph {
                glyph: Theme.icons.warning
                iconSize: Theme.iconSizeMd
                iconColor: Theme.c.stabilizeInspector.iconWarning
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                width: parent.width - Theme.iconSizeMd - parent.spacing
                wrapMode: Text.WordWrap
                text: root.keyframeMode
                      ? qsTr("Position keys still use the last run. Update to apply these settings.")
                      : qsTr("Preview still uses the last run. Update to apply these settings.")
                color: Theme.c.stabilizeInspector.warning
                font.family: Theme.fontFamily
                font.pixelSize: root.hintSize
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Row {
            width: parent.width
            spacing: 8
            visible: !root.stabilizing

            ThemedButton {
                width: root.phone && !root.appliedAsKeyframes ? parent.width : implicitWidth
                text: root.actionLabel
                enabled: root.available
                variant: (root.stabilized && !root.stale) ? "secondary" : "primary"
                onClicked: EditorState.stabilize.run(
                               EditorState.selectedTrack, EditorState.selectedClip)
            }

            ThemedButton {
                text: qsTr("Remove")
                variant: "ghost"
                // A stabilized video is its own bin item; the original is still there to swap back.
                visible: root.appliedAsKeyframes
                onClicked: EditorState.stabilize.remove(
                               EditorState.selectedTrack, EditorState.selectedClip)
            }
        }

        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            visible: root.stabilizing
            text: (root.clipData && root.clipData.stabilizeStatus)
                  ? root.clipData.stabilizeStatus
                  : qsTr("Stabilizing…")
            color: Theme.c.stabilizeInspector.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: root.hintSize
        }

        ThemedProgressBar {
            visible: root.stabilizing
            width: parent.width
            value: (root.clipData && root.clipData.stabilizeProgress)
                   ? root.clipData.stabilizeProgress : 0
        }

        ThemedButton {
            visible: root.stabilizing
            width: parent.width
            text: qsTr("Cancel")
            variant: "ghost"
            onClicked: EditorState.stabilize.cancel(
                           EditorState.selectedTrack, EditorState.selectedClip)
        }
    }
}
