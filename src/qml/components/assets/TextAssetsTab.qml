import QtQuick
import QtQuick.Controls.Basic
import Drift
// Text tab: click a style pack to drop a styled text clip on the timeline
// (placeholder copy + inline edit). Timed captions live under Subtitles.
// Styles the user saved from the properties Text tab sit behind the "My styles" chip.
Item {
    id: root

    // A clip landed on the timeline. The phone shell closes the sheet on this —
    // the thing you came for is behind it.
    property bool pickerMode: false
    property var headerTabs: []
    property string headerTabId: ""
    signal headerTabSelected(string tabId)
    readonly property bool tabbed: Theme.phone && headerTabs.length > 0
    signal added()

    property string section: "builtin"

    readonly property list<textPresetView> presets: {
        Reactive.dependsOn(Addons.kindRevision)
        return EditorState.textPresets()
    }
    // A list from an invokable is not reactive, so the section is refreshed by poking
    // this counter from the controller's signal.
    property int userPresetsTick: 0
    readonly property list<textPresetView> userPresets: {
        Reactive.dependsOn(root.userPresetsTick)
        return EditorState.userTextPresets()
    }

    Connections {
        target: EditorState
        function onUserTextPresetsChanged() { root.userPresetsTick++ }
    }

    readonly property string styleFileFilter: qsTr("Drift text style (*.drifttextstyle)")

    function importStyle() {
        const url = FileDialogs.openFile(qsTr("Import text style"), [root.styleFileFilter])
        if (url.toString().length > 0) {
            EditorState.importUserTextPreset(url)
            root.section = "mine"
        }
    }

    function exportStyle(preset) {
        const url = FileDialogs.saveFile(qsTr("Export text style"), [root.styleFileFilter],
                                         preset.label, "drifttextstyle")
        if (url.toString().length > 0)
            EditorState.exportUserTextPreset(preset.id, url)
    }

    Item {
        id: toolbar
        width: parent.width
        height: Theme.phone ? Theme.androidRowHeight : Theme.pagePadding + Theme.controlHeight
        readonly property real rowY: Theme.phone ? (height - Theme.controlHeight) / 2 : Theme.pagePadding

        AndroidTabStrip {
            visible: root.tabbed
            anchors.left: parent.left
            anchors.leftMargin: Theme.spacingSm
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(naturalWidth, parent.width - 2 * Theme.androidMinTouchTarget - Theme.pagePadding)
            tabs: root.headerTabs
            currentId: root.headerTabId
            onTabSelected: tabId => root.headerTabSelected(tabId)
        }

        IconButton {
            id: templatesButton
            visible: root.tabbed
            anchors.right: mineButton.left
            anchors.verticalCenter: parent.verticalCenter
            glyph: Theme.icons.layers
            variant: "text"
            active: root.section === "templates"
            tooltip: root.section === "templates" ? qsTr("Show built-in styles") : qsTr("Show title templates")
            onClicked: root.section = root.section === "templates" ? "builtin" : "templates"
        }

        IconButton {
            id: mineButton
            visible: root.tabbed
            anchors.right: importButton.left
            anchors.verticalCenter: parent.verticalCenter
            glyph: Theme.icons.bookmark
            variant: "text"
            active: root.section === "mine"
            tooltip: root.section === "mine" ? qsTr("Show built-in styles") : qsTr("Show my styles")
            onClicked: root.section = root.section === "mine" ? "builtin" : "mine"
        }

        Row {
            visible: !root.tabbed
            x: Theme.pagePadding
            y: toolbar.rowY
            height: Theme.controlHeight
            spacing: Theme.spacingSm

            ThemedChip {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Built-in")
                variant: "outline"
                selected: root.section === "builtin"
                onClicked: root.section = "builtin"
            }

            ThemedChip {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Templates")
                variant: "outline"
                selected: root.section === "templates"
                onClicked: root.section = "templates"
            }

            ThemedChip {
                anchors.verticalCenter: parent.verticalCenter
                text: root.userPresets.length > 0 ? qsTr("My styles · %1").arg(root.userPresets.length)
                                                  : qsTr("My styles")
                variant: "outline"
                selected: root.section === "mine"
                onClicked: root.section = "mine"
            }
        }

        IconButton {
            id: importButton
            anchors.right: parent.right
            anchors.rightMargin: Theme.phone ? Theme.spacingSm : Theme.pagePadding
            y: toolbar.rowY
            buttonSize: Theme.controlHeight
            glyph: Theme.icons.folderInput
            variant: "ghost"
            tooltip: qsTr("Import a text style…")
            onClicked: root.importStyle()
        }
    }

    FontMetrics {
        id: labelMetrics
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeXs
    }

    // Built-in packs and the user's own styles are separate grids, switched from the toolbar.
    GridView {
        id: packGrid
        // As many columns as fit at the nominal card size, rounded, with the cards stretched or
        // squeezed a little to fill the row — a fixed card left a column's worth of empty space.
        readonly property int columnCount: Math.max(1, Math.round(width / (Theme.assetCardWidth + Theme.assetCardGap)))
        readonly property real cardSize: Math.floor(width / columnCount) - Theme.assetCardGap
        x: Theme.pagePadding
        y: toolbar.height + Theme.spacingSm
        width: parent.width - Theme.pagePadding * 2 + Theme.assetCardGap
        height: parent.height - y
        bottomMargin: Theme.spacing3xl
        clip: true
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Theme.touchUi ? Qt.LeftButton : Qt.NoButton
        ScrollBar.vertical: AppScrollBar { }
        cellWidth: Math.floor(width / columnCount)
        cellHeight: Math.round(cardSize * 0.55) + Theme.spacingSm
                    + Math.ceil(labelMetrics.height) + Theme.assetCardGap
        visible: root.section === "builtin"
        model: root.presets

        delegate: TextStylePackCard {
            cardSize: packGrid.cardSize
            pickerMode: root.pickerMode
            onAdded: root.added()
        }
    }

    // A QVariantList from an invokable is not reactive, so the list is refreshed by poking this
    // counter from the controller's signal.
    property int templatesTick: 0
    readonly property var titleTemplates: {
        Reactive.dependsOn(root.templatesTick)
        return EditorState.titleTemplates()
    }
    readonly property var recentTemplates: {
        const byId = {}
        for (const t of root.titleTemplates)
            byId[t.id] = t
        return EditorState.preferences.recentTitleTemplates.filter(id => byId[id]).map(id => byId[id])
    }
    readonly property var templateCategories: [
        { id: "lower-third", label: qsTr("Lower thirds") },
        { id: "title", label: qsTr("Titles") },
        { id: "chapter", label: qsTr("Chapters") },
        { id: "call-to-action", label: qsTr("Calls to action") },
        { id: "quote", label: qsTr("Quotes") },
        { id: "credits", label: qsTr("Credits") },
        { id: "callout", label: qsTr("Callouts") },
        { id: "end-card", label: qsTr("End cards") }
    ]
    readonly property int selectedTemplateClips: {
        Reactive.dependsOn(EditorState.selectionRevision)
        return EditorState.titleTemplateSelectionCount()
    }

    Connections {
        target: EditorState
        function onTitleTemplatesChanged() { root.templatesTick++ }
    }

    Column {
        id: templateView
        y: toolbar.height
        width: parent.width
        height: parent.height - y
        visible: root.section === "templates"

        AssetSearchBar {
            id: templateSearch
            placeholderText: qsTr("Search title templates")
            historyKey: "titleTemplates"

            IconButton {
                glyph: Theme.icons.bookmark
                variant: "ghost"
                enabled: root.selectedTemplateClips > 0
                tooltip: root.selectedTemplateClips > 0 ? qsTr("Save the selected text and shapes as a template…")
                                                        : qsTr("Select text or shape clips on the timeline to save them as a template")
                onClicked: root.requestSaveTemplate()
            }
        }

        AssetCategoryChips {
            id: templateChips
            flickable: templateGrid
            width: parent.width
            sections: templateGrid.visibleSections
            activeCategory: templateGrid.currentSectionId
            searching: templateSearch.text.trim().length > 0
            onCategoryActivated: categoryId => templateGrid.scrollToSection(categoryId)
        }

        Item {
            width: parent.width
            height: Math.max(0, parent.height - templateSearch.height - templateChips.height)

            SectionedAssetGrid {
                id: templateGrid
                anchors.fill: parent
                items: root.titleTemplates
                categories: root.templateCategories
                favoritesKind: "titleTemplates"
                categoryOf: function(item) {
                    return root.templateCategories.some(c => c.id === item.category) ? item.category : "title"
                }
                isMine: function(item) { return item.user === true }
                mineLabel: qsTr("My templates")
                recentItems: root.recentTemplates
                query: templateSearch.text
                searchFields: ["label", "category"]
                nominalCardWidth: Theme.assetCardWidth * 1.4
                cellHeight: Math.round(cardSize * 9 / 16) + Theme.spacingSm + Math.ceil(labelMetrics.height) + Theme.assetCardGap
                cardDelegate: TitleTemplateCard {
                    cardSize: templateGrid.cardSize
                    onAdded: root.added()
                }
            }

            EmptyState {
                anchors.centerIn: parent
                width: Math.min(parent.width - Theme.spacing3xl, 260)
                visible: templateGrid.itemCount === 0
                compact: true
                glyph: Theme.icons.type
                title: qsTr("No templates found")
                hint: qsTr("No title template matches “%1”.").arg(templateSearch.text.trim())
            }
        }
    }

    function requestSaveTemplate() {
        saveTemplateDialog.openWith(qsTr("Save as title template"), "")
    }

    NameDialog {
        id: saveTemplateDialog
        placeholder: qsTr("My lower third")
        onSubmitted: name => EditorState.saveSelectionAsTitleTemplate(name)
    }

    GridView {
        id: userGrid
        // As many columns as fit at the nominal card size, rounded, with the cards stretched or
        // squeezed a little to fill the row — a fixed card left a column's worth of empty space.
        readonly property int columnCount: Math.max(1, Math.round(width / (Theme.assetCardWidth + Theme.assetCardGap)))
        readonly property real cardSize: Math.floor(width / columnCount) - Theme.assetCardGap
        x: Theme.pagePadding
        y: toolbar.height + Theme.spacingSm
        width: parent.width - Theme.pagePadding * 2 + Theme.assetCardGap
        height: parent.height - y
        bottomMargin: Theme.spacing3xl
        clip: true
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Theme.touchUi ? Qt.LeftButton : Qt.NoButton
        ScrollBar.vertical: AppScrollBar { }
        cellWidth: Math.floor(width / columnCount)
        cellHeight: Math.round(cardSize * 0.55) + Theme.spacingSm
                    + Math.ceil(labelMetrics.height) + Theme.assetCardGap
        visible: root.section === "mine" && root.userPresets.length > 0
        model: root.userPresets

        delegate: TextStyleUserCard {
            cardSize: userGrid.cardSize
            onAdded: root.added()
            onExportRequested: (preset) => root.exportStyle(preset)
            onRenameRequested: (preset) => renameDialog.openFor(preset)
            onDeleteRequested: (preset) => deleteDialog.openFor(preset)
            onUpdateReferencesRequested: (preset) => {
                applyStyleDialog.presetId = preset.id
                applyStyleDialog.openFor(EditorState.textPresetTargets(preset.id, -1, -1))
            }
        }
    }

    EmptyState {
        anchors.horizontalCenter: parent.horizontalCenter
        y: toolbar.height + Math.max(0, (parent.height - toolbar.height - height) / 2)
        width: Math.min(parent.width - Theme.spacing3xl, 260)
        visible: root.section === "mine" && root.userPresets.length === 0
        compact: true
        glyph: Theme.icons.type
        title: qsTr("No saved styles")
        hint: qsTr("Style some text, then use “Save style…” in the properties Text tab to keep it here.")
        actionText: qsTr("Import")
        onActionTriggered: root.importStyle()
    }

    SavedTextStyleDialog {
        id: applyStyleDialog
        property string presetId: ""
        onConfirmed: skipLocalChanges =>
            EditorState.applySavedTextPreset(presetId, skipLocalChanges)
    }

    NameDialog {
        id: renameDialog

        property string presetId: ""

        function openFor(preset) {
            presetId = preset.id
            openWith(qsTr("Rename text style"), preset.label)
        }

        onSubmitted: name => EditorState.renameUserTextPreset(renameDialog.presetId, name)
    }

    ThemedDialog {
        id: deleteDialog

        property string presetId: ""
        property string presetLabel: ""

        title: qsTr("Delete text style")
        acceptText: qsTr("Delete")
        acceptVariant: "destructive"
        preferredWidth: Theme.dialogWidthSm
        acceptOnReturn: false

        function openFor(preset) {
            presetId = preset.id
            presetLabel = preset.label
            open()
        }

        onAccepted: EditorState.deleteUserTextPreset(deleteDialog.presetId)

        contentItem: Text {
            width: parent ? parent.width : 320
            wrapMode: Text.WordWrap
            text: qsTr("Remove “%1” from your saved styles? Clips already using it keep their look.")
                      .arg(deleteDialog.presetLabel)
            color: Theme.c.textAssetsTab.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
        }
    }
}
