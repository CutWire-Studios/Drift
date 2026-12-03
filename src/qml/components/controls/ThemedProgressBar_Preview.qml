import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedProgressBar { width: 280; value: 0 }
    ThemedProgressBar { width: 280; value: 0.35 }
    ThemedProgressBar { width: 280; value: 1 }
    ThemedProgressBar { width: 280; value: 0.6; barHeight: 12 }
}
