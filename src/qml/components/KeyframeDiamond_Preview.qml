import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingLg

    KeyframeDiamond { }
    KeyframeDiamond { animated: true; keysEnabled: false }
    KeyframeDiamond { animated: true }
    KeyframeDiamond { animated: true; accentColor: Theme.keyframeCurveColor("scale") }
}
