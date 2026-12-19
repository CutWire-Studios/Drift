import QtQuick
import Drift

// Root of both editor shells (Main on desktop, AndroidMain on phones): the API that panels and
// dialogs call through ShellBridge.main. The shells bind the properties they provide and override
// the functions they offer; a function a shell does not override does nothing there, so callers
// need no existence checks. Properties are final: a shell binds them and never redeclares them.
AppWindow {
    id: editorWindow

    // The live AndroidEditor page (phone shell only).
    final property AndroidEditor editorPage: null
    // The preview-and-edit page while it is on screen.
    final property AndroidMediaPreview mediaPreviewPage: null
    // var, not PanelPool: PanelPool reads ShellBridge.main, and with that cycle qmllint loses
    // PanelPool's methods when it lints ShellBridge together with other files.
    final property var panelPool: null
    final property AssetsPanel assetsPanel: null
    final property TimelinePanel timelinePanel: null
    // Fullscreen preview, and the window that went fullscreen: the one holding the preview,
    // which may be a secondary workspace window.
    final property bool previewFullscreen: false
    final property Window fullscreenWindow: null
    final property bool mainPreviewFullscreen: false
    // The workspace the editor shows, which may differ from the active one (portrait layouts).
    final property string effectiveWorkspaceId: Workspaces.activeId
    // True only during the startup window where continueStartupAfterLanguage() has decided to ask
    // which project to open, rather than settle on one itself — and on first launch, behind the
    // language chooser that runs before it — and after Close project.
    final property bool showStartScreen: false
    final property bool mediaPreviewWindowOpen: false
    // The header Extras icon pulses while true; never auto-opens a dialog.
    final property bool addonAttentionNeeded: false
    // Height of the non-blocking sheet open over the phone editor, 0 when none is.
    final property real nonBlockingSheetHeight: 0

    // How many Overlay-hosted dialogs/sheets/tool windows are open. Touch only: PointerHandlers
    // on the editor hit-test their parent bounds, not z-order, so a finger on empty dialog chrome
    // would still reach the timeline; this count drives a guard over the page.
    final property int overlayModalCount: 0

    function pushOverlayModal(): void {
        editorWindow.overlayModalCount++
    }

    function popOverlayModal(): void {
        editorWindow.overlayModalCount = Math.max(0, editorWindow.overlayModalCount - 1)
    }

    // Optional arguments (callers omit them) stay `var`: a typed parameter turns a missing
    // argument into the string "undefined" instead of a falsy value.
    function checkForUpdates(): void {}
    function configureAndAddAsset(assetIndex: int, runner: var): void {}
    function confirmDiscardForImport(proceed: var): void {}
    function confirmIfDirty(action: var): void {}
    function dispatchAction(id: string): void {}
    function dispatchChord(chord: string): bool { return false }
    function focusEditor(): void {}
    function importUserPackage(url: string): void {}
    function openAboutDialog(): void {}
    function openAddonManager(kind: var): void {}
    function openAgentAccess(): void {}
    function openBeatCut(track: int, clip: int): void {}
    function openCrop(track: int, clip: int): void {}
    function openDebugInfo(): void {}
    function openDenoise(track: int, clip: int, durationSeconds: real): void {}
    function openDownloadedAsset(assetId: string): void {}
    function openExtras(): void {}
    function openExtrasTarget(target: string): void {}
    function openFadeCurve(track: int, clip: int, edge: string, target: string): void {}
    function openFloatingPanel(type: string): void {}
    function openHelpDialog(): void {}
    function openImageViewer(entryId: int): void {}
    function openInterchange(tab: string, url: string): void {}
    function openLayoutChooser(): void {}
    function openMarketplace(pageOrTab: var, source: var, itemId: var): void {}
    function openMediaPreview(assetIndex: int): void {}
    function openMediaRepair(assetId: string, path: string): void {}
    function openMulticam(): void {}
    function openPasteAttributes(): void {}
    function openProjectProperties(): void {}
    function openRelinkMediaDialog(): void {}
    function openRestore(track: int, clip: int): void {}
    function openRestoreAsset(assetId: string): void {}
    function openRestoreVersion(): void {}
    function openSegmentation(track: int, clip: int, startSeconds: real, durationSeconds: real): void {}
    function openSettings(pageId: var): void {}
    function openSpeedCurve(track: int, clip: int): void {}
    function openTransitionCurve(track: int, transitionId: string): void {}
    function openUpdateDialog(): void {}
    function rejectIfProjectOpenPending(): bool { return false }
    function requestCloseProject(): void {}
    function requestNewProject(): void {}
    function requestOpenProjectDialog(): void {}
    function requestOpenRecentProject(path: string): void {}
    function rerunQuickSetup(): void {}
    function restartToApplyShell(): void {}
    function saveCurrentFrame(): void {}
    function saveProject(): bool { return false }
    function showHome(): void {}
    function switchShell(target: string): void {}
    function togglePreviewFullscreen(): void {}
}
