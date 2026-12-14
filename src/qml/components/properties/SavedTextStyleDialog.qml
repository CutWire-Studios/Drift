pragma ComponentBehavior: Bound
import QtQuick
import Drift

ThemedDialog {
    id: root

    property bool saving: false
    property bool afterUpdate: false
    property var targets: ({})
    readonly property string styleLabel: (targets.label || "").trim()
    readonly property int affectedCount: Number(targets.matchingCount || 0)
                                         + (skipLocal.checked ? 0 : Number(targets.modifiedCount || 0))
    readonly property int skippedCount: skipLocal.checked ? Number(targets.modifiedCount || 0) : 0
    signal confirmed(bool skipLocalChanges)

    title: saving ? qsTr("Update “%1”?").arg(styleLabel)
                  : afterUpdate ? qsTr("Apply updated “%1” style?").arg(styleLabel)
                                : qsTr("Update text elements using “%1”?").arg(styleLabel)
    acceptText: saving ? qsTr("Update style") : qsTr("Apply updates")
    showAccept: saving || affectedCount > 0

    function openFor(value) {
        targets = value || ({})
        skipLocal.checked = true
        open()
    }

    onAccepted: confirmed(skipLocal.checked)

    contentItem: Column {
        spacing: Theme.spacingXl

        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: root.saving ? qsTr("Updating this style will overwrite the shared style “%1”.").arg(root.styleLabel)
                              : root.afterUpdate ? qsTr("Apply the updated style to other text elements in this project that use it?")
                                                 : qsTr("Apply the latest saved style to text elements in this project that reference it.")
            color: Theme.c.textInspectorPresetSection.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }

        Column {
            width: parent.width
            visible: !root.saving
            spacing: Theme.spacingMd

            ThemedCheckBox {
                id: skipLocal
                width: parent.width
                text: qsTr("Skip text elements with local style changes")
                checked: true
            }

            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: root.affectedCount === 1 ? qsTr("1 text element will update.")
                                              : qsTr("%n text elements will update.", "", root.affectedCount)
                color: Theme.c.textInspectorPresetSection.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
            }

            Text {
                width: parent.width
                visible: root.skippedCount > 0
                wrapMode: Text.WordWrap
                text: root.skippedCount === 1 ? qsTr("1 text element with local changes will be skipped.")
                                              : qsTr("%n text elements with local changes will be skipped.", "", root.skippedCount)
                color: Theme.c.textInspectorPresetSection.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeXs
            }
        }
    }
}
