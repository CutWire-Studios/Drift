import QtQuick
import Drift

// The "3D Sound" part of the audio inspector: switch on, place the clip around the listener, and
// below it the project's listening mode and room. Off, it is one switch. All state lives in
// EditorState.selectedClipSpatial and EditorState.projectFile; this only shows and forwards.
Column {
    id: root

    readonly property spatialClipView spatial: EditorState.selectedClipSpatial
    readonly property bool roomChosen: EditorState.projectFile.spatialRoom !== "none"
    readonly property var rooms: [
        { "value": "none", "text": qsTr("None") },
        { "value": "smallRoom", "text": qsTr("Small room") },
        { "value": "livingRoom", "text": qsTr("Living room") },
        { "value": "studio", "text": qsTr("Studio") },
        { "value": "hall", "text": qsTr("Hall") },
        { "value": "cathedral", "text": qsTr("Cathedral") },
        { "value": "outdoors", "text": qsTr("Outdoors") }
    ]

    visible: spatial.available
    width: parent ? parent.width : implicitWidth
    spacing: Theme.phone ? Theme.spacingMd : Theme.spacingLg

    component SubHeading: Text {
        width: parent ? parent.width : implicitWidth
        color: Theme.touchInput ? Theme.c.audioInspector.foreground : Theme.c.audioInspector.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
        font.weight: Theme.touchInput ? Font.Medium : Font.Normal
    }

    component Note: Text {
        width: parent ? parent.width : implicitWidth
        wrapMode: Text.WordWrap
        color: Theme.c.audioInspector.foregroundMuted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.touchInput ? Theme.fontSizeSm : Theme.fontSizeXs
    }

    SearchAnchor {
        searchId: "audio-3d-sound"
        title: qsTr("3D Sound")
        keywords: "spatial surround position direction distance binaural headphones speakers room reverb orbit pan ears hrtf sofa head"
        target: spatialSwitch
    }

    Rectangle {
        width: root.width
        height: Theme.c.audioInspector.ruleWidth
        color: Theme.c.audioInspector.rule
        opacity: Theme.c.audioInspector.ruleOpacity
    }

    ThemedSwitch {
        id: spatialSwitch
        width: root.width
        text: qsTr("3D sound")
        tooltip: qsTr("Place this clip around the listener instead of panning it left and right")
        checked: root.spatial.enabled
        onToggled: {
            EditorState.setClipSpatialEnabled(EditorState.selectedTrack, EditorState.selectedClip, checked)
            checked = Qt.binding(() => root.spatial.enabled)
        }
    }

    Column {
        id: controls
        visible: root.spatial.enabled
        width: root.width
        spacing: root.spacing

        SpatialParamRow {
            label: qsTr("Direction")
            propKey: "direction"
            keyKind: "position"
            value: root.spatial.direction
            minimum: -180
            maximum: 180
            defaultValue: 0
            unit: qsTr("deg")
            decimals: 0
            keyframeList: root.spatial.positionKeys.points
            keyProps: ["spatialX", "spatialY", "spatialZ"]
            lockWhilePlaying: root.spatial.positionKeyed || EditorState.recordKeyframes
        }

        SpatialParamRow {
            label: qsTr("Height")
            propKey: "height"
            keyKind: "position"
            value: root.spatial.height
            minimum: -90
            maximum: 90
            defaultValue: 0
            unit: qsTr("deg")
            decimals: 0
            keyframeList: root.spatial.positionKeys.points
            keyProps: ["spatialX", "spatialY", "spatialZ"]
            lockWhilePlaying: root.spatial.positionKeyed || EditorState.recordKeyframes
        }

        SpatialParamRow {
            label: qsTr("Distance")
            propKey: "distance"
            keyKind: "position"
            value: root.spatial.distance
            minimum: 0.2
            maximum: 30
            defaultValue: 1
            logScale: true
            unit: qsTr("m")
            decimals: 1
            editStep: 0.1
            keyframeList: root.spatial.positionKeys.points
            keyProps: ["spatialX", "spatialY", "spatialZ"]
            lockWhilePlaying: root.spatial.positionKeyed || EditorState.recordKeyframes
        }

        SpatialParamRow {
            label: qsTr("Width")
            propKey: "width"
            keyKind: "width"
            value: root.spatial.width
            minimum: 0
            maximum: 180
            defaultValue: 30
            unit: qsTr("deg")
            decimals: 0
            keyframeList: root.spatial.widthKeys.points
            keyProps: ["spatialWidth"]
            lockWhilePlaying: root.spatial.widthKeyed || EditorState.recordKeyframes
        }

        SubHeading { text: qsTr("Motion") }

        Row {
            spacing: Theme.spacingSm

            ThemedToggleButton {
                text: qsTr("Still")
                checkable: false
                checked: !root.spatial.orbit
                onClicked: EditorState.setClipSpatialOrbit(EditorState.selectedTrack, EditorState.selectedClip,
                                                           false, root.spatial.orbitSecondsPerTurn,
                                                           root.spatial.orbitClockwise)
            }

            ThemedToggleButton {
                text: qsTr("Orbit")
                checkable: false
                checked: root.spatial.orbit
                onClicked: EditorState.setClipSpatialOrbit(EditorState.selectedTrack, EditorState.selectedClip,
                                                           true, root.spatial.orbitSecondsPerTurn,
                                                           root.spatial.orbitClockwise)
            }
        }

        AndroidSliderRow {
            visible: root.spatial.orbit
            label: qsTr("Seconds per turn")
            from: 0
            to: 1
            value: EditorState.logSliderPosition(root.spatial.orbitSecondsPerTurn, 1, 120)
            valueText: qsTr("%1 s").arg(Number(root.spatial.orbitSecondsPerTurn).toFixed(1))
            valueEditable: true
            editValue: root.spatial.orbitSecondsPerTurn
            editFrom: 0.1
            editTo: 3600
            editDecimals: 1
            editStep: 1
            editUnit: qsTr("s")
            onMoved: v => EditorState.previewSetClipSpatialValue(
                         EditorState.selectedTrack, EditorState.selectedClip, "orbitSecondsPerTurn",
                         EditorState.logSliderValue(v, 1, 120))
            onDragBegan: EditorState.beginPreviewDrag(qsTr("3D sound changed"))
            onDragEnded: EditorState.commitPreviewDrag()
            onValueEdited: v => EditorState.setClipSpatialValue(
                               EditorState.selectedTrack, EditorState.selectedClip, "orbitSecondsPerTurn", v)
        }

        Row {
            visible: root.spatial.orbit
            spacing: Theme.spacingSm

            ThemedToggleButton {
                text: qsTr("Clockwise")
                checkable: false
                checked: root.spatial.orbitClockwise
                tooltip: qsTr("Front, right, back, left, seen from above")
                onClicked: EditorState.setClipSpatialOrbit(EditorState.selectedTrack, EditorState.selectedClip,
                                                           true, root.spatial.orbitSecondsPerTurn, true)
            }

            ThemedToggleButton {
                text: qsTr("Anticlockwise")
                checkable: false
                checked: !root.spatial.orbitClockwise
                onClicked: EditorState.setClipSpatialOrbit(EditorState.selectedTrack, EditorState.selectedClip,
                                                           true, root.spatial.orbitSecondsPerTurn, false)
            }
        }

        SpatialParamRow {
            enabled: root.roomChosen
            label: qsTr("Room amount")
            propKey: "roomSend"
            keyKind: "roomSend"
            value: root.spatial.roomSend
            minimum: 0
            maximum: 2
            defaultValue: 1
            displayFactor: 100
            unit: "%"
            decimals: 0
            editStep: 5
            keyframeList: root.spatial.roomKeys.points
            keyProps: ["spatialRoomSend"]
            lockWhilePlaying: root.spatial.roomKeyed || EditorState.recordKeyframes
        }

        Note {
            visible: !root.roomChosen
            text: qsTr("Choose a room under Project below to hear the room.")
        }

        Rectangle {
            width: root.width
            height: Theme.c.audioInspector.ruleWidth
            color: Theme.c.audioInspector.rule
            opacity: Theme.c.audioInspector.ruleOpacity
        }

        SubHeading { text: qsTr("Project") }

        SubHeading {
            text: qsTr("Listening on")
            font.weight: Font.Normal
        }

        Row {
            spacing: Theme.spacingSm

            ThemedToggleButton {
                text: qsTr("Headphones")
                checkable: false
                checked: EditorState.projectFile.spatialOutput === "headphones"
                onClicked: EditorState.projectFile.setSpatialOutput("headphones")
            }

            ThemedToggleButton {
                text: qsTr("Speakers")
                checkable: false
                checked: EditorState.projectFile.spatialOutput === "speakers"
                onClicked: EditorState.projectFile.setSpatialOutput("speakers")
            }
        }

        Note {
            text: qsTr("Headphones mode is baked into exports and sounds right only on headphones.")
        }

        SubHeading {
            text: qsTr("Room")
            font.weight: Font.Normal
        }

        ThemedComboBox {
            width: root.width
            model: root.rooms
            textRole: "text"
            valueRole: "value"
            currentIndex: indexOfValue(EditorState.projectFile.spatialRoom)
            onActivated: EditorState.projectFile.setSpatialRoom(currentValue)
        }

        EarsPicker {
            width: root.width
        }
    }
}
