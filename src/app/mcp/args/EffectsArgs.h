#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>
#include <variant>

// Args of the effects toolbox's ops, registered in EffectsOps.cpp.

namespace drift::mcp {

// Which catalog an effect package belongs to.
enum class EffectPackageKind { effect, transition, animation, audio_effect };

// The name an enum has on the wire.
QString toName(EffectPackageKind value);

// For the ops that take no arguments.
struct EffectsNoArgs
{
};

struct ListEffectsArgs
{
    std::optional<QString> id;
    std::optional<QString> cat;
    std::optional<QString> q;
    std::optional<int> limit;
};

struct ListAudioEffectsArgs
{
    std::optional<QString> id;
    std::optional<QString> cat;
    std::optional<QString> q;
    std::optional<int> limit;
};

struct ListTransitionsArgs
{
    std::optional<QString> id;
    std::optional<QString> cat;
    std::optional<QString> q;
    std::optional<int> limit;
};

struct ListAnimationsArgs
{
    std::optional<QString> id;
    std::optional<QString> q;
};

struct AddEffectArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString effect;
};

struct AddAdjustmentLayerArgs
{
    std::optional<QString> effect;
    std::optional<double> at;
    std::optional<double> dur;
    std::optional<int> track;
    std::optional<QString> name;
};

struct CopyEffectsArgs
{
    QString from;
    QStringList to;
};

struct RemoveEffectArgs
{
    QString clip;
    int index{};
};

struct RemoveAllEffectsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> masks;
};

struct SetEffectParamArgs
{
    QString clip;
    int index{};
    QString key;
    std::variant<double, QString> value;
};

struct AddAudioEffectArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString effect;
};

struct RemoveAudioEffectArgs
{
    QString clip;
    int index{};
};

struct SetAudioEffectParamArgs
{
    QString clip;
    int index{};
    QString key;
    double value{};
};

struct ApplyAudioEffectPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int effect_index{};
    QString preset;
};

struct AssistEqualizerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int effect_index{};
    QString goal;
};

struct SyncAudioEffectTempoArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int effect_index{};
    QString key;
    QString division;
};

struct SetAudioChainArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> bypass;
    std::optional<bool> ring;
    std::optional<bool> swap_ab;
};

struct SaveAudioChainArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString label;
};

struct ApplyAudioChainArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString preset;
};

struct AddTransitionArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> kind;
    std::optional<double> duration;
    std::optional<bool> linked_audio;
};

struct RemoveTransitionArgs
{
    int track{};
    QString id;
};

struct SetEffectEnabledArgs
{
    QString clip;
    std::optional<int> index;
    std::optional<std::variant<int, QString>> effect;
    bool enabled{};
};

struct MoveEffectArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int from{};
    int to{};
};

struct SetEffectColorParamArgs
{
    QString clip;
    int index{};
    QString key;
    QString value;
};

struct SetAudioEffectEnabledArgs
{
    QString clip;
    int index{};
    bool enabled{};
};

struct MoveAudioEffectArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int from{};
    int to{};
};

struct ApplyEffectTemplateArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString template_;
};

struct SetTransitionKindArgs
{
    int track{};
    QString id;
    QString kind;
};

struct SetTransitionDurationArgs
{
    int track{};
    QString id;
    double duration{};
};

struct SetTransitionParamArgs
{
    int track{};
    QString id;
    QString key;
    double value{};
};

struct CopyClipEffectsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct PasteClipEffectsArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct SetEffectStringParamArgs
{
    QString clip;
    int index{};
    QString key;
    QString value;
};

struct ApplyEffectPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString preset;
};

struct SaveEffectPresetArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString label;
    std::optional<int> effect_index;
    std::optional<bool> audio;
};

struct RenameEffectPresetArgs
{
    QString preset;
    QString label;
};

struct DeleteEffectPresetArgs
{
    QString preset;
};

struct ExportEffectPresetArgs
{
    QString preset;
    QString path;
};

struct ImportEffectPresetArgs
{
    QString path;
};

struct EffectAuthoringGuideArgs
{
    std::optional<EffectPackageKind> kind;
};

// manifest, files and binary_files are free-form JSON objects, handed on to the package installer.
struct CreateEffectArgs
{
    EffectPackageKind kind{};
    QString slug;
    QVariantMap manifest;
    std::optional<QVariantMap> files;
    std::optional<QVariantMap> binary_files;
};

struct UpdateEffectArgs
{
    EffectPackageKind kind{};
    QString id;
    QVariantMap manifest;
    std::optional<QVariantMap> files;
    std::optional<QVariantMap> binary_files;
};

struct GetEffectSourceArgs
{
    EffectPackageKind kind{};
    QString id;
};

struct ImportEffectArgs
{
    QString path;
    std::optional<bool> overwrite;
};

struct DeleteEffectArgs
{
    EffectPackageKind kind{};
    QString id;
    std::optional<bool> force;
};

struct ExportEffectArgs
{
    EffectPackageKind kind{};
    QString id;
    std::optional<QString> path;
    std::optional<QString> author;
    std::optional<QString> description;
};

} // namespace drift::mcp
