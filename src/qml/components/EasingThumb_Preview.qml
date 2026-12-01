import QtQuick
import Drift

Row {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    EasingThumb {
        width: 80; height: 60
        samples: [0, 0.02, 0.08, 0.18, 0.32, 0.5, 0.68, 0.82, 0.92, 0.98, 1]
    }
    EasingThumb {
        width: 80; height: 60
        selected: true
        samples: [0, 0.02, 0.08, 0.18, 0.32, 0.5, 0.68, 0.82, 0.92, 0.98, 1]
    }
    EasingThumb {
        width: 80; height: 60
        hovered: true
        samples: [0, 0.1, 0.3, 0.6, 0.9, 1.1, 1.05, 1]
    }
    EasingThumb {
        width: 80; height: 60
        showBackground: false
        samples: [0, 0.3, 0.6, 0.8, 0.9, 0.95, 1]
    }
}
