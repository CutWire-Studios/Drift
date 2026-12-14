#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>
#include <vector>

// Args of the text toolbox's ops, registered in TextOps.cpp.

namespace drift::mcp {

enum class TextLayerKind { fill, stroke, shadow, glow, extrude };
enum class TextAnimSlot { in, out, loop };
enum class TextAnimUnit { block, character, word, line };
enum class TextAnimOrder { forward, backward, centerOut, random };
enum class TextAnimEase { linear, easeIn, easeOut, easeInOut, back, bounce, smooth };
enum class TextStyleScope { track, project };

struct AddTextArgs
{
    std::optional<QString> text;
    std::optional<double> at;
    std::optional<QString> preset;
};

struct ListTitleTemplatesArgs
{
};

struct InsertTitleTemplateArgs
{
    QString template_;
    std::optional<double> at;
    std::optional<QVariantMap> texts;
};

struct SaveTitleTemplateArgs
{
    QString name;
    std::optional<std::vector<QString>> clips;
    std::optional<QString> category;
};

struct SetTextArgs
{
    std::optional<QString> layoutMode;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> text;
    std::optional<QVariantMap> wordRoles;
    std::optional<QVariantMap> style;
};

struct ListTextPresetsArgs
{
    std::optional<QString> q;
};

struct ListFontsArgs
{
    std::optional<QString> q;
    std::optional<int> limit;
};

struct AddTextLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    TextLayerKind kind{};
    std::optional<int> at;
};

// index is both the clip index (with track) and the layer index (without id), as it always was.
struct SetTextLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> id;
    QVariantMap layer;
};

struct RemoveTextLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
};

struct MoveTextLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
    int to{};
};

struct DuplicateTextLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
};

struct ListTextLooksArgs
{
};

struct ApplyTextLookArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString look;
    std::optional<QVariantMap> params;
};

struct ListTextAnimationsArgs
{
    std::optional<TextAnimSlot> which;
    std::optional<QString> q;
};

struct SetTextAnimationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    TextAnimSlot which{};
    std::optional<QString> preset;
    std::optional<QVariantMap> params;
    std::optional<double> duration;
    std::optional<double> stagger;
    std::optional<TextAnimUnit> unit;
    std::optional<TextAnimOrder> order;
    std::optional<TextAnimEase> ease;
    std::optional<double> period;
    std::optional<double> amount;
    std::optional<double> delay;
    std::optional<double> durationOverride;
    std::optional<bool> keepControls;
    std::optional<bool> enabled;
    std::optional<QVariantList> animators;
};

struct ClearTextAnimationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    TextAnimSlot which{};
};

struct ImportTextAnimationArgs
{
    QString path;
    std::optional<TextAnimSlot> which;
};

struct ApplyTextStyleToAllArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<TextStyleScope> scope;
};

struct ListTextScriptsArgs
{
};

struct SetTextScriptArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> script;
    std::optional<QString> preset;
};

struct ApplyTextPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString preset;
};

struct ApplyUserTextPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString preset;
};

struct ListUserTextPresetsArgs
{
};

struct UpdateTextPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString scope = QStringLiteral("matching");
};

struct ApplySavedTextPresetArgs
{
    QString preset;
    std::optional<bool> skipLocalChanges;
};

struct RefreshTextStyleArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> resetLocalChanges;
};

struct SaveTextPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString label;
};

struct RenameUserTextPresetArgs
{
    QString preset;
    QString label;
};

struct DeleteUserTextPresetArgs
{
    QString preset;
};

struct ExportUserTextPresetArgs
{
    QString preset;
    QString path;
};

struct ImportUserTextPresetArgs
{
    QString path;
};

struct RenameTextAnimationPresetArgs
{
    QString preset;
    QString label;
};

struct DeleteTextAnimationPresetArgs
{
    QString preset;
};

struct ExportTextAnimationPresetArgs
{
    QString preset;
    QString path;
};

struct ListGradientPresetsArgs
{
    std::optional<QString> q;
};

struct ListTextEffectsArgs
{
};

} // namespace drift::mcp
