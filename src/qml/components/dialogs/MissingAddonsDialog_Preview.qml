import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    MissingAddonsDialog {
        id: dlg
        addons: [
            { id: "fx.glitch", name: "Glitch pack", version: "1.2.0", kinds: ["effect"] },
            { id: "fx.film", name: "Film looks", version: "0.9.1", kinds: ["effect"] },
            { id: "font.display", name: "Display fonts", version: "2.0.0", kinds: ["font"] }
        ]
        transfers: ({ "fx.film": { fraction: 0.4, phase: "Downloading" } })
    }
}
