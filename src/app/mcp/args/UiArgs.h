#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <array>
#include <optional>
#include <variant>
#include <vector>

// Args of the ui toolbox's ops, registered in UiOps.cpp.

namespace drift::mcp {

enum class AgentNotifications { all, problems };
enum class ProxySuggestion { ask, never };
enum class ProxyLocation { beside, cache, folder };
enum class PreviewMode { mode2d, mode3d };
enum class PreviewAxis { front, back, left, right, top, bottom };
enum class GizmoOrientation { world, local, view };
enum class ThemeExportMode { copy, starter };

// The name an enum has on the wire.
QString toName(AgentNotifications value);
QString toName(ProxySuggestion value);
QString toName(ProxyLocation value);
QString toName(PreviewAxis value);
QString toName(GizmoOrientation value);
QString toName(ThemeExportMode value);

// For the ops that take no arguments.
struct UiNoArgs
{
};

struct SetThemeArgs
{
    bool dark{};
};

struct ExportThemeArgs
{
    QString path;
    QString name;
    std::optional<QString> theme;
    std::optional<ThemeExportMode> mode;
};

struct ImportThemeArgs
{
    QString path;
    std::optional<bool> replace;
    std::optional<bool> select;
};

struct SelectThemeArgs
{
    QString theme;
};

struct ListShortcutsArgs
{
    std::optional<QString> q;
};

struct SetShortcutArgs
{
    QString action;
    std::variant<QString, std::vector<QString>> keys;
};

struct ResetShortcutsArgs
{
    std::optional<QString> preset;
    std::optional<bool> keep_overrides;
};

struct SetUiPreferencesArgs
{
    std::optional<bool> autoKey;
    std::optional<bool> mediaGrid;
    std::optional<bool> reopenLastProject;
    std::optional<bool> followSystem;
    std::optional<AgentNotifications> agentNotifications;
    std::optional<ProxySuggestion> proxySuggestion;
    std::optional<bool> useProxies;
    std::optional<int> proxySize;
    std::optional<ProxyLocation> proxyLocation;
    std::optional<QString> proxyFolder;
    std::optional<bool> audioScrubbing;
};

struct SetPreviewViewArgs
{
    std::optional<PreviewMode> mode;
    std::optional<PreviewAxis> axis;
    std::optional<std::array<double, 2>> orbit;
    std::optional<std::array<double, 2>> pan;
    std::optional<double> dolly;
    std::optional<bool> frame_selection;
    std::optional<bool> ortho;
    std::optional<double> fov;
    std::optional<GizmoOrientation> orientation;
    std::optional<bool> frame_all;
    std::optional<bool> look_through;
    std::optional<bool> reset;
};

} // namespace drift::mcp
