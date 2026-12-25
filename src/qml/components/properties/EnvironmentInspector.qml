import QtQuick
import Drift

// An environment clip: what surrounds the 3D clips and lights them from all around. It has no place
// of its own, so this is its entire inspector.
Item {
    id: root

    property int clipDataRevision: 0
    readonly property clipView clipData: {
        Reactive.dependsOn(clipDataRevision)
        return EditorState.selectedClipData
    }
    readonly property bool isEnvironment: clipData.id !== "" && clipData.environment.rig !== ""

    // Bumped when a panorama has been read, or could not be.
    property int filesRevision: 0
    Connections {
        target: EditorState
        function onEnvironmentFilesChanged() { root.filesRevision++ }
    }

    readonly property bool loading: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(filesRevision)
        return EditorState.environmentLoading(EditorState.selectedTrack, EditorState.selectedClip)
    }
    readonly property list<string> warnings: {
        Reactive.dependsOn(filesRevision)
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        Reactive.dependsOn(EditorState.inspectorPlayheadSeconds)
        // The renderer's news, such as a shader that did not compile.
        Reactive.dependsOn(EditorState.lightWarningsRevision)
        return EditorState.lightWarnings(EditorState.selectedTrack, EditorState.selectedClip)
    }
    readonly property int ignoringCount: {
        Reactive.dependsOn(clipDataRevision)
        Reactive.dependsOn(EditorState.tracksRevision)
        return EditorState.clipsIgnoringLight(EditorState.selectedTrack, EditorState.selectedClip).length
    }

    function chooseFile() {
        const url = FileDialogs.openFile(qsTr("Choose a Panorama"), [qsTr("Radiance HDR (*.hdr *.pic)")])
        if (url.toString() !== "")
            EditorState.setEnvironmentFile(EditorState.selectedTrack, EditorState.selectedClip, url)
    }

    implicitHeight: column.implicitHeight

    Column {
        id: column
        width: parent.width
        spacing: Theme.spacingMd

        ThemedLabel {
            width: parent.width
            visible: !root.isEnvironment
            text: qsTr("Select an environment clip to choose what surrounds the scene.")
        }

        Column {
            width: parent.width
            visible: root.isEnvironment
            spacing: Theme.spacingMd

            Repeater {
                model: root.warnings
                delegate: Row {
                    id: warningRow
                    required property string modelData
                    width: parent.width
                    spacing: Theme.spacingXs
                    IconGlyph {
                        glyph: Theme.icons.warning
                        iconSize: 12
                        iconColor: Theme.c.model3DInspector.iconWarning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    ThemedLabel {
                        width: parent.width - 12 - parent.spacing
                        text: warningRow.modelData
                    }
                }
            }

            Column {
                objectName: "environmentIgnored"
                width: parent.width
                spacing: Theme.spacingSm
                visible: root.ignoringCount > 0

                ThemedLabel {
                    width: parent.width
                    tone: "default"
                    text: qsTr("%n clip(s) ignore scene lights", "", root.ignoringCount)
                }
                ThemedButton {
                    text: qsTr("Light them")
                    tooltip: qsTr("Let every 3D clip under this environment take the scene lights")
                    onClicked: EditorState.lightIgnoringClips(EditorState.selectedTrack, EditorState.selectedClip)
                }
            }

            Column {
                width: parent.width
                spacing: Theme.spacingXs

                ThemedLabel {
                    text: qsTr("Surroundings")
                    SearchAnchor {
                        searchId: "environment-rig"
                        title: qsTr("Environment surroundings")
                        keywords: "3d light rig studio sunset ambient reflection hdri hdr panorama"
                    }
                }
                ThemedComboBox {
                    objectName: "environmentRig"
                    readonly property var ids: ["studio", "threePoint", "sunset", "even", "file"]
                    width: parent.width
                    model: [qsTr("Studio"), qsTr("Three-point"), qsTr("Sunset"), qsTr("Even grey"),
                            qsTr("Panorama file")]
                    currentIndex: ids.indexOf(root.clipData.environment.rig)
                    tooltip: qsTr("What the 3D clips are lit by from all around and mirror. It is not drawn behind them.")
                    onActivated: {
                        if (ids[currentIndex] === "file")
                            root.chooseFile()
                        else
                            EditorState.setEnvironmentRig(EditorState.selectedTrack, EditorState.selectedClip,
                                                          ids[currentIndex])
                        // Back to what the clip has when no file was chosen.
                        currentIndex = Qt.binding(() => ids.indexOf(root.clipData.environment.rig))
                    }
                }
                ThemedButton {
                    objectName: "environmentFile"
                    width: parent.width
                    visible: root.clipData.environment.rig === "file"
                    text: root.clipData.environment.fileName || qsTr("Choose a file")
                    tooltip: qsTr("Choose another panorama. The middle of the picture is straight ahead.")
                    onClicked: root.chooseFile()
                }
                ThemedLabel {
                    objectName: "environmentLoading"
                    width: parent.width
                    visible: root.loading
                    text: qsTr("Reading the panorama. Until then the light is plain grey.")
                }
            }

            SearchAnchor {
                searchId: "environment-intensity"
                title: qsTr("Environment intensity")
                keywords: "3d brightness strength ambient"
                target: intensityRow
            }
            PropertyKeyframeRow {
                id: intensityRow
                width: parent.width
                propDef: ({ "key": "lightIntensity", "label": qsTr("Intensity"), "def": 1, "decimals": 2 })
                keyframeList: root.clipData.environment.intensity.points
                useSlider: true
                sliderFrom: 0
                sliderTo: 5
            }
            SearchAnchor {
                searchId: "environment-rotation"
                title: qsTr("Environment rotation")
                keywords: "3d turn spin direction"
                target: rotationRow
            }
            PropertyKeyframeRow {
                id: rotationRow
                width: parent.width
                propDef: ({ "key": "environmentRotation", "label": qsTr("Rotation"), "def": 0, "decimals": 1 })
                keyframeList: root.clipData.environment.rotation.points
                useSlider: true
                sliderFrom: -180
                sliderTo: 180
                unit: "°"
            }
        }
    }
}
