import QtQuick
import QtTest
import "../../../src/qml/components/timeline" as Timeline
Item {
    width: 640; height: 160
    Timeline.TimelineMarkerNameEditor { id: editor; x: 50; y: 20 }
    property int shortcutCount: 0
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; onActivated: shortcutCount++ }
    SignalSpy { id: accepted; target: editor; signalName: "nameAccepted" }
    TestCase {
        name: "MarkerNameInput"
        when: windowShown
        function init() { accepted.clear() }
        function test_acceptDefault() {
            editor.edit(0, "marker 1")
            tryCompare(editor, "opened", true)
            const field = findChild(editor, "markerNameField")
            compare(field.selectedText, "marker 1")
            verify(field.selectionColor !== editor.markerColor)
            verify(field.selectedTextColor !== field.selectionColor)
            keyClick(Qt.Key_Return)
            tryCompare(accepted, "count", 1)
            compare(accepted.signalArguments[0][1], "marker 1")
        }
        function test_replaceSelectedName() {
            editor.edit(2, "marker 3")
            tryCompare(editor, "opened", true)
            for (const ch of "intro") keyClick(ch.toUpperCase().charCodeAt(0))
            keyClick(Qt.Key_Return)
            tryCompare(accepted, "count", 1)
            compare(accepted.signalArguments[0][0], 2)
            compare(accepted.signalArguments[0][1], "intro")
        }
        function test_typingDoesNotTriggerMarkerShortcut() {
            editor.edit(0, "marker 1")
            tryCompare(editor, "opened", true)
            const before = shortcutCount
            keyClick(Qt.Key_M)
            keyClick(Qt.Key_Return)
            tryCompare(accepted, "count", 1)
            compare(shortcutCount, before)
            compare(accepted.signalArguments[0][1], "m")
        }
        function test_clickOutsideCommitsName() {
            editor.edit(0, "marker 1")
            tryCompare(editor, "opened", true)
            keyClick(Qt.Key_A)
            mouseClick(parent, 500, 100)
            tryCompare(accepted, "count", 1)
            compare(accepted.signalArguments[0][1], "a")
        }
        function test_escapeKeepsOriginal() {
            editor.edit(1, "marker 2")
            tryCompare(editor, "opened", true)
            for (const ch of "changed") keyClick(ch.toUpperCase().charCodeAt(0))
            keyClick(Qt.Key_Escape)
            tryCompare(editor, "visible", false)
            compare(accepted.count, 0)
        }
    }
}
