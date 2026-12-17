import QtQuick

// Harness self-test: a Loader whose source does not exist never becomes Ready. Must fail.
Item {
    implicitWidth: 120
    implicitHeight: 80

    Loader {
        source: "DoesNotExist.qml"
    }
}
