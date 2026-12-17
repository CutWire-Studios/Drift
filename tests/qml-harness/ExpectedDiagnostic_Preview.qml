import QtQuick

// Harness self-test: raises one TypeError and declares it. Must pass.
Item {
    readonly property var expectedDiagnostics: [{ message: "TypeError", count: 1 }]

    implicitWidth: 120
    implicitHeight: 80

    Component.onCompleted: undefined.missing
}
