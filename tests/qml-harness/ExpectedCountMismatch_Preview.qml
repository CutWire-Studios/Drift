import QtQuick

// Harness self-test: raises one TypeError but declares two. Must fail.
Item {
    readonly property var expectedDiagnostics: [{ message: "TypeError", count: 2 }]

    implicitWidth: 120
    implicitHeight: 80

    Component.onCompleted: undefined.missing
}
