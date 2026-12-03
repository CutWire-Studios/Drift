import QtQuick
import Drift

Item {
    implicitWidth: 480
    implicitHeight: 360

    Component.onCompleted: {
        EditorState.teleprompter.script = "Welcome back to the channel. Today we are looking at how to cut a short film "
            + "without losing the story.\n\nFirst, watch the whole thing through once without touching anything. "
            + "Note where your attention drifts, because that is where the cut belongs.\n\n"
            + "Second, trim the heads and tails of every shot. Most clips start a second too early "
            + "and end a second too late.\n\nThird, let the music breathe. A silence that is held for "
            + "just a beat longer than feels comfortable is often the strongest moment in the edit.\n\n"
            + "Thanks for watching, and see you in the next one."
        EditorState.teleprompter.position = 1
    }

    TeleprompterView {
        anchors.fill: parent
    }
}
