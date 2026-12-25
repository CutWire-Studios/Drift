import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 440

    Column {
        anchors.fill: parent

        DownloadsJobRow {
            width: parent.width
            modelData: ({ title: "Whisper small model", status: "downloading", bytesTotal: 480000000,
                          progress: 0.42, finished: false, retryable: false, itemId: "a",
                          kind: "model", result: ({ destinationDir: "" }) })
        }
        DownloadsJobRow {
            width: parent.width
            modelData: ({ title: "Sunset stock clip", status: "done", bytesTotal: 1000, progress: 1,
                          finished: true, retryable: false, itemId: "b", kind: "stock",
                          result: ({ destinationDir: "/home/user/Videos/Drift" }) })
        }
        DownloadsJobRow {
            width: parent.width
            modelData: ({ title: "Cinematic whoosh", status: "failed", bytesTotal: 0, progress: 0,
                          finished: true, retryable: true, itemId: "c", kind: "sfx",
                          result: ({ destinationDir: "" }), errorMessage: "Network error" })
        }
        DownloadsJobRow {
            width: parent.width
            modelData: ({ title: "Font pack", status: "preparing", bytesTotal: 0, progress: 0,
                          finished: false, retryable: false, itemId: "d", kind: "font",
                          result: ({ destinationDir: "" }), phase: "Preparing" })
        }
    }
}
