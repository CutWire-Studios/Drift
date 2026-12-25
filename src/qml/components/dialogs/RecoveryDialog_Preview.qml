import QtQuick
import Drift

Item {
    implicitWidth: 960
    implicitHeight: 640

    readonly property var toolWindow: dlg

    RecoveryDialog {
        id: dlg
        sessions: [
            { sessionId: "a", projectName: "Beach trip", savedAt: "2026-05-01T10:15:00", originalPath: "/home/user/Beach trip.drift" },
            { sessionId: "b", projectName: "", savedAt: "2026-05-01T09:02:00", originalPath: "" }
        ]
    }
}
