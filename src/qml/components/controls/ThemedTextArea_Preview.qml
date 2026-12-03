import QtQuick
import Drift

Column {
    padding: Theme.spacingMd
    spacing: Theme.spacingMd

    ThemedTextArea { width: 280; height: 70; placeholderText: "Empty with placeholder" }
    ThemedTextArea { width: 280; height: 70; text: "Some filled text\nover two lines" }
    ThemedTextArea { width: 280; height: 90; text: "Invalid input"; errorText: "This value is not allowed" }
    ThemedTextArea { width: 280; height: 50; text: "Disabled"; enabled: false }
}
