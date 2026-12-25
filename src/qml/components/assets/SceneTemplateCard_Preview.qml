import QtQuick
import Drift

Item {
    implicitWidth: 640
    implicitHeight: 220

    Component.onCompleted: SceneTemplates.refresh()

    Row {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.assetCardGap

        Repeater {
            model: SceneTemplates.templates

            SceneTemplateCard {
                cardSize: 120
            }
        }

        // A saved scene has no picture.
        SceneTemplateCard {
            cardSize: 120
            modelData: ({ id: "user.preview", label: "My saved scene with a long name", description: "", category: "library",
                          keywords: "", thumbnail: "", parameters: "Speed, Tint", library: true })
        }
    }
}
