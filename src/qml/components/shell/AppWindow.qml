import QtQuick
import QtQuick.Controls.Basic
import Drift

// Root of every Drift application window (the editor shells and Quick Setup): what content
// hosted in any of them can call on its window. Content reaches it with
// `Window.window as AppWindow`; secondary windows are not AppWindows, so the cast is null there.
ApplicationWindow {
    // An Overlay-hosted dialog, sheet or tool window opened or closed. Only the editor shells
    // track these; the empty bodies keep the call safe on any other window.
    function pushOverlayModal(): void {}
    function popOverlayModal(): void {}
}
