#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <optional>
#include <variant>

// Args of the voice toolbox's ops, registered in VoiceOps.cpp.

namespace drift::mcp {

enum class TtsProvider { elevenlabs, fish, local };
enum class VoiceListProvider { elevenlabs, fish };

// place: true (at the playhead) or false, or {at, track}.
struct VoicePlaceArgs
{
    std::optional<double> at;
    std::optional<int> track;
};
using VoicePlace = std::variant<bool, VoicePlaceArgs>;

struct TtsGenerateArgs
{
    std::optional<TtsProvider> provider;
    QString text;
    std::optional<QString> voice;
    std::optional<QString> model;
    std::optional<QString> language;
    std::optional<double> exaggeration;
    std::optional<double> speed;
    std::optional<double> stability;
    std::optional<double> similarity_boost;
    std::optional<double> style;
    std::optional<VoicePlace> place;
};

struct SfxGenerateArgs
{
    QString prompt;
    std::optional<double> duration;
    std::optional<double> prompt_influence;
    std::optional<bool> loop;
    std::optional<VoicePlace> place;
};

struct ListVoicesArgs
{
    std::optional<VoiceListProvider> provider;
    std::optional<QString> search;
    std::optional<bool> mine;
    std::optional<std::variant<int, QString>> page;
    std::optional<int> limit;
};

struct CloudProviderStatusArgs
{
};

struct LocalTtsStatusArgs
{
    std::optional<bool> warm_up;
};

struct ListLocalVoicesArgs
{
};

struct AddVoiceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> path;
    QString name;
    std::optional<double> in;
    std::optional<double> out;
};

struct RenameVoiceArgs
{
    QString voice;
    QString name;
};

struct RemoveVoiceArgs
{
    QString voice;
};

struct VoiceoverFromSubtitlesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> voice;
    std::optional<QString> language;
    std::optional<double> exaggeration;
};

struct GetTeleprompterArgs
{
};

struct SetTeleprompterArgs
{
    std::optional<QString> script;
    std::optional<bool> replace;
    std::optional<double> speed;
    std::optional<int> font_size;
    std::optional<bool> overlay;
    std::optional<bool> follow_recording;
};

} // namespace drift::mcp
