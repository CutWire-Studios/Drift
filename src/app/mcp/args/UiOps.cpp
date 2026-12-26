#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/UiArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

#define DRIFT_ENUM_META(Type, ...)                                                                              \
    template <>                                                                                                 \
    struct glz::meta<drift::mcp::Type>                                                                          \
    {                                                                                                           \
        using enum drift::mcp::Type;                                                                            \
        static constexpr auto value = glz::enumerate(__VA_ARGS__);                                              \
    }

DRIFT_ENUM_META(AgentNotifications, all, problems);
DRIFT_ENUM_META(ProxySuggestion, ask, never);
DRIFT_ENUM_META(ProxyLocation, beside, cache, folder);
DRIFT_ENUM_META(PreviewMode, "2d", mode2d, "3d", mode3d);
DRIFT_ENUM_META(PreviewAxis, front, back, left, right, top, bottom);
DRIFT_ENUM_META(GizmoOrientation, world, local, view);
DRIFT_ENUM_META(ThemeExportMode, copy, starter);

#undef DRIFT_ENUM_META

template <>
struct glz::json_schema<drift::mcp::SetThemeArgs>
{
    schema dark{.description = "true = dark, false = light"};
};

template <>
struct glz::json_schema<drift::mcp::ExportThemeArgs>
{
    schema path{.description = "Absolute .json output path"};
    schema name{.description = "Name of the new theme; becomes its id on import. Not a built-in id (dark, light, graphite, frost) or system"};
    schema theme{.description = "Theme id from list_themes to start from (default: current)"};
    schema mode{.description = "copy = all tokens, starter = extends + core palette, metrics, typography, motion, window", .defaultValue = std::string_view("copy")};
};

template <>
struct glz::json_schema<drift::mcp::ImportThemeArgs>
{
    schema path{.description = "Absolute path to the .json, folder or .zip"};
    schema replace{.description = "Overwrite an installed theme with the same name"};
    schema select{.description = "Switch to the theme after installing"};
};

template <>
struct glz::json_schema<drift::mcp::SelectThemeArgs>
{
    schema theme{.description = "system, dark, light, graphite, frost or a theme id"};
};

template <>
struct glz::json_schema<drift::mcp::ListShortcutsArgs>
{
    schema q{.description = "Case-insensitive substring over id/label/shortcut"};
};

template <>
struct glz::json_schema<drift::mcp::SetShortcutArgs>
{
    schema action{.description = "Action id from list_shortcuts"};
    schema keys{.description = "Qt key sequence, e.g. Ctrl+S, or an array of them; empty string or array clears"};
};

template <>
struct glz::json_schema<drift::mcp::ResetShortcutsArgs>
{
    schema preset{.description = "Preset id from list_shortcuts, e.g. premiere"};
    schema keep_overrides{.description = "Keep custom bindings when switching preset (default false)"};
};

template <>
struct glz::json_schema<drift::mcp::SetUiPreferencesArgs>
{
    schema autoKey{.description = "Record keyframes: an edit to a property with no keys yet makes its first keyframe at the playhead. Off by default"};
    schema mediaGrid{.description = "Media bin grid mode"};
    schema reopenLastProject{.description = "Reopen last project on launch"};
    schema followSystem{.description = "true clears the theme override so the OS theme wins; false is a no-op"};
    schema agentNotifications{.description = "Which notifications your own calls raise on the user's screen while they run: all or problems (warnings and errors; default). none is user-only. Results that finish later (an export, a probe) still show. Global, kept across sessions"};
    schema proxySuggestion{.description = "What imports do with footage that would preview slowly: ask (a notification offers proxies; default) or never. always is user-only. Global, kept across sessions"};
    schema useProxies{.description = "Preview reads proxies where they exist (Settings › Preview › Use proxies). Global, kept across sessions"};
    schema proxySize{.description = "Short side of new proxies: 360, 540, 720 or 1080. Global, kept across sessions"};
    schema proxyLocation{.description = "Where new proxies and reversed clips are saved. Global, kept across sessions"};
    schema proxyFolder{.description = "Absolute path of an existing writable folder for proxyLocation folder. Global, kept across sessions"};
    schema audioScrubbing{.description = "The user hears a short piece of the mix at each new position while dragging the playhead or stepping frames (Settings › Audio). Off by default. Global, kept across sessions"};
};

