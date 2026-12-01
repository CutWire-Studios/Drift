import QtQuick
import QtQuick.Controls.Basic
import Drift

// Details for the "fonts missing" toast shown after opening a project. The project is already
// loaded; text in these families renders with a fallback face until the fonts are installed.
ThemedDialog {
    id: root

    // From ProjectFileController.missingFontGroups: fonts addons that would supply some families
    // ({id, name, version, families:[{family, clips}]}) and families nothing is known to provide.
    property var groups: ({ addons: [], missing: [] })
    // id -> { fraction, phase }, mirroring MissingAddonsDialog.
    property var transfers: ({})

    title: qsTr("Missing fonts")
    acceptText: qsTr("OK")
    showReject: false
    preferredWidth: Theme.dialogWidthMd

    function refresh() {
        groups = EditorState.projectFile.missingFontGroups()
    }

    function openFor() {
        refresh()
        transfers = ({})
        // A stale index rejects installs with expired download tickets.
        Addons.refresh(false)
        open()
    }

    Connections {
        target: Addons
        function onProgressChanged(id, fraction, phase) {
            var next = Object.assign({}, root.transfers)
            next[id] = { fraction: fraction, phase: phase }
            root.transfers = next
        }
        function onKindChanged(kind) {
            if (kind === "fonts" && root.opened)
                root.refresh()
        }
    }

    contentItem: Column {
        spacing: Theme.spacingLg
        width: parent ? parent.width : 400

        ThemedLabel {
            width: parent.width
            size: "sm"
            text: qsTr("This project uses fonts that are not installed on this device. They show in a "
                       + "fallback font until you install them or import them from the font picker.")
        }

        Repeater {
            model: root.groups.addons

            Column {
                id: group
                required property var modelData
                width: parent.width
                spacing: Theme.spacingXs

                MissingAddonsRow {
                    modelData: group.modelData
                    transfers: root.transfers
                }

                ThemedLabel {
                    width: parent.width
                    text: qsTr("Provides: %1").arg(group.modelData.families.map(function (f) { return f.family }).join(", "))
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
        }

        Repeater {
            model: root.groups.missing

            Column {
                id: entry
                required property var modelData
                width: parent.width
                spacing: Theme.spacingXs

                ThemedLabel {
                    width: parent.width
                    text: entry.modelData.family
                    tone: "default"
                    size: "sm"
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }

                ThemedLabel {
                    width: parent.width
                    text: qsTr("Used by %1").arg(entry.modelData.clips.join(", "))
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
            }
        }
    }
}
