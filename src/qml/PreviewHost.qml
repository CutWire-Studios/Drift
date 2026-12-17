import QtQuick
import QtQuick.Window
import Drift

// One window per `drift --preview=Name`. Loads Name_Preview (a fixture next to the component)
// when there is one, otherwise Name itself, against the app's real singletons.
Window {
    id: root

    required property string componentName
    // --preview-file: a fixture outside the Drift module, loaded instead of componentName's.
    property url fixtureUrl
    // Set by --preview-shot: present() saves <shotDir>/<componentName>.png. Empty for --preview-load-only.
    property string shotDir: ""
    property string errorText: ""

    // Read by QmlRunCheck (src/app/QmlRunCheck.cpp), which drives the phases of an automated run.
    readonly property bool fixtureActive: loader.status === Loader.Ready && loader.item !== null
    // Fixtures are arbitrary components: Loader.item is a QObject to qmllint, and previewReady,
    // expectedDiagnostics and implicit sizes are looked up on the loaded fixture at runtime.
    // qmllint disable missing-property
    // A fixture with async setup (imports, probes) holds previewReady false until it is done.
    readonly property bool fixtureReady: fixtureActive && loader.item.previewReady !== false
    // Diagnostics a fixture raises on purpose, as [{ message: "substring", count: n }].
    readonly property string expectedDiagnostics: fixtureActive && loader.item.expectedDiagnostics !== undefined
                                                  ? JSON.stringify(loader.item.expectedDiagnostics) : "[]"
    // qmllint enable missing-property
    property bool finished: false

    function resolve() {
        let component
        if (root.fixtureUrl.toString().length > 0) {
            component = Qt.createComponent(root.fixtureUrl, Component.PreferSynchronous)
        } else {
            const fixture = Qt.createComponent("Drift", root.componentName + "_Preview", Component.PreferSynchronous)
            // Fall back only when there is no fixture; a fixture that fails to compile is the error to show.
            const noFixture = fixture.status === Component.Error
                              && fixture.errorString().includes("contains no type named")
            component = noFixture
                        ? Qt.createComponent("Drift", root.componentName, Component.PreferSynchronous)
                        : fixture
        }
        if (component.status === Component.Ready)
            return component
        root.errorText = component.errorString()
        console.error("preview " + root.componentName + ": " + root.errorText)
        return null
    }

    // A fixture whose component is a ToolWindow exposes it as `toolWindow`; otherwise the item itself.
    function toolWindowOf(item) {
        return item && item.toolWindow !== undefined ? item.toolWindow : item
    }

    width: 800
    height: 600
    visible: true
    title: "%1 — preview".arg(root.componentName)
    color: Theme.c.previewHost.background

    // Called by QmlRunCheck once a frame was presented after fixtureReady: saves the shot unless
    // this is a load-only run, then closes.
    function present() {
        // A ToolWindow keeps its content in a Window of its own, so grab that window's content.
        const tool = root.toolWindowOf(loader.item)
        const toolWindow = tool && tool._host ? tool : null
        // A Popup (dialog) draws in the overlay, outside the stage. Its background's parent is the
        // popup item, sized to the dialog, so grabbing that takes the dialog alone.
        const popup = !toolWindow && tool && tool.open !== undefined && tool.background ? tool : null
        const done = () => {
            if (toolWindow)
                toolWindow.close()
            if (popup)
                popup.close()
            root.finished = true
            root.close()
        }
        if (root.shotDir.length === 0) {
            done()
            return
        }
        const path = root.shotDir + "/" + root.componentName + ".png"
        const target = toolWindow ? toolWindow._host.contentItem
                                  : popup ? popup.background.parent : stage
        target.grabToImage(result => {
            if (!result.saveToFile(path))
                root.errorText = "could not write " + path
            done()
        })
    }

    // Grabbed for --preview-shot; the window colour is not part of an item grab.
    Item {
        id: stage

        // Sized to the content, not the window: a tiling WM may not give the window its requested
        // size, and the shot must still show the whole component.
        // qmllint disable missing-property
        width: loader.item && loader.item.implicitWidth > 0 ? loader.item.implicitWidth : root.width
        height: loader.item && loader.item.implicitHeight > 0 ? loader.item.implicitHeight : root.height
        // qmllint enable missing-property

        Rectangle {
            anchors.fill: parent
            color: Theme.c.previewHost.background
        }

        Loader {
            id: loader

            anchors.fill: parent
            sourceComponent: root.resolve()
            onStatusChanged: {
                // Required properties left unset fail here, after the component itself compiled.
                if (status === Loader.Error || (status === Loader.Ready && !item))
                    root.errorText = ("%1 cannot be created on its own (see the log). Add %1_Preview.qml next to it to supply what it needs.")
                                     .arg(root.componentName)
            }
            onLoaded: {
                // ToolWindow is hidden until shown; a preview is meant to be seen. Popups go through open():
                // ToolTip also has a show(text), which fails without arguments.
                const tool = root.toolWindowOf(item)
                if (tool && tool._host !== undefined && typeof tool.show === "function")
                    tool.show()
                else if (tool && typeof tool.open === "function")
                    tool.open()
                else if (tool && typeof tool.show === "function")
                    tool.show()
                // qmllint disable missing-property
                if (item && item.implicitWidth > 0 && item.implicitHeight > 0) {
                    root.width = item.implicitWidth
                    root.height = item.implicitHeight
                }
                // qmllint enable missing-property
            }
        }

        Text {
            anchors.fill: parent
            anchors.margins: 16
            visible: root.errorText.length > 0
            text: root.errorText
            color: Theme.c.previewHost.error
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSm
            wrapMode: Text.Wrap
        }
    }
}
