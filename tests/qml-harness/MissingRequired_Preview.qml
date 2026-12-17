import QtQuick

// Harness self-test: an object with a required property left unset. Must fail.
Item {
    implicitWidth: 120
    implicitHeight: 80

    component NeedsLabel: Item {
        required property string label
    }

    NeedsLabel {}
}