template <>
struct glz::json_schema<drift::mcp::SetPreviewViewArgs>
{
    schema mode{.description = "3d shows the 3D viewport; 2d is accepted and does nothing"};
    schema axis{.description = "Standard view of the current target"};
    schema orbit{.description = "[dx, dy] degrees of yaw and pitch"};
    schema pan{.description = "[dx, dy] canvas px the scene follows"};
    schema dolly{.description = "Wheel steps; + moves toward the target"};
    schema frame_selection{.description = "Frame the selected clip, or the whole stage"};
    schema ortho{.description = "Orthographic projection for the free viewpoint"};
    schema fov{.description = "Editor lens, vertical degrees (10-120, default 32)"};
    schema orientation{.description = "Gizmo axes"};
    schema frame_all{.description = "Frame every clip at the playhead, the stage and the camera"};
    schema look_through{.description = "true = through the scene camera, false = free viewpoint"};
    schema reset{.description = "Return to the overview viewpoint"};
};

namespace drift::mcp {

namespace {

template <class T>
QString wireName(T value)
{
    const QByteArray json = drift::json::write(value);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

} // namespace

QString toName(AgentNotifications value) { return wireName(value); }
QString toName(ProxySuggestion value) { return wireName(value); }
QString toName(ProxyLocation value) { return wireName(value); }
QString toName(PreviewAxis value) { return wireName(value); }
QString toName(GizmoOrientation value) { return wireName(value); }
QString toName(ThemeExportMode value) { return wireName(value); }

void addUiOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opGetUiPreferences>({
        .name = "get_ui_preferences",
        .toolbox = "ui",
        .when = "Read editor UI settings",
        .description = "Returns {theme:{overridden, dark}, autoKey, mediaGrid, reopenLastProject, proxySuggestion, "
                       "useProxies, proxySize, proxyLocation, proxyFolder, audioScrubbing, agentNotifications}. autoKey (record keyframes) "
                       "matters for set_transform: when true, a write to a property with no keys makes its first keyframe at the playhead (or its `at`), which must be inside the clip.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetTheme>({
        .name = "set_theme",
        .toolbox = "ui",
        .when = "Set dark or light theme",
        .description = "Set an explicit dark-mode preference. This overrides the OS theme; clear it with "
                       "set_ui_preferences({followSystem:true}). Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opListThemes>({
        .name = "list_themes",
        .toolbox = "ui",
        .when = "List installed UI themes",
        .description = "Returns {themes:[{id, name, variant, builtIn, hasVariants, hasOverrides}], selection, current, "
                       "schemaVersion (theme format this build writes), themesFolder, warning?}. selection is system, dark, light, graphite, frost or a user theme id; "
                       "current is the theme on screen. To make a theme: export_theme a copy, edit the JSON file "
                       "yourself, then import_theme it. There is no tool that edits theme tokens directly.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opExportTheme>({
        .name = "export_theme",
        .toolbox = "ui",
        .when = "Write a theme JSON to edit outside Drift",
        .description = "Write theme `theme` (default: the one on screen) to `path` renamed to `name`. mode copy "
                       "(default) writes every resolved token (palette, semantic, components, metrics, typography, "
                       "motion, window), about 3800 lines — edit any value and drop the rest unchanged. mode "
                       "starter writes {name, schemaVersion, extends: theme, variant, palette, metrics, typography, "
                       "motion, window}, palette trimmed to ~40 core surface/text/accent/status keys — the small "
                       "option when restyling; add more palette, semantic or components keys to override them, "
                       "missing keys fall through to the base. window: translucent (bool, needs the user's "
                       "translucent-windows setting and a restart), backdrop (none, blur; mica or acrylic on "
                       "Windows), backgroundOpacity (0..1); surfaces that should show it need alpha "
                       "appBackground, panelBackground and accent. Values: colors #RGB/#RRGGBB/#AARRGGBB (alpha "
                       "first), numbers, or "
                       "references like \"$palette.primary\". A dual-variant theme exports the side on screen. "
                       "Then call import_theme. To fix a theme you already imported, export it with theme and name "
                       "both set to its id (mode copy), or re-edit your file, and import_theme with replace:true. "
                       "Returns {path, name, from, mode}.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opImportTheme>({
        .name = "import_theme",
        .toolbox = "ui",
        .when = "Install a theme file",
        .description = "Validate and install a theme .json, a theme folder (theme.json, optional theme.dark.json / "
                       "theme.light.json) or a .zip into the user themes folder. The theme's name is its id. Fails "
                       "exists when that name is installed unless replace:true; replace also re-applies it if it "
                       "is on screen. select:true switches to it. On bad JSON or wrong value types the error says "
                       "where; fix the file and import again. Returns {id, selected?, warning?}. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opSelectTheme>({
        .name = "select_theme",
        .toolbox = "ui",
        .when = "Switch the UI theme",
        .description = "Put a theme on screen and remember it. theme is system (follow light/dark preference), dark, "
                       "light, graphite, frost, or a user theme id from list_themes. Returns {selection, current, warning?}. Not undoable.",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListShortcuts>({
        .name = "list_shortcuts",
        .toolbox = "ui",
        .when = "List action bindings",
        .description = "Returns {actions:[{id, label, shortcut, shortcuts, category, scope}], n} for every editor action. "
                       "shortcuts lists every binding (shortcut is the first); scope is global or a panel. Also returns preset "
                       "(the active preset id) and presets:[{id, name}].",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetShortcut>({
        .name = "set_shortcut",
        .toolbox = "ui",
        .when = "Rebind a shortcut",
        .description = "Bind keys to an action id from list_shortcuts. keys is one chord or an array of chords and "
                       "replaces every binding of the action; an empty string or array clears them. On "
                       "a clash (same chord, same scope) the call FAILS with error \"conflict\" and the conflicting action's label in detail; "
                       "nothing is rebound. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opResetShortcuts>({
        .name = "reset_shortcuts",
        .toolbox = "ui",
        .when = "Restore default shortcuts",
        .description = "Drop every custom binding and return to the active preset. With preset (an id from list_shortcuts) "
                       "it switches to that preset first; keep_overrides true keeps the custom bindings through the switch. "
                       "Not undoable.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetUiPreferences>({
        .name = "set_ui_preferences",
        .toolbox = "ui",
        .when = "Change UI preferences",
        .description = "Set editor preferences; only supplied keys change. Note followSystem only acts when TRUE "
                       "(it clears the dark-mode override); passing false does nothing — use set_theme to pin a "
                       "theme. autoKey (record keyframes) matters for set_transform: when on, a write to a property with no "
                       "keys makes its first keyframe at the playhead. proxySuggestion sets what import_media does with slow-to-preview footage; only the "
                       "user can choose always (Settings › Preview), since it transcodes every later import. "
                       "useProxies makes preview read proxies where they exist (create them with create_proxies); "
                       "export always reads the original media. proxySize is the short side of new proxies; "
                       "proxies made at another size aren't used until made again. proxyLocation sets where new "
                       "proxies and reversed renders are saved: beside (next to the original, default; Drift's cache "
                       "when that folder refuses a write), cache (Drift's cache, pruned past its size limit) or "
                       "folder (proxyFolder, an existing writable folder; Drift's cache while it's missing). Changing "
                       "the folder moves or deletes nothing, but proxies in the previous folder are no longer found "
                       "(choose it again to find them). audioScrubbing only sounds for the user's own scrubs and frame "
                       "steps, not for your seeks. "
                       "Returns the resulting flags plus theme {overridden, dark}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetPreviewView>({
        .name = "set_preview_view",
        .toolbox = "ui",
        .when = "Move the 3D viewport's free viewpoint",
        .description = "Drive the preview panel's view; only supplied keys act, in this order: mode, reset, axis, "
                       "ortho, fov, orientation, frame_selection, frame_all, orbit, pan, dolly, look_through. mode 3d shows the 3D "
                       "viewport (the world from a free viewpoint with the scene camera and stage drawn in it) by "
                       "opening a workspace that has one; 2d changes nothing, the Edit preview is always the "
                       "camera's picture. reset returns to the overview. axis snaps to a standard view of the "
                       "current target (leaves look_through). frame_selection frames the selected clip, or the "
                       "whole stage when none. frame_all frames every clip at the playhead, the stage and the camera. ortho "
                       "toggles the orthographic projection, fov is the editor lens in degrees (10-120), orientation is the "
                       "gizmo's axes (world|local|view). orbit [dx,dy] is degrees, pan [dx,dy] canvas px, dolly wheel steps "
                       "(+ toward the target). look_through true views through the scene camera (what exports), "
                       "false returns to the free viewpoint. Navigation changes the viewpoint even while the 3D "
                       "viewport is closed but is only seen in it. Editor state: not part of the project, not undoable. Returns {mode, "
                       "look_through, target:[x,y,z], yaw, pitch, distance, fov, ortho, orientation, eye:[x,y,z]} in the 3D world (canvas "
                       "px from the top-left, y down, +z away from the viewer). See it with capture({view:\"editor3d\"}).",
    }));
}

} // namespace drift::mcp
