import QtQuick
import QtQuick.Controls.Basic
import Drift

// 3D scenes tab: ready-made scenes and the user's saved ones. A click puts one on the timeline at the
// playhead, or into the clip SceneTemplates.beginReplace() was called for.
Item {
    id: root

    signal added()
    property var headerTabs: []
    property string headerTabId: ""
    signal headerTabSelected(string tabId)

    readonly property string activeCategory: grid.currentSectionId
    property alias searchText: search.text
    readonly property string query: search.text.trim().toLowerCase()
    readonly property bool replacing: SceneTemplates.replaceClipId.length > 0
    function showCategory(id) { grid.scrollToSection(id) }

    Component.onCompleted: SceneTemplates.refresh()
    Component.onDestruction: SceneTemplates.cancelReplace()

    Column {
        anchors.fill: parent
        spacing: 0

        AssetSearchBar {
            id: search
            tabs: root.headerTabs
            currentTabId: root.headerTabId
            onTabSelected: tabId => root.headerTabSelected(tabId)
            placeholderText: qsTr("Search 3D scenes")
            historyKey: "scenes3d"
        }

        Item {
            id: replaceBar
            width: parent.width
            height: visible ? cancelButton.height + Theme.spacingSm * 2 : 0
            visible: root.replacing

            ThemedLabel {
                anchors.left: parent.left
                anchors.leftMargin: Theme.pagePadding
                anchors.right: cancelButton.left
                anchors.rightMargin: Theme.spacingMd
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Replacing “%1”").arg(SceneTemplates.replaceClipName)
                elide: Text.ElideRight
            }

            ThemedButton {
                id: cancelButton
                anchors.right: parent.right
                anchors.rightMargin: Theme.pagePadding
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Cancel")
                onClicked: SceneTemplates.cancelReplace()
            }
        }

        Item {
            id: chipsGap
            width: 1
            height: Theme.phone ? 0 : Theme.spacingSm
        }

        AssetCategoryChips {
            id: categoryChips
            flickable: grid
            width: parent.width
            sections: grid.visibleSections
            activeCategory: root.activeCategory
            searching: root.query.length > 0
            onCategoryActivated: categoryId => grid.scrollToSection(categoryId)
        }

        Item {
            width: parent.width
            height: Math.max(0, parent.height - search.height - replaceBar.height - chipsGap.height
                                - categoryChips.height - libraryHint.height)

            Text {
                x: Theme.pagePadding
                y: Theme.pagePadding
                width: parent.width - Theme.pagePadding * 2
                visible: grid.itemCount === 0
                text: qsTr("No 3D scenes match “%1”.").arg(search.text.trim())
                color: Theme.c.shapesTab.foregroundMuted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSm
                wrapMode: Text.WordWrap
            }

            FontMetrics {
                id: labelMetrics
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeCard
            }

            SectionedAssetGrid {
                id: grid
                anchors.fill: parent
                visible: itemCount > 0
                items: SceneTemplates.templates
                categories: SceneTemplates.categories
                query: root.query
                searchFields: ["label", "description", "category", "keywords"]
                cellHeight: cardSize + Theme.spacingSm + Math.ceil(labelMetrics.height) + Theme.assetCardGap
                cardDelegate: SceneTemplateCard {
                    cardSize: grid.cardSize
                    onUsed: root.added()
                }
            }
        }

        Text {
            id: libraryHint
            x: Theme.pagePadding
            width: parent.width - Theme.pagePadding * 2
            height: visible ? implicitHeight : 0
            bottomPadding: Theme.pagePadding
            // The phone has no scene maker to save from.
            visible: SceneTemplates.libraryEmpty && root.query.length === 0 && !Theme.phone
            text: qsTr("Save a scene to your library in the scene maker to see it here.")
            color: Theme.c.shapesTab.foregroundMuted
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeXs
            wrapMode: Text.WordWrap
        }
    }
}
