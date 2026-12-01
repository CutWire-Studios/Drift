import QtQuick
import Drift

Item {
    implicitWidth: 560
    implicitHeight: 140

    Column {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingMd

        AssetCategoryChips {
            width: parent.width
            activeCategory: "blur"
            sections: [
                { id: "__favorites__", label: "Favorites" }, { id: "__recent__", label: "Recent" },
                { id: "__mine__", label: "Mine" }, { id: "color", label: "Color" },
                { id: "blur", label: "Blur" }, { id: "glitch", label: "Glitch" }
            ]
        }
        AssetCategoryChips {
            width: 280
            activeCategory: "color"
            sections: [
                { id: "color", label: "Color" }, { id: "blur", label: "Blur" },
                { id: "glitch", label: "Glitch" }, { id: "light", label: "Light" },
                { id: "distort", label: "Distort" }
            ]
        }
        AssetCategoryChips {
            width: parent.width
            searching: true
            sections: [{ id: "color", label: "Color" }, { id: "blur", label: "Blur" }]
        }
    }
}
