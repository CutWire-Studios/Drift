import QtQuick

// Harness self-test: two widths bound to each other. Must fail.
Item {
    implicitWidth: 120
    implicitHeight: 80

    Rectangle {
        id: first

        width: second.width + 1
        height: 10
    }

    Rectangle {
        id: second

        width: first.width + 1
        height: 10
    }
}
