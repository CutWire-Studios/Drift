import QtQuick
import Drift

Item {
    implicitWidth: 360
    implicitHeight: 360

    readonly property bool previewReady: mock.ready

    PreviewMockData {
        id: mock
    }

    QtObject {
        id: host
        property int clipDataRevision: 0
    }

    EffectsOccludeSection {
        x: Theme.spacingMd
        y: Theme.spacingMd
        width: parent.width - Theme.spacingMd * 2
        inspector: host
        card: ({ "effectData": { "catalogId": "depth.occlude" }, "effectEnabled": true, "index": 0 })
    }
}
