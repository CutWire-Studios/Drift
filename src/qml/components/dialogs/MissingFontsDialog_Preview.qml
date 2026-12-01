import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dialog

    MissingFontsDialog {
        id: dialog
        groups: ({
            addons: [{
                id: "fonts.essentials", name: "Fonts Essentials", version: "",
                families: [{ family: "Inter", clips: ["Title"] },
                           { family: "JetBrains Mono", clips: ["Captions"] }]
            }],
            missing: [{ family: "Acme Slab", clips: ["Title", "Lower third"] }]
        })
        Component.onCompleted: open()
    }
}
