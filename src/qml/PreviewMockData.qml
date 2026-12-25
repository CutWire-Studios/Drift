import QtQuick
import Drift

// Mock media for preview fixtures. Imports the files in tests/data/preview-media and places
// the two clips on the open project's timeline. `ready` stays false until the
// placement is done; PreviewHost holds the screenshot until then.
QtObject {
    id: root

    // Also imports captions.srt over the first clip, so the Subtitles panel has cues to show.
    property bool subtitles: false

    // Each adds one clip of that kind after the media clips and selects it, so the last enabled flag
    // wins the selection: vector, then procedural, then model3d, then camera, then light, then environment.
    property bool vector: false
    property bool procedural: false
    property bool model3d: false
    property bool camera: false
    property bool light: false
    property bool environment: false
    // A new node-graph 3D scene, opened once a scene graph panel watches.
    property bool sceneGraph: false

    readonly property bool ready: root._placed
    property bool _placed: false

    function _indexOf(name) {
        return AssetLibrary.indexOfId(AssetLibrary.assetIdForPath(PreviewMediaDir + "/" + name))
    }

    function _tryPlace() {
        if (root._placed || AssetLibrary.importing)
            return
        const talking = root._indexOf("sunset-waves.mp4")
        const broll = root._indexOf("shanghai-skyline.mp4")
        if (talking < 0 || broll < 0)
            return
        // Placing before the probe finishes uses a placeholder length, which leaves a gap.
        const talkingId = AssetLibrary.assetIdAt(talking)
        const brollId = AssetLibrary.assetIdAt(broll)
        if (AssetLibrary.isImportPending(talkingId) || AssetLibrary.isImportPending(brollId))
            return
        const talkingSeconds = AssetLibrary.assetAt(talking).durationSeconds
        if (!(talkingSeconds > 0))
            return
        // The default project's track layout varies, so use the first track that takes video.
        let track = -1
        for (let i = 0; i < EditorState.trackCount && track < 0; ++i) {
            if (EditorState.trackAcceptsAsset(i, talking))
                track = i
        }
        if (track < 0)
            return
        // The second clip follows the first.
        EditorState.addClipFromAssetAt(talking, track, 0)
        EditorState.addClipFromAssetAt(broll, track, talkingSeconds)
        // Fixtures that edit the selected clip show the first clip.
        EditorState.selectClip(track, 0)
        EditorState.sourceLab.load(AssetLibrary.assetIdAt(talking))
        if (root.subtitles)
            EditorState.importSubtitleFile("file://" + PreviewMediaDir + "/captions.srt", 0)
        if (root.vector)
            EditorState.addVectorClip(PreviewMediaDir + "/../vector/styled.svg", -1, 0)
        if (root.procedural) {
            // No procedural package is bundled; only author one when the profile has none, so a manual
            // --preview run against a real profile doesn't add a package to it.
            const packages = EditorState.proceduralPackages()
            const id = packages.length > 0 ? packages[0].id : ProceduralEditor.createNew("preview_orb")
            if (id.length > 0)
                EditorState.addProceduralClip(id, -1, 0)
        }
        if (root.model3d)
            EditorState.addModel3dClip(PreviewMediaDir + "/../cube.glb", -1, 0)
        if (root.camera)
            EditorState.addCameraClip(0, 4)
        if (root.light)
            EditorState.addLight()
        if (root.environment)
            EditorState.addEnvironment()
        if (root.sceneGraph)
            SceneGraph.newScene()
        root._placed = true
    }

    // Probe completion has no signal here, so keep checking until the clips are placed.
    readonly property Timer _poll: Timer {
        interval: 100
        repeat: true
        running: !root._placed
        onTriggered: root._tryPlace()
    }

    readonly property Connections _library: Connections {
        target: AssetLibrary
        function onImportingChanged() { root._tryPlace() }
        function onCountChanged() { root._tryPlace() }
    }

    Component.onCompleted: {
        const names = ["sunset-waves.mp4", "shanghai-skyline.mp4", "music.mp3"]
        AssetLibrary.importUrlsAsync(names.map(name => "file://" + PreviewMediaDir + "/" + name))
    }
}
