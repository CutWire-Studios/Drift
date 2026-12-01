import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    ChannelKeyButton { label: "Colour" }
    ChannelKeyButton { label: "Colour"; keyframeList: [{ "seconds": 100, "value": 0 }] }
    ChannelKeyButton { label: "Colour"; keyframeList: [{ "seconds": 0, "value": 0 }] }
}
